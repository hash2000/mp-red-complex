#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_interceptor.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_interceptor_factory.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/i_text_buffer_storage.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QDebug>
#include <QList>
#include <QMap>

namespace {
/// Имя контекста, в котором живут документы, созданные другим контекстом.
constexpr const char* kDocumentsScope = "documents";
/// Имя корневого контекста системных настроек.
constexpr const char* kOptionsScope = "options";
/// Событие, которым завершается пакетное изменение переменных.
constexpr const char* kVariablesBatchComplete = "variables.batch.complete";
/// Имя глобального контекста
constexpr const char* kGlobalContextScope = ".";

/// Идентификатор сессии кеша для буфера: namespace контекста плюс имя буфера.
QString bufferSessionId(const CommandContext& context, const QString& name) {
	const QString nameSpace = context.nameSpace();
	// У глобального контекста namespace — точка: идентификатор не должен
	// начинаться с разделителя.
	if (nameSpace.isEmpty() || nameSpace == QLatin1String(kGlobalContextScope)) {
		return name;
	}
	return nameSpace + QLatin1Char('.') + name;
}

/// Подключить хранилище подкачки к буферу по выбранному режиму.
///
/// Temporary и отсутствие сервиса ничего не меняют: буфер остаётся на
/// временном файле (поведение по умолчанию). Database при недоступной базе
/// тоже откатывается к временному файлу — терять возможность правки нельзя.
void applyBufferStorage(CommandContext& context, const QString& name,
	const std::shared_ptr<ContextBuffer>& buffer,
	CommandContext::BufferStorage storage) {
	if (!buffer || storage == CommandContext::BufferStorage::Temporary) {
		return;
	}

	CommandController* controller = context.commandController();
	ServicesRegistry* services = controller ? controller->services() : nullptr;
	auto* service = services ? services->get<ITextBufferStorage>() : nullptr;
	if (!service) {
		return;
	}

	QString target = QStringLiteral("database");
	if (storage == CommandContext::BufferStorage::Default) {
		target = service->defaultBufferStorage().trimmed().toLower();
	}
	if (target != QLatin1String("database") || !service->isDatabaseAvailable()) {
		return;
	}

	auto store = service->createSpillStore(bufferSessionId(context, name));
	if (store) {
		buffer->setSpillStore(std::move(store));
	}
}

} // namespace

class CommandContext::Private {
public:
	Private(CommandContext* parent) : q(parent) { }
	CommandContext* q;

	CommandController* commandController = nullptr;
	QMap<QString, std::weak_ptr<CommandContext>> contexts;
	std::shared_ptr<CommandContext> parentContext;
	QString name;
	QString nameSpace;

	/// Кэш контекста `documents`; слабая ссылка, чтобы не создавать цикл
	/// «родитель → ребёнок → родитель».
	std::weak_ptr<CommandContext> documentsContext;
	/// Кэш корневого контекста системных настроек `.options`.
	std::weak_ptr<CommandContext> optionsContext;

	/// Запись значения переменной. Имён у записи может быть несколько
	/// (алиас и оригинал равноправны): они хранят один и тот же
	/// `std::shared_ptr`, поэтому значение общее, а перечисление показывает
	/// все имена.
	struct Variable {
		QVariant value;
		/// Mime-типы значения строкой через запятую (пусто — не заданы).
		QString mimeTypes;
	};

	/// Запись буфера. Имён у записи может быть несколько (алиас и оригинал
	/// равноправны): они хранят один `std::shared_ptr`, поэтому замена буфера
	/// под любым именем видна под всеми.
	struct BufferSlot {
		std::shared_ptr<ContextBuffer> buffer;
	};

	QMap<QString, std::shared_ptr<Variable>> variables;
	QMap<QString, std::shared_ptr<BufferSlot>> buffers;
	CommandContext::VariablesMode variablesMode = CommandContext::VariablesMode::Lazy;

	/// Правила контекста; по умолчанию — стандартное поведение системы.
	/// Проверки interceptor приоритетнее variablesMode.
	std::unique_ptr<IContextInterceptor> interceptor;

	/// Пакетная обработка переменных: пока она объявлена, изменение
	/// отдельных переменных не рассылается, а копится в списке.
	bool variablesBatchActive = false;
	QStringList batchChangedVariables;

	void rememberChangedVariable(const QString& name);

