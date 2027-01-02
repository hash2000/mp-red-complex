#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/context_console_support.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace {
using ConsoleContextCommands::fail;
using ConsoleContextCommands::hasParameter;
using ConsoleContextCommands::mimeTypeText;
using ConsoleContextCommands::valueText;

bool hasMimeType(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

QString variableName(const std::shared_ptr<CommandContext>& context) {
	return ConsoleContextCommands::stringParameter(context,
		QStringLiteral("name")).trimmed();
}

/// Mime-типы значения, которое переносится в контекст документа: служебные
/// пометки узла маршрутизатора (команда, параметр команды, контекстная
/// переменная) к состоянию документа не относятся.
QStringList documentStateMimeTypes(const QStringList& mimeTypes) {
	QStringList result;
	for (const auto& raw : mimeTypes) {
		const auto mime = raw.trimmed();
		if (mime.isEmpty()
			|| hasMimeType({ mime }, PropertyMimeType::kCommand)
			|| hasMimeType({ mime }, PropertyMimeType::kCommandParameter)
			|| hasMimeType({ mime }, PropertyMimeType::kContextVariable)) {
			continue;
		}

		if (!result.contains(mime, Qt::CaseInsensitive)) {
			result.append(mime);
		}
	}

	return result;
}

void appendNames(QStringList& names, const QJsonArray& array) {
	for (const auto& item : array) {
		if (!item.isString()) {
			continue;
		}

		const auto name = item.toString().trimmed();
		if (!name.isEmpty()) {
			names.append(name);
		}
	}
}

/// Имена переменных из параметра `names` (JSON-массив или список строк).
QStringList requestedNames(const std::shared_ptr<CommandContext>& context) {
	if (!hasParameter(context, QStringLiteral("names"))) {
		return {};
	}

	const auto value = ConsoleContextCommands::parameterValue(context, QStringLiteral("names"));
	QStringList names;
	if (value.typeId() == QMetaType::QJsonDocument) {
		appendNames(names, value.toJsonDocument().array());
	}
	else if (value.typeId() == QMetaType::QJsonArray) {
		appendNames(names, value.toJsonArray());
	}
	else {
		appendNames(names, QJsonArray::fromStringList(value.toStringList()));
	}

	names.removeDuplicates();
	return names;
}

/// Контекст по параметру-имени; пустой параметр даёт fallback.
std::shared_ptr<CommandContext> contextByParameter(
	const std::shared_ptr<CommandContext>& context, const QString& parameter,
	const std::shared_ptr<CommandContext>& fallback) {
	const auto requested = ConsoleContextCommands::stringParameter(context, parameter).trimmed();
	if (requested.isEmpty()) {
		return fallback;
	}

	QString nameSpace = requested;
	if (!nameSpace.startsWith(QLatin1Char('.'))) {
		nameSpace.prepend(QLatin1Char('.'));
	}

	return context->context(nameSpace);
}

/// Mime-типы для нового значения, если пользователь не задал `mime`:
/// типизированные значения DSL сохраняют свой тип.
QStringList inferredMimeTypes(const QVariant& value) {
	switch (value.typeId()) {
	case QMetaType::Bool:
		return { QStringLiteral("application/x-boolean") };
	case QMetaType::Int:
	case QMetaType::LongLong:
		return { QStringLiteral("application/x-integer") };
	case QMetaType::Double:
		return { QStringLiteral("application/x-number") };
	case QMetaType::QJsonDocument:
		return { QStringLiteral("application/json") };
	default:
		break;
	}

	const QString typeName = value.metaType().name();
	if (typeName == QLatin1String("QDomDocument")) {
		return { QStringLiteral("application/xml") };
	}
	if (typeName.startsWith(QLatin1String("QMap"))) {
		return { QStringLiteral("text/x-ini") };
	}

	return { };
}
} // namespace

VariableCommand::VariableCommand(QObject* parent) : ICommand(parent) {
}

