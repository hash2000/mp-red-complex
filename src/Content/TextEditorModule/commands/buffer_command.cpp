#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/context_buffer_command_support.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QStringList>

namespace {

using ContextBufferCommands::fail;
using ContextBufferCommands::hasParameter;
using ContextBufferCommands::mimeTypesParameter;
using ContextBufferCommands::stringParameter;

/// Контекст-получатель для copy/share: `target-context` либо исходный.
std::shared_ptr<CommandContext> targetContext(
	const std::shared_ptr<CommandContext>& commandContext,
	const std::shared_ptr<CommandContext>& fallback) {
	const QString requested = stringParameter(commandContext,
		QStringLiteral("target-context")).trimmed();
	if (requested.isEmpty()) {
		return fallback;
	}

	QString nameSpace = requested;
	if (!nameSpace.startsWith(QLatin1Char('.'))) {
		nameSpace.prepend(QLatin1Char('.'));
	}

	return commandContext->context(nameSpace);
}

QString summary(const ContextBuffer& buffer) {
	return QStringLiteral("%1 стр., %2 симв., mime: %3")
		.arg(buffer.lineCount())
		.arg(buffer.characterCount())
		.arg(buffer.mimeTypeString().isEmpty()
			? QStringLiteral("—") : buffer.mimeTypeString());
}

} // namespace

BufferCommand::BufferCommand(QObject* parent) : ICommand(parent) {
}

BufferCommand::~BufferCommand() = default;

QString BufferCommand::name() const {
	return QStringLiteral("buffer");
}

QString BufferCommand::description() const {
	return QStringLiteral("Управляет именованными буферами контекста");
}

QString BufferCommand::help() const {
	return QStringLiteral(
		"buffer action=<действие>, name=<имя>[, context=<namespace>]\n"
		"\n"
		"Буфер — именованное содержимое контекста (ContextBuffer). Буферы\n"
		"передаются между контекстами по ссылке, поэтому правка общего буфера\n"
		"видна всем владельцам; copy создаёт независимую копию.\n"
		"\n"
		"Действия:\n"
		"  create   — создать или заменить буфер; text=... либо from=<переменная>,\n"
		"             mime=text/plain[|другой/тип]\n"
		"  remove   — удалить собственный буфер\n"
		"  list     — таблица видимых буферов\n"
		"  info     — сведения о буфере\n"
		"  copy     — полная копия: name=<источник>, target=<новое имя>\n"
		"  share    — передать по ссылке: target-context=<namespace>, target=<имя>\n"
		"  load     — загрузить файл: path=<файл>, encoding=<кодек>\n"
		"  save     — сохранить: path=<файл> (по умолчанию путь источника)\n"
		"  clear    — очистить содержимое\n"
		"  set-text — заменить содержимое: text=... либо from=<переменная>\n"
		"  set-mime — заменить mime-типы: mime=текст/тип[|другой/тип]\n"
		"\n"
		"context — namespace рабочего контекста; по умолчанию вызывающая сторона.\n"
		"\n"
		"Примеры:\n"
		"  buffer action=create, name=doc, text=\"первая строка\\nвторая\"\n"
		"  buffer action=load, name=doc, path=data.txt, encoding=UTF-8\n"
		"  buffer action=copy, name=doc, target=backup\n"
		"  buffer action=share, name=doc, target-context=.documents.editor, target=doc");
}

bool BufferCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context) {
		return false;
	}

	if (!context->commandController()) {
		return false;
	}

	QString action = stringParameter(context, QStringLiteral("action"))
		.trimmed().toLower();
	if (action.isEmpty()) {
		// Без действия: список буферов либо сведения об указанном.
		action = hasParameter(context, QStringLiteral("name"))
			? QStringLiteral("info") : QStringLiteral("list");
	}

	return executeAction(context, action);
}

bool BufferCommand::executeAction(const std::shared_ptr<CommandContext>& context,
	const QString& action) {
	if (action == QLatin1String("create") || action == QLatin1String("set")) {
		return createBuffer(context);
	}
	if (action == QLatin1String("remove") || action == QLatin1String("delete")) {
		return removeBuffer(context);
	}
	if (action == QLatin1String("list")) {
		return listBuffers(context);
	}
	if (action == QLatin1String("info")) {
		return showBuffer(context);
	}
	if (action == QLatin1String("copy")) {
		return copyBuffer(context);
	}
	if (action == QLatin1String("share")) {
		return shareBuffer(context);
	}
	if (action == QLatin1String("load")) {
		return loadBuffer(context);
	}
	if (action == QLatin1String("save")) {
		return saveBuffer(context);
	}
	if (action == QLatin1String("clear")) {
		return clearBuffer(context);
	}
	if (action == QLatin1String("set-text") || action == QLatin1String("text")) {
		return setBufferText(context);
	}
	if (action == QLatin1String("set-mime") || action == QLatin1String("mime")) {
		return setBufferMime(context);
	}

	return fail(context, QStringLiteral("Неизвестное действие buffer: %1").arg(action));
}