	/// Имена этого контекста, значения которых — та же запись.
	QStringList namesOf(const std::shared_ptr<Variable>& entry) const;
	/// Имена этого контекста, указывающие на ту же запись буфера.
	QStringList namesOf(const std::shared_ptr<BufferSlot>& entry) const;
	/// Запись буфера по имени: своя или унаследованная (с учётом режима).
	std::shared_ptr<BufferSlot> findBufferSlot(const QString& name) const;

	void snapshotParentVariables();
	void snapshotParentBuffers();
	std::shared_ptr<CommandContext> childByName(const QString& childName) const;
};

void CommandContext::Private::rememberChangedVariable(const QString& name) {
	if (batchChangedVariables.contains(name)) {
		return;
	}

	batchChangedVariables.append(name);
}

QStringList CommandContext::Private::namesOf(
	const std::shared_ptr<Variable>& entry) const {
	QStringList names;
	if (!entry) {
		return names;
	}

	for (auto it = variables.cbegin(); it != variables.cend(); ++it) {
		if (it.value() == entry) {
			names.append(it.key());
		}
	}

	names.sort();
	return names;
}

bool CommandContext::setVariableAlias(const QString& alias, const QString& target) {
	if (alias.isEmpty() || target.isEmpty() || alias == target) {
		return false;
	}

	// Целевая запись создаётся пустой, если её ещё нет: документ объявляет
	// второе имя при привязке контекста, а значение появляется позже. Если
	// значение уже записано под именем алиаса (его передал диалог создания),
	// оно становится значением общей записи.
	auto entry = d->variables.find(target);
	if (entry == d->variables.end()) {
		const auto aliasEntry = d->variables.find(alias);
		if (aliasEntry != d->variables.end()) {
			d->variables.insert(target, aliasEntry.value());
			return true;
		}

		entry = d->variables.insert(target, std::make_shared<Private::Variable>());
	}

	d->variables.insert(alias, entry.value());
	return true;
}

void CommandContext::removeVariableAlias(const QString& alias) {
	// Второе имя — обычный ключ: убирается только оно, значение остаётся у
	// остальных имён записи.
	d->variables.remove(alias);
}

QStringList CommandContext::Private::namesOf(
	const std::shared_ptr<BufferSlot>& entry) const {
	QStringList names;
	if (!entry) {
		return names;
	}

	for (auto it = buffers.cbegin(); it != buffers.cend(); ++it) {
		if (it.value() == entry) {
			names.append(it.key());
		}
	}

	names.sort();
	return names;
}

bool CommandContext::setBufferAlias(const QString& alias, const QString& target) {
	if (alias.isEmpty() || target.isEmpty() || alias == target) {
		return false;
	}

	const auto entry = d->buffers.constFind(target);
	if (entry == d->buffers.constEnd() || !entry.value()->buffer) {
		return false;
	}

	d->buffers.insert(alias, entry.value());
	return true;
}

void CommandContext::removeBufferAlias(const QString& alias) {
	d->buffers.remove(alias);
}


void CommandContext::Private::snapshotParentVariables() {
	if (!parentContext) {
		return;
	}

	const auto inherited = parentContext->variables();
	auto mimeTypes = QMap<QString, QString>();
	for (auto it = inherited.cbegin(); it != inherited.cend(); ++it) {
		if (variables.contains(it.key())) {
			continue;
		}

		auto entry = std::make_shared<Variable>();
		entry->value = it.value();
		entry->mimeTypes = parentContext->variableMimeType(it.key());
		variables.insert(it.key(), entry);
	}

	// Имена, которые в базовом контексте делят одно значение, в снимке тоже
	// делят одну запись. Снимок независим: правки копии не видны оригиналу.
	QHash<const Variable*, QString> representatives;
	for (auto* level = parentContext.get(); level != nullptr;
		level = level->d->parentContext.get()) {
		for (auto it = level->d->variables.cbegin();
			it != level->d->variables.cend(); ++it) {
			const auto found = representatives.constFind(it.value().get());
			if (found == representatives.constEnd()) {
				representatives.insert(it.value().get(), it.key());
				continue;
			}

			auto target = variables.find(it.key());
			auto source = variables.find(*found);
			if (target != variables.end() && source != variables.end()) {
				target.value() = source.value();
			}
		}

		if (level->d->variablesMode == VariablesMode::Atomic) {
			break;
		}
	}
}