VariableCommand::~VariableCommand() = default;

QString VariableCommand::name() const {
	return QStringLiteral("variable");
}

QString VariableCommand::description() const {
	return QStringLiteral("Читает и записывает переменную контекста");
}

QString VariableCommand::help() const {
	return QStringLiteral(
		"variable action=<get|set|set-many|remove>, name=<имя>[, ...]\n"
		"\n"
		"  get      — показать значение и mime-типы (по умолчанию);\n"
		"             raw=true — вывести только значение\n"
		"  set      — записать значение: value=..., mime=<тип>\n"
		"             (без mime сохраняются текущие mime-типы переменной)\n"
		"  set-many — перезаписать несколько переменных значениями из\n"
		"             контекста-источника: source=<namespace> (по умолчанию\n"
		"             вызывающая сторона), names=<<json>>[\"имя\", ...]<</json>>\n"
		"             (без names копируются все собственные переменные)\n"
		"  remove   — удалить собственную переменную контекста\n"
		"\n"
		"context=<namespace> — другой контекст; по умолчанию вызывающая сторона.\n"
		"\n"
		"Примеры:\n"
		"  variable action=get, name=documents.text.encoding\n"
		"  variable action=set, name=count, value=3, mime=application/x-integer\n"
		"  variable action=set, name=flag, value=true, "
		"mime=application/x-boolean\n"
		"  variable action=set-many, context=.documents.notes\n"
		"  variable action=remove, name=count");
}

bool VariableCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	const QString action = ConsoleContextCommands::stringParameter(context,
		QStringLiteral("action")).trimmed().toLower();
	if (action.isEmpty() || action == QLatin1String("get")) {
		return getVariable(context);
	}
	if (action == QLatin1String("set")) {
		return setVariable(context);
	}
	if (action == QLatin1String("set-many")) {
		return setManyVariables(context);
	}
	if (action == QLatin1String("remove") || action == QLatin1String("delete")) {
		return removeVariable(context);
	}

	return fail(context,
		QStringLiteral("Неизвестное действие variable: %1").arg(action));
}

bool VariableCommand::getVariable(const std::shared_ptr<CommandContext>& context) {
	const auto working = ConsoleContextCommands::workingContext(context);
	if (!working) {
		return fail(context, QStringLiteral("Не найден контекст переменных"));
	}

	const QString name = variableName(context);
	if (name.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано имя переменной: укажите name=..."));
	}

	if (!working->hasVariable(name)) {
		return fail(context, QStringLiteral("Переменная '%1' не найдена в %2")
			.arg(name, working->nameSpace()));
	}

	const QVariant value = working->variable(name);
	const QStringList mimeTypes = working->variableMimeTypes(name);

	if (ConsoleContextCommands::boolParameter(context, QStringLiteral("raw"))) {
		context->commandController()->print(valueText(value, mimeTypes));
		return true;
	}

	ConsoleTable table({ QStringLiteral("имя"), QStringLiteral("значение"),
		QStringLiteral("mime") });
	table.addRow({ name, valueText(value, mimeTypes), mimeTypeText(mimeTypes) });
	printConsole(context->commandController(), table);
	return true;
}