bool BufferCommand::createBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст для буфера"));
	}

	QString text;
	if (hasParameter(context, QStringLiteral("text"))
		|| hasParameter(context, QStringLiteral("from"))) {
		QString error;
		if (!ContextBufferCommands::textArgument(context, text, error)) {
			return fail(context, error);
		}
	}

	const QStringList mimeTypes = mimeTypesParameter(context,
		{ QStringLiteral("text/plain") });

	// Собственный буфер с таким именем обновляется на месте: редакторы,
	// которые уже подключены к нему, сохраняют связь. Унаследованный буфер
	// не трогаем — создаём собственный, чтобы не менять базовый контекст.
	if (owner->ownBufferNames().contains(name)) {
		const auto existing = owner->buffer(name);
		if (!existing) {
			return fail(context, QStringLiteral("Буфер '%1' не найден").arg(name));
		}

		ContextBufferCommands::BufferWriteGuard access(existing, context.get());
		if (!access.acquired()) {
			return fail(context, QStringLiteral(
				"Буфер '%1' занят другим писателем: обновление недоступно")
				.arg(name));
		}

		existing->setText(text);
		existing->setMimeTypes(mimeTypes);
		context->commandController()->printSuccess(
			QStringLiteral("Буфер '%1' обновлён в %2: %3")
				.arg(name, owner->nameSpace(), summary(*existing)));
		return true;
	}

	auto buffer = std::make_shared<ContextBuffer>(text);
	buffer->setMimeTypes(mimeTypes);

	if (!owner->setBuffer(name, buffer)) {
		return fail(context, QStringLiteral(
			"Не удалось записать буфер '%1' в контекст %2")
			.arg(name, owner->nameSpace()));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' создан в %2: %3")
			.arg(name, owner->nameSpace(), summary(*buffer)));
	return true;
}

bool BufferCommand::copyBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const QString target = stringParameter(context, QStringLiteral("target")).trimmed();
	if (target.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано имя копии: укажите target=..."));
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст для буфера"));
	}

	const auto destination = targetContext(context, owner);
	if (!destination) {
		return fail(context, QStringLiteral("Не найден контекст-получатель копии"));
	}

	if (destination.get() == owner.get()) {
		// Существующий собственный получатель обновляется на месте, поэтому
		// на время копирования нужен доступ писателя.
		if (owner->ownBufferNames().contains(target)) {
			const auto existing = owner->buffer(target);
			ContextBufferCommands::BufferWriteGuard access(existing, context.get());
			if (!access.acquired()) {
				return fail(context, QStringLiteral(
					"Буфер '%1' занят другим писателем: копирование недоступно")
					.arg(target));
			}

			if (!owner->copyBuffer(name, target)) {
				return fail(context, QStringLiteral(
					"Не удалось скопировать буфер '%1' в '%2' в контексте %3")
					.arg(name, target, owner->nameSpace()));
			}
		}
		else if (!owner->copyBuffer(name, target)) {
			return fail(context, QStringLiteral(
				"Не удалось скопировать буфер '%1' в '%2' в контексте %3")
				.arg(name, target, owner->nameSpace()));
		}
	}
	else {
		const auto source = owner->buffer(name);
		if (!source) {
			return fail(context, QStringLiteral("Буфер '%1' не найден в %2")
				.arg(name, owner->nameSpace()));
		}

		// Собственный получатель обновляется на месте; иначе в контексте
		// появляется собственная копия (базовый буфер не меняется).
		if (destination->ownBufferNames().contains(target)) {
			const auto existing = destination->buffer(target);
			ContextBufferCommands::BufferWriteGuard access(existing, context.get());
			if (!access.acquired()) {
				return fail(context, QStringLiteral(
					"Буфер '%1' занят другим писателем: копирование недоступно")
					.arg(target));
			}

			if (!existing || !existing->assignFrom(*source)) {
				return fail(context, QStringLiteral(
					"Не удалось обновить буфер '%1' в контексте %2")
					.arg(target, destination->nameSpace()));
			}
		}
		else if (!destination->setBuffer(target, source->clone())) {
			return fail(context, QStringLiteral(
				"Не удалось записать копию в контекст %1")
				.arg(destination->nameSpace()));
		}
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' скопирован в '%2' контекста %3")
			.arg(name, target, destination->nameSpace()));
	return true;
}