void CommandContext::Private::snapshotParentBuffers() {
	if (!parentContext) {
		return;
	}

	// Atomic-контекст живёт отдельно: каждый видимый буфер получает
	// независимую копию, и дальнейшие правки базового буфера не видны.
	// Имена, делящие буфер в базовом контексте, делят и его копию.
	QHash<const BufferSlot*, std::shared_ptr<BufferSlot>> copies;
	for (const auto& name : parentContext->bufferNames()) {
		if (buffers.contains(name)) {
			continue;
		}

		const auto source = parentContext->d->findBufferSlot(name);
		if (!source || !source->buffer) {
			continue;
		}

		auto& copy = copies[source.get()];
		if (!copy) {
			copy = std::make_shared<BufferSlot>();
			copy->buffer = source->buffer->clone();
		}
		buffers.insert(name, copy);
	}
}

std::shared_ptr<CommandContext::Private::BufferSlot>
CommandContext::Private::findBufferSlot(const QString& name) const {
	const auto it = buffers.constFind(name);
	if (it != buffers.constEnd()) {
		return it.value();
	}

	if (variablesMode == CommandContext::VariablesMode::Atomic || !parentContext) {
		return nullptr;
	}

	return parentContext->d->findBufferSlot(name);
}

CommandContext::CommandContext(CommandController* commandController, std::shared_ptr<CommandContext> parentContext, const QString& name, QObject* parent)
: d(std::make_unique<Private>(this))
, QObject(parent) {
	d->commandController = commandController;
	d->parentContext = parentContext;
	d->name = name;
	d->interceptor = createContextInterceptor(DocumentRule::Document);

	if (parentContext) {
		auto parentName = QString();
		if (!parentContext->isGlobalContext()) {
			parentName = parentContext->nameSpace();
		}
		d->nameSpace = QString("%1.%2")
			.arg(parentName)
			.arg(name);
	}
	else {
		d->nameSpace = ".";
		d->name = QString();
	}
}

CommandContext::~CommandContext() = default;

CommandController* CommandContext::commandController() const {
	return d->commandController;
}

QString CommandContext::name() const {
	return d->name;
}

QString CommandContext::nameSpace() const {
	return d->nameSpace;
}

std::shared_ptr<CommandContext> CommandContext::createScopedContext(const QString& name,
	bool registerInTree) {
	auto self = shared_from_this();
	auto scoped = std::make_shared<CommandContext>(d->commandController, self, name);
	if (registerInTree) {
		d->commandController->globalContext()->registerContext(scoped->nameSpace(), scoped);
	}

	return scoped;
}

std::shared_ptr<CommandContext> CommandContext::parentContext() const {
	return d->parentContext;
}

std::shared_ptr<CommandContext> CommandContext::globalContext() const {
	return d->commandController->globalContext();
}

bool CommandContext::isGlobalContext() const {
	return !d->parentContext;
}

void CommandContext::setInterceptor(std::unique_ptr<IContextInterceptor> interceptor) {
	if (!interceptor) {
		d->interceptor = createContextInterceptor(DocumentRule::Document);
		return;
	}

	d->interceptor = std::move(interceptor);

	// Режим переменных — часть правил контекста: interceptor задаёт его,
	// если роль требует конкретного режима (например, Mutable для `.options`).
	if (const auto mode = d->interceptor->variablesMode()) {
		setVariablesMode(*mode);
	}
}

const IContextInterceptor* CommandContext::interceptor() const {
	return d->interceptor.get();
}

std::shared_ptr<CommandContext> CommandContext::context(const QString& ns) const {
	if (ns == kGlobalContextScope) {
		return globalContext();
	}

	if (isGlobalContext()) {
		const auto it = d->contexts.constFind(ns);
		if (it == d->contexts.constEnd() || it->expired()) {
			return nullptr;
		}

		auto locked = it->lock();
		if (!locked) {
			return nullptr;
		}

		return locked;
	}

	return globalContext()->context(ns);
}

QList<std::shared_ptr<CommandContext>> CommandContext::childContexts() const {
	QList<std::shared_ptr<CommandContext>> result;
	const auto global = globalContext();
	if (!global) {
		return result;
	}
	for (auto it = global->d->contexts.cbegin(); it != global->d->contexts.cend(); it++) {
		const auto child = it.value().lock();
		if (child && child->parentContext().get() == this) {
			result.append(child);
		}
	}
	return result;
}