bool VariableCommand::setVariable(const std::shared_ptr<CommandContext>& context) {
	const auto working = ConsoleContextCommands::workingContext(context);
	if (!working) {
		return fail(context, QStringLiteral("Не найден контекст переменных"));
	}

	const QString name = variableName(context);
	if (name.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано имя переменной: укажите name=..."));
	}

	if (!hasParameter(context, QStringLiteral("value"))) {
		return fail(context, QStringLiteral(
			"Не задано значение: укажите value=..."));
	}

	const QVariant rawValue = ConsoleContextCommands::parameterValue(context,
		QStringLiteral("value"));

	QStringList mimeTypes = ConsoleContextCommands::mimeTypesParameter(context);
	if (!hasParameter(context, QStringLiteral("mime"))) {
		mimeTypes = working->variableMimeTypes(name);
		if (mimeTypes.isEmpty()) {
			mimeTypes = inferredMimeTypes(rawValue);
		}
		if (mimeTypes.isEmpty()) {
			mimeTypes = { QStringLiteral("text/plain") };
		}
	}

	// Значения из DSL могут быть уже типизированы (json/xml/ini, числа,
	// bool). Если запрошен не text/plain, сохраняем исходный QVariant,
	// иначе разбираем текст по mime-типам.
	const bool typedValue = rawValue.isValid()
		&& rawValue.typeId() != QMetaType::QString
		&& !mimeTypes.contains(QStringLiteral("text/plain"), Qt::CaseInsensitive);
	const QVariant value = typedValue
		? rawValue
		: ConsoleContextCommands::parseValue(rawValue.toString(), mimeTypes);

	if (!working->setVariable(name, value)) {
		return fail(context, QStringLiteral(
			"Не удалось записать переменную '%1' в контекст %2")
			.arg(name, working->nameSpace()));
	}

	working->setVariableMimeTypes(name, mimeTypes);
	context->commandController()->printSuccess(
		QStringLiteral("Переменная '%1' сохранена в %2 (%3)")
			.arg(name, working->nameSpace(), mimeTypeText(mimeTypes)));
	return true;
}

bool VariableCommand::setManyVariables(const std::shared_ptr<CommandContext>& context) {
	if (!context || !context->commandController()) {
		return false;
	}

	// Куда писать: параметр `context` (по умолчанию — вызывающая сторона).
	const auto target = ConsoleContextCommands::workingContext(context);
	if (!target) {
		return fail(context, QStringLiteral("Не найден контекст переменных"));
	}

	// Откуда брать значения: параметр `source`, по умолчанию — вызывающая
	// сторона (для команды узла это контекст, в который сложены переменные
	// состояния документа).
	const auto caller = context->parentContext();
	const auto source = contextByParameter(context, QStringLiteral("source"),
		caller ? caller : target);
	if (!source) {
		return fail(context, QStringLiteral("Не найден контекст-источник переменных"));
	}

	QStringList names = requestedNames(context);
	if (names.isEmpty()) {
		// Без списка переносятся все собственные переменные источника.
		names = source->ownVariables().keys();
		names.sort();
	}

	QStringList notWritten;
	int written = 0;
	for (const auto& name : names) {
		if (name.isEmpty() || !source->hasVariable(name)) {
			continue;
		}

		if (!target->setVariable(name, source->variable(name))) {
			notWritten.append(name);
			continue;
		}

		target->setVariableMimeTypes(name, documentStateMimeTypes(source->variableMimeTypes(name)));
		written++;
	}

	auto* controller = context->commandController();
	if (written == 0) {
		return fail(context, QStringLiteral(
			"Не удалось записать переменные в контекст %1").arg(target->nameSpace()));
	}

	if (!notWritten.isEmpty()) {
		controller->printWarning(QStringLiteral("Не записаны переменные: %1")
			.arg(notWritten.join(QStringLiteral(", "))));
	}

	controller->printSuccess(QStringLiteral(
		"Перезаписаны переменные контекста %1: %2")
		.arg(target->nameSpace())
		.arg(written));
	return true;
}

bool VariableCommand::removeVariable(const std::shared_ptr<CommandContext>& context) {
	const auto working = ConsoleContextCommands::workingContext(context);
	if (!working) {
		return fail(context, QStringLiteral("Не найден контекст переменных"));
	}

	const QString name = variableName(context);
	if (name.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано имя переменной: укажите name=..."));
	}

	if (!working->removeVariable(name)) {
		return fail(context, QStringLiteral(
			"Переменная '%1' не удалена: её нет в контексте %2 или запись запрещена")
			.arg(name, working->nameSpace()));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Переменная '%1' удалена из %2")
			.arg(name, working->nameSpace()));
	return true;
}