bool BufferCommand::shareBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст буфера"));
	}

	const auto source = owner->buffer(name);
	if (!source) {
		return fail(context, QStringLiteral("Буфер '%1' не найден в %2")
			.arg(name, owner->nameSpace()));
	}

	const auto destination = targetContext(context, owner);
	if (!destination) {
		return fail(context, QStringLiteral("Не найден контекст-получатель буфера"));
	}

	const QString target = stringParameter(context, QStringLiteral("target"),
		name).trimmed();

	// Передача по ссылке: в получатель кладётся тот же shared_ptr.
	if (!destination->setBuffer(target, source)) {
		return fail(context, QStringLiteral(
			"Не удалось передать буфер в контекст %1 (только для чтения?)")
			.arg(destination->nameSpace()));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' передан по ссылке в '%2' контекста %3")
			.arg(name, target, destination->nameSpace()));
	return true;
}

bool BufferCommand::loadBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const QString path = stringParameter(context, QStringLiteral("path")).trimmed();
	if (path.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задан файл: укажите path=..."));
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст для буфера"));
	}

	QString encoding = stringParameter(context, QStringLiteral("encoding")).trimmed();
	if (encoding.isEmpty()) {
		encoding = ContextBufferCommands::defaultEncoding(context);
	}

	const QStringList mimeTypes = mimeTypesParameter(context,
		{ QStringLiteral("text/plain") });

	// Собственный буфер загружается на месте: подключённые редакторы
	// получают уведомление и остаются связанными с той же сущностью.
	if (owner->ownBufferNames().contains(name)) {
		const auto existing = owner->buffer(name);
		if (!existing) {
			return fail(context, QStringLiteral("Буфер '%1' не найден").arg(name));
		}

		ContextBufferCommands::BufferWriteGuard access(existing, context.get());
		if (!access.acquired()) {
			return fail(context, QStringLiteral(
				"Буфер '%1' занят другим писателем: загрузка недоступна")
				.arg(name));
		}

		QString error;
		if (!existing->loadFile(path, encoding, &error)) {
			return fail(context, error);
		}
		existing->setMimeTypes(mimeTypes);

		context->commandController()->printSuccess(
			QStringLiteral("Буфер '%1' загружен из %2 (%3): %4")
				.arg(name, path, encoding, summary(*existing)));
		return true;
	}

	auto buffer = std::make_shared<ContextBuffer>();
	QString error;
	if (!buffer->loadFile(path, encoding, &error)) {
		return fail(context, error);
	}

	buffer->setMimeTypes(mimeTypes);

	if (!owner->setBuffer(name, buffer)) {
		return fail(context, QStringLiteral(
			"Не удалось записать буфер '%1' в контекст %2")
			.arg(name, owner->nameSpace()));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' загружен из %2 (%3): %4")
			.arg(name, path, encoding, summary(*buffer)));
	return true;
}

bool BufferCommand::saveBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст для буфера"));
	}

	const auto buffer = owner->buffer(name);
	if (!buffer) {
		return fail(context, QStringLiteral("Буфер '%1' не найден в %2")
			.arg(name, owner->nameSpace()));
	}

	QString path = stringParameter(context, QStringLiteral("path")).trimmed();
	if (path.isEmpty()) {
		path = buffer->path();
	}
	if (path.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задан файл сохранения: укажите path=..."));
	}

	QString error;
	if (!buffer->saveFile(path, &error)) {
		return fail(context, error);
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' сохранён в %2: %3")
			.arg(name, path, summary(*buffer)));
	return true;
}

bool BufferCommand::listBuffers(const std::shared_ptr<CommandContext>& context) {
	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст буферов"));
	}

	const QStringList names = owner->bufferNames();
	if (names.isEmpty()) {
		context->commandController()->print(
			QStringLiteral("В контексте %1 нет буферов").arg(owner->nameSpace()));
		return true;
	}

	ConsoleTable table({ QStringLiteral("имя"), QStringLiteral("строки"),
		QStringLiteral("символы"), QStringLiteral("mime"),
		QStringLiteral("курсоры") });
	table.setColumnAlignment(QStringLiteral("строки"), ConsoleTable::Right);
	table.setColumnAlignment(QStringLiteral("символы"), ConsoleTable::Right);

	for (const QString& name : names) {
		const auto buffer = owner->buffer(name);
		if (!buffer) {
			continue;
		}

		table.addRow({
			name,
			QString::number(buffer->lineCount()),
			QString::number(buffer->characterCount()),
			buffer->mimeTypeString(),
			QString::number(buffer->cursorCount())
			});
	}

	printConsole(context->commandController(), table);
	return true;
}