QStringList CommandContext::nameSpaces(bool alive) const {
	if (isGlobalContext()) {
		QStringList result;
		for (auto it = d->contexts.cbegin(); it != d->contexts.cend(); it++) {
			// По умолчанию мёртвые записи системе не видны: их убирает очистка.
			if (alive && it->expired()) {
				continue;
			}

			result << it.key();
		}

		return result;
	}

	return globalContext()->nameSpaces(alive);
}

void CommandContext::setVariablesMode(VariablesMode mode) {
	if (d->variablesMode == mode) {
		return;
	}

	d->variablesMode = mode;

	if (mode == VariablesMode::Atomic) {
		d->snapshotParentVariables();
		d->snapshotParentBuffers();
	}
}

CommandContext::VariablesMode CommandContext::variablesMode() const {
	return d->variablesMode;
}

bool CommandContext::setVariable(const QString& name, const QVariant& value) {
	if (name.isEmpty()) {
		return false;
	}

	// Правила роли документа приоритетнее режима переменных.
	if (d->interceptor && !d->interceptor->canSetVariable(*this, name, value)) {
		qWarning() << "CommandContext::setVariable: variable" << name
			<< "is forbidden by document rules in" << d->nameSpace;
		return false;
	}

	if (d->variablesMode == VariablesMode::ReadOnly) {
		qWarning() << "CommandContext::setVariable: variable" << name
			<< "is read-only in" << d->nameSpace;
		return false;
	}

	// mutable: меняем общую переменную базового контекста, если она там есть.
	if (d->variablesMode == VariablesMode::Mutable &&
		!d->variables.contains(name) &&
		d->parentContext &&
		d->parentContext->hasVariable(name)) {
		return d->parentContext->setVariable(name, value);
	}

	auto it = d->variables.find(name);
	if (it == d->variables.end()) {
		it = d->variables.insert(name, std::make_shared<Private::Variable>());
	}

	// Запись одна на все имена (алиасы): значение меняется сразу у всех.
	const auto entry = it.value();
	const bool hadValue = entry->value.isValid();
	const QVariant oldValue = entry->value;
	entry->value = value;

	if (hadValue && oldValue == value) {
		return true;
	}

	// Подписчики получают сигнал по каждому имени записи: документ, который
	// работает с `path`, узнаёт и об изменении через алиас `location`.
	const auto names = d->namesOf(entry);
	for (const auto& alias : names) {
		if (d->variablesBatchActive) {
			d->rememberChangedVariable(alias);
		}
		else {
			emit variableChanged(d->nameSpace, alias, oldValue, value);
		}
	}

	return true;
}

bool CommandContext::removeVariable(const QString& name) {
	if (d->interceptor && !d->interceptor->canRemoveVariable(*this, name)) {
		qWarning() << "CommandContext::removeVariable: variable" << name
			<< "is forbidden by document rules in" << d->nameSpace;
		return false;
	}

	if (d->variablesMode == VariablesMode::ReadOnly) {
		qWarning() << "CommandContext::removeVariable: context" << d->nameSpace
			<< "is read-only, variable" << name << "is not removed";
		return false;
	}

	// Удаляются только собственные имена: унаследованные принадлежат базовому
	// контексту и не могут быть удалены отсюда. Если на запись ссылаются
	// другие имена (алиасы), значение остаётся у них.
	const auto it = d->variables.find(name);
	if (it == d->variables.end()) {
		return false;
	}

	const auto oldValue = it.value()->value;
	d->variables.erase(it);

	if (d->variablesBatchActive) {
		d->rememberChangedVariable(name);
	}
	else {
		emit variableChanged(d->nameSpace, name, oldValue, QVariant());
	}

	return true;
}

void CommandContext::fireEvent(const QString& eventName) {
	// Правила роли документа приоритетнее режима переменных.
	if (d->interceptor && !d->interceptor->canFireEvent(*this, eventName)) {
		qWarning() << "CommandContext::fireEvent: event" << eventName
			<< "is forbidden by document rules in" << d->nameSpace;
		return;
	}

	// Отправка события сама по себе событием не является.
	if (eventName == variablesBatchCompleteEvent()) {
		qWarning() << "CommandContext::fireEvent: reserved event name" << eventName;
		return;
	}

	emit eventFired(eventName);
}

const QString& CommandContext::variablesBatchCompleteEvent() {
	static const QString event = QString::fromLatin1(kVariablesBatchComplete);
	return event;
}

const QString& CommandContext::documentSaveCompleteEvent() {
	static const QString event = QStringLiteral("document.save.complete");
	return event;
}

void CommandContext::beginVariablesBatch() {
	d->variablesBatchActive = true;
	d->batchChangedVariables.clear();
}

void CommandContext::endVariablesBatch() {
	if (!d->variablesBatchActive) {
		return;
	}

	d->variablesBatchActive = false;

	// Событие отправляется, пока список изменённых переменных ещё доступен:
	// подписчики читают его в обработчике.
	emit eventFired(variablesBatchCompleteEvent());

	d->batchChangedVariables.clear();
}

bool CommandContext::isVariablesBatchActive() const {
	return d->variablesBatchActive;
}

QStringList CommandContext::changedVariables() const {
	// Список существует только внутри пакета: вне его изменений не копится.
	if (!d->variablesBatchActive) {
		return { };
	}

	return d->batchChangedVariables;
}

bool CommandContext::hasVariable(const QString& name) const {
	if (d->variables.contains(name)) {
		return true;
	}

	if (d->variablesMode == VariablesMode::Atomic || !d->parentContext) {
		return false;
	}

	return d->parentContext->hasVariable(name);
}

QVariant CommandContext::variable(const QString& name, const QVariant& defaultValue) const {
	const auto it = d->variables.constFind(name);
	if (it != d->variables.constEnd()) {
		return it.value()->value;
	}

	if (d->variablesMode == VariablesMode::Atomic || !d->parentContext) {
		return defaultValue;
	}

	return d->parentContext->variable(name, defaultValue);
}

QVariantMap CommandContext::variables() const {
	QVariantMap result;

	if (d->variablesMode != VariablesMode::Atomic && d->parentContext) {
		result = d->parentContext->variables();
	}

	// Имена (вместе с алиасами) — ключи одной записи, поэтому в списке видны
	// все, а значение у них общее.
	for (auto it = d->variables.cbegin(); it != d->variables.cend(); ++it) {
		result.insert(it.key(), it.value()->value);
	}

	return result;
}

QStringList CommandContext::variableNames() const {
	return variables().keys();
}

QVariantMap CommandContext::ownVariables() const {
	QVariantMap result;
	for (auto it = d->variables.cbegin(); it != d->variables.cend(); ++it) {
		result.insert(it.key(), it.value()->value);
	}

	return result;
}

void CommandContext::setVariableMimeType(const QString& name, const QString& mimeType) {
	auto entry = d->variables.find(name);
	if (entry == d->variables.end()) {
		if (mimeType.isEmpty()) {
			return;
		}
		entry = d->variables.insert(name, std::make_shared<Private::Variable>());
	}

	entry.value()->mimeTypes = mimeType;
}

QString CommandContext::variableMimeType(const QString& name, const QString& defaultValue) const {
	const auto it = d->variables.constFind(name);
	if (it != d->variables.constEnd()) {
		return it.value()->mimeTypes.isEmpty() ? defaultValue : it.value()->mimeTypes;
	}

	if (d->variablesMode == VariablesMode::Atomic || !d->parentContext) {
		return defaultValue;
	}

	return d->parentContext->variableMimeType(name, defaultValue);
}

void CommandContext::setVariableMimeTypes(const QString& name, const QStringList& mimeTypes) {
	QStringList normalized;
	for (const auto& raw : mimeTypes) {
		const auto mime = raw.trimmed();
		if (mime.isEmpty() || normalized.contains(mime, Qt::CaseInsensitive)) {
			continue;
		}

		normalized.append(mime);
	}

	setVariableMimeType(name, normalized.join(QStringLiteral(", ")));
}

QStringList CommandContext::variableMimeTypes(const QString& name) const {
	QStringList result;
	const auto value = variableMimeType(name);
	for (const auto& part : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		const auto mime = part.trimmed();
		if (!mime.isEmpty()) {
			result.append(mime);
		}
	}

	return result;
}

bool CommandContext::setBuffer(const QString& name, const std::shared_ptr<ContextBuffer>& buffer) {
	return setBuffer(name, buffer, BufferStorage::Default);
}