bool BufferCommand::showBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст буферов"));
	}

	const auto buffer = owner->buffer(name);
	if (!buffer) {
		return fail(context, QStringLiteral("Буфер '%1' не найден в %2")
			.arg(name, owner->nameSpace()));
	}

	ConsoleTable table({ QStringLiteral("параметр"), QStringLiteral("значение") });
	table.addRow({ QStringLiteral("имя"), name });
	table.addRow({ QStringLiteral("контекст"), owner->nameSpace() });
	table.addRow({ QStringLiteral("mime"), buffer->mimeTypeString() });
	table.addRow({ QStringLiteral("строки"), QString::number(buffer->lineCount()) });
	table.addRow({ QStringLiteral("символы"),
		QString::number(buffer->characterCount()) });
	table.addRow({ QStringLiteral("макс. длина строки"),
		QString::number(buffer->maxLineLength()) });
	table.addRow({ QStringLiteral("курсоры"),
		QString::number(buffer->cursorCount()) });
	table.addRow({ QStringLiteral("выделение, символов"),
		QString::number(buffer->selectionSize()) });
	table.addRow({ QStringLiteral("источник"),
		buffer->path().isEmpty() ? QStringLiteral("—") : buffer->path() });
	table.addRow({ QStringLiteral("кодировка"), buffer->encoding() });
	table.addRow({ QStringLiteral("изменённые страницы"),
		QString::number(buffer->changedPageCount()) });

	printConsole(context->commandController(), table);
	return true;
}

bool BufferCommand::setBufferText(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	QString text;
	QString error;
	if (!ContextBufferCommands::textArgument(context, text, error)) {
		return fail(context, error);
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	const auto buffer = owner ? owner->buffer(name) : nullptr;
	if (!buffer) {
		return fail(context, QStringLiteral("Буфер '%1' не найден").arg(name));
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер '%1' занят другим писателем: правка недоступна").arg(name));
	}

	if (!buffer->setText(text)) {
		return fail(context, QStringLiteral(
			"Не удалось заменить содержимое буфера '%1'").arg(name));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Содержимое буфера '%1' заменено: %2")
			.arg(name, summary(*buffer)));
	return true;
}

bool BufferCommand::setBufferMime(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	if (!hasParameter(context, QStringLiteral("mime"))) {
		return fail(context, QStringLiteral(
			"Не заданы mime-типы: укажите mime=..."));
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст буферов"));
	}

	const QStringList mimeTypes = mimeTypesParameter(context);
	if (!owner->setBufferMimeTypes(name, mimeTypes)) {
		return fail(context, QStringLiteral("Буфер '%1' не найден").arg(name));
	}

	context->commandController()->printSuccess(
		mimeTypes.isEmpty()
			? QStringLiteral("Mime-типы буфера '%1' очищены").arg(name)
			: QStringLiteral("Mime-типы буфера '%1': %2")
				.arg(name, mimeTypes.join(QStringLiteral(", "))));
	return true;
}

bool BufferCommand::removeBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	if (!owner) {
		return fail(context, QStringLiteral("Не найден контекст буферов"));
	}

	if (!owner->removeBuffer(name)) {
		return fail(context, QStringLiteral(
			"Буфер '%1' не удалён: его нет в контексте %2 или контекст только для чтения")
			.arg(name, owner->nameSpace()));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' удалён из %2").arg(name, owner->nameSpace()));
	return true;
}

bool BufferCommand::clearBuffer(const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return false;
	}

	const auto owner = ContextBufferCommands::workingContext(context);
	const auto buffer = owner ? owner->buffer(name) : nullptr;
	if (!buffer) {
		return fail(context, QStringLiteral("Буфер '%1' не найден").arg(name));
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер '%1' занят другим писателем: очистка недоступна").arg(name));
	}

	buffer->clear();
	context->commandController()->printSuccess(
		QStringLiteral("Буфер '%1' очищен").arg(name));
	return true;
}