bool CommandContext::setBuffer(const QString& name, const std::shared_ptr<ContextBuffer>& buffer,
	BufferStorage storage) {
	// Пустой указатель не создаёт запись: для удаления есть removeBuffer().
	if (!buffer) {
		qWarning() << "CommandContext::setBuffer: null buffer" << name
			<< "in" << d->nameSpace;
		return false;
	}


	// Правила роли документа приоритетнее режима контекста.
	if (d->interceptor && !d->interceptor->canSetBuffer(*this, name, buffer.get())) {
		qWarning() << "CommandContext::setBuffer: buffer" << name
			<< "is forbidden by document rules in" << d->nameSpace;
		return false;
	}

	if (d->variablesMode == VariablesMode::ReadOnly) {
		qWarning() << "CommandContext::setBuffer: buffer" << name
			<< "is read-only in" << d->nameSpace;
		return false;
	}

	// Mutable: меняем общую запись базового контекста, если буфер там есть.
	// Режим хранилища передаётся дальше: сессия кеша принадлежит контексту,
	// который действительно владеет буфером.
	if (d->variablesMode == VariablesMode::Mutable &&
		!d->buffers.contains(name) &&
		d->parentContext &&
		d->parentContext->hasBuffer(name)) {
		return d->parentContext->setBuffer(name, buffer, storage);
	}

	// Одна запись на все имена: замена буфера видна под каждым именем.
	auto slotIt = d->buffers.find(name);
	if (slotIt == d->buffers.end()) {
		slotIt = d->buffers.insert(name, std::make_shared<Private::BufferSlot>());
	}
	const auto slot = slotIt.value();
	slot->buffer = buffer;
	for (const auto& alias : d->namesOf(slot)) {
		emit bufferChanged(d->nameSpace, alias);
	}

	// Хранилище кеша подключается после записи: замена буфера не должна
	// оставлять прежний буфер с чужим хранилищем.
	applyBufferStorage(*this, name, buffer, storage);
	return true;
}

bool CommandContext::removeBuffer(const QString& name) {
	if (d->interceptor && !d->interceptor->canRemoveBuffer(*this, name)) {
		qWarning() << "CommandContext::removeBuffer: buffer" << name
			<< "is forbidden by document rules in" << d->nameSpace;
		return false;
	}

	if (d->variablesMode == VariablesMode::ReadOnly) {
		qWarning() << "CommandContext::removeBuffer: context" << d->nameSpace
			<< "is read-only, buffer" << name << "is not removed";
		return false;
	}

	// Удаляются только собственные буферы: унаследованный принадлежит
	// базовому контексту.
	const auto it = d->buffers.find(name);
	if (it == d->buffers.end()) {
		return false;
	}

	d->buffers.erase(it);
	emit bufferChanged(d->nameSpace, name);
	return true;
}

bool CommandContext::hasBuffer(const QString& name) const {
	if (d->buffers.contains(name)) {
		return true;
	}

	if (d->variablesMode == VariablesMode::Atomic || !d->parentContext) {
		return false;
	}

	return d->parentContext->hasBuffer(name);
}

std::shared_ptr<ContextBuffer> CommandContext::buffer(const QString& name) const {
	const auto it = d->buffers.constFind(name);
	if (it != d->buffers.constEnd()) {
		return it.value()->buffer;
	}

	if (d->variablesMode == VariablesMode::Atomic || !d->parentContext) {
		return nullptr;
	}

	return d->parentContext->buffer(name);
}

QStringList CommandContext::bufferNames() const {
	QStringList result;
	if (d->variablesMode != VariablesMode::Atomic && d->parentContext) {
		result = d->parentContext->bufferNames();
	}

	// Имена буферов (вместе с алиасами) — ключи одной записи: в списке видны
	// все, а буфер у них общий.
	for (auto it = d->buffers.cbegin(); it != d->buffers.cend(); ++it) {
		if (!result.contains(it.key())) {
			result.append(it.key());
		}
	}

	result.sort();
	return result;
}

QStringList CommandContext::ownBufferNames() const {
	return d->buffers.keys();
}

bool CommandContext::copyBuffer(const QString& fromName, const QString& toName) {
	if (fromName.isEmpty() || toName.isEmpty()) {
		return false;
	}

	const auto source = buffer(fromName);
	if (!source) {
		qWarning() << "CommandContext::copyBuffer: buffer" << fromName
			<< "is not found in" << d->nameSpace;
		return false;
	}

	if (d->interceptor && !d->interceptor->canSetBuffer(*this, toName, source.get())) {
		qWarning() << "CommandContext::copyBuffer: buffer" << toName
			<< "is forbidden by document rules in" << d->nameSpace;
		return false;
	}

	if (d->variablesMode == VariablesMode::ReadOnly) {
		qWarning() << "CommandContext::copyBuffer: context" << d->nameSpace
			<< "is read-only";
		return false;
	}

	// Копия всегда становится собственной записью контекста: именно так
	// изменения копии не влияют ни на источник, ни на базовый контекст.
	// Если у записи уже есть буфер, обновляем его на месте — так редакторы,
	// подключённые к буферу, не теряют связь с ним.
	auto existing = d->buffers.find(toName);
	if (existing == d->buffers.end()) {
		existing = d->buffers.insert(toName, std::make_shared<Private::BufferSlot>());
	}

	const auto slot = existing.value();
	if (slot->buffer) {
		if (slot->buffer == source) {
			return true;
		}

		if (!slot->buffer->assignFrom(*source)) {
			return false;
		}

		for (const auto& alias : d->namesOf(slot)) {
			emit bufferChanged(d->nameSpace, alias);
		}
		return true;
	}

	slot->buffer = source->clone();
	for (const auto& alias : d->namesOf(slot)) {
		emit bufferChanged(d->nameSpace, alias);
	}
	return true;
}

bool CommandContext::setBufferMimeTypes(const QString& name,
	const QStringList& mimeTypes) {
	const auto target = buffer(name);
	if (!target) {
		qWarning() << "CommandContext::setBufferMimeTypes: buffer" << name
			<< "is not found in" << d->nameSpace;
		return false;
	}

	// Набор хранится в самом буфере и общий для всех его владельцев:
	// дочерний контекст меняет его для всех, как и требует ссылочная модель.
	target->setMimeTypes(mimeTypes);
	const auto slot = d->findBufferSlot(name);
	// Буфер может быть унаследованным: тогда имён в этом контексте нет и
	// подписчики получают имя, под которым к нему обратились.
	QStringList names = d->namesOf(slot);
	if (names.isEmpty()) {
		names.append(name);
	}

	for (const auto& alias : names) {
		emit bufferChanged(d->nameSpace, alias);
	}
	return true;
}

bool CommandContext::setBufferMimeType(const QString& name, const QString& mimeType) {
	return setBufferMimeTypes(name, mimeType.isEmpty()
		? QStringList()
		: QStringList{ mimeType });
}

QStringList CommandContext::bufferMimeTypes(const QString& name) const {
	const auto target = buffer(name);
	return target ? target->mimeTypes() : QStringList();
}

QString CommandContext::bufferMimeType(const QString& name,
	const QString& defaultValue) const {
	const auto target = buffer(name);
	if (!target || target->mimeTypes().isEmpty()) {
		return defaultValue;
	}

	return target->mimeTypeString();
}

void CommandContext::registerContext(const QString& ns, std::weak_ptr<CommandContext> context) {
	// Повторная регистрация после того, как прежний контекст был уничтожен
	// (реестр хранит слабые ссылки), — это норма, а не конфликт.
	if (d->contexts.value(ns).lock()) {
		qWarning() << "CommandContext::registerNamespace:" << ns << "allready defined. Revrite.";
	}

	d->contexts[ns] = context;
}

std::shared_ptr<CommandContext> CommandContext::Private::childByName(const QString& childName) const {
	for (const auto& child : q->childContexts()) {
		if (child->name() == childName) {
			return child;
		}
	}

	return nullptr;
}

std::shared_ptr<CommandContext> CommandContext::documentsContext() {
	if (auto cached = d->documentsContext.lock()) {
		return cached;
	}

	if (auto existing = d->childByName(QString::fromLatin1(kDocumentsScope))) {
		// Документы не могут менять системные параметры: их контекст
		// открыт только для чтения.
		existing->setVariablesMode(VariablesMode::ReadOnly);
		d->documentsContext = existing;
		return existing;
	}

	auto created = createScopedContext(QString::fromLatin1(kDocumentsScope));
	created->setVariablesMode(VariablesMode::ReadOnly);
	d->documentsContext = created;
	return created;
}

std::shared_ptr<CommandContext> CommandContext::optionsContext() {
	// `.options` — единственный корневой контекст настроек: из вложенного
	// контекста обращаемся к глобальному.
	if (!isGlobalContext()) {
		return globalContext()->optionsContext();
	}

	if (auto cached = d->optionsContext.lock()) {
		return cached;
	}

	auto context = d->childByName(QString::fromLatin1(kOptionsScope));
	if (!context) {
		context = createScopedContext(QString::fromLatin1(kOptionsScope));
	}

	// Привилегированный контекст системных настроек: документ с ролью
	// SystemOptions работает в нём в режиме Mutable и видит глобальные
	// значения системных параметров.
	context->setInterceptor(createContextInterceptor(DocumentRule::SystemOptions));
	d->optionsContext = context;
	return context;
}

std::shared_ptr<CommandContext> CommandContext::namedScope(const QString& scopeName) {
	if (scopeName.isEmpty() || scopeName == QLatin1String(kDocumentsScope)) {
		return documentsContext();
	}

	if (scopeName == QLatin1String(kOptionsScope)) {
		return globalContext()->optionsContext();
	}

	// Прочие корневые scope: создаются при первом обращении, правила
	// назначает interceptor, который их запросил.
	auto global = globalContext();
	if (auto existing = global->context(QStringLiteral(".%1").arg(scopeName))) {
		return existing;
	}

	return global->createScopedContext(scopeName);
}

std::shared_ptr<CommandContext> CommandContext::documentContext(const QString& documentId) const {
	if (documentId.isEmpty()) {
		return nullptr;
	}

	// У глобального контекста nameSpace равен ".", поэтому базовый префикс
	// строится так же, как в конструкторе дочернего контекста.
	const auto base = isGlobalContext() ? QString() : d->nameSpace;
	const auto ns = QString("%1.%2.%3")
		.arg(base, QString::fromLatin1(kDocumentsScope), documentId);

	auto context = globalContext()->context(ns);
	if (!context || !context->isDocumentContext()) {
		return nullptr;
	}

	return context;
}

std::shared_ptr<CommandContext> CommandContext::createDocumentContext(const QString& documentId,
	DocumentRule rule) {
	auto interceptor = createContextInterceptor(rule);
	if (!interceptor) {
		qWarning() << "CommandContext::createDocumentContext: unknown document rule" << documentRuleName(rule);
		return nullptr;
	}

	// Правила роли решают, в каком контексте создаётся документ.
	auto scope = namedScope(interceptor->scopeName());
	if (!scope) {
		return nullptr;
	}

	// Документ, который сам является контекстом scope (`.options`):
	// отдельный узел не создаётся, контекст получает правила роли.
	if (interceptor->documentLivesInScope()) {
		scope->setInterceptor(std::move(interceptor));
		return scope;
	}

	if (documentId.isEmpty()) {
		return nullptr;
	}

	if (auto existing = scope->d->childByName(documentId)) {
		return existing;
	}

	auto created = scope->createScopedContext(documentId);
	created->setInterceptor(std::move(interceptor));
	emit scope->documentAttached(documentId);
	return created;
}

bool CommandContext::isDocumentContext() const {
	if (!d->parentContext) {
		return false;
	}

	return d->parentContext->name() == QString::fromLatin1(kDocumentsScope);
}

QString CommandContext::documentId() const {
	return isDocumentContext() ? d->name : QString();
}

std::shared_ptr<CommandContext> CommandContext::owningDocumentContext() const {
	auto current = d->parentContext;
	while (current) {
		if (current->isDocumentContext()) {
			return current;
		}

		current = current->parentContext();
	}

	return nullptr;
}

void CommandContext::notifyDocumentAttached(const QString& documentId) {
	emit documentAttached(documentId);
}

void CommandContext::notifyDocumentActivated(const QString& documentId) {
	emit documentActivated(documentId);
}

void CommandContext::notifyDocumentDeactivated() {
	emit documentDeactivated();
}

void CommandContext::notifyDocumentInvoked(const QString& documentId) {
	emit documentInvoked(documentId);
}

int CommandContext::pruneDeadContexts() {
	auto global = globalContext();
	if (!global) {
		return 0;
	}

	const int removed = global->pruneDeadSubtree();
	if (removed > 0) {
		qDebug() << "CommandContext: removed" << removed << "dead contexts";
	}

	return removed;
}

int CommandContext::pruneDeadSubtree() {
	int removed = 0;

	// Реестр хранит слабые ссылки: если владелец контекст уничтожил,
	// запись остаётся «мёртвой» и её пора убрать.
	for (auto it = d->contexts.begin(); it != d->contexts.end(); ) {
		if (it->expired()) {
			it = d->contexts.erase(it);
			removed++;
		}
		else {
			it++;
		}
	}

	// У живых детей могут быть собственные реестры.
	for (const auto& child : childContexts()) {
		removed += child->pruneDeadSubtree();
	}

	return removed;
}

