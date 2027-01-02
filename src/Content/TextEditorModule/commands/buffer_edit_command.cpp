#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/context_buffer_command_support.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

namespace {

using ContextBufferCommands::fail;
using ContextBufferCommands::hasParameter;
using ContextBufferCommands::intParameter;
using ContextBufferCommands::stringParameter;

std::shared_ptr<ContextBuffer> resolveBuffer(
	const std::shared_ptr<CommandContext>& context) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return nullptr;
	}

	const auto working = ContextBufferCommands::workingContext(context);
	if (!working) {
		fail(context, QStringLiteral("Не найден контекст буферов"));
		return nullptr;
	}

	const auto buffer = working->buffer(name);
	if (!buffer) {
		fail(context, QStringLiteral("Буфер '%1' не найден в %2")
			.arg(name, working->nameSpace()));
	}
	return buffer;
}

QString summary(const ContextBuffer& buffer) {
	return QStringLiteral("%1 стр., %2 симв., курсоров: %3, выделено: %4")
		.arg(buffer.lineCount())
		.arg(buffer.characterCount())
		.arg(buffer.cursorCount())
		.arg(buffer.selectionSize());
}

} // namespace

BufferEditCommand::BufferEditCommand(QObject* parent) : ICommand(parent) {
}

BufferEditCommand::~BufferEditCommand() = default;

QString BufferEditCommand::name() const {
	return QStringLiteral("buffer-edit");
}

QString BufferEditCommand::description() const {
	return QStringLiteral("Правит содержимое буфера контекста по всем курсорам");
}

QString BufferEditCommand::help() const {
	return QStringLiteral(
		"buffer-edit action=<действие>, name=<буфер>[, context=<namespace>]\n"
		"\n"
		"Правка применяется сразу ко всем курсорам буфера: выделения заменяются,\n"
		"текст без выделения вставляется в каретку.\n"
		"\n"
		"Действия:\n"
		"  insert         — вставить текст: text=... либо from=<переменная>\n"
		"  replace        — то же, что insert (явная замена выделения)\n"
		"  delete         — удалить выделение, иначе символ вперёд\n"
		"  backspace      — удалить выделение, иначе символ назад\n"
		"  replace-range  — заменить диапазон: start-line=, start-column=,\n"
		"                   end-line=, end-column=, text=...\n"
		"  append         — дописать текст в конец буфера\n"
		"\n"
		"Примеры:\n"
		"  buffer-edit action=insert, name=doc, text=\"hello\"\n"
		"  buffer-edit action=backspace, name=doc\n"
		"  buffer-edit action=replace-range, name=doc, start-line=0,\n"
		"    start-column=0, end-line=0, end-column=3, text=\"bye\"");
}

bool BufferEditCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	const QString action = stringParameter(context, QStringLiteral("action"))
		.trimmed().toLower();

	if (action == QLatin1String("insert") || action == QLatin1String("replace")) {
		return insertText(context);
	}
	if (action == QLatin1String("delete")) {
		return deleteText(context, false);
	}
	if (action == QLatin1String("backspace")) {
		return deleteText(context, true);
	}
	if (action == QLatin1String("replace-range")) {
		return replaceRange(context);
	}
	if (action == QLatin1String("append")) {
		return appendText(context);
	}

	if (action.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано действие buffer-edit: insert, replace, delete, "
			"backspace, replace-range или append"));
	}

	return fail(context,
		QStringLiteral("Неизвестное действие buffer-edit: %1").arg(action));
}

bool BufferEditCommand::insertText(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер занят другим писателем: правка недоступна"));
	}

	QString text;
	QString error;
	if (!ContextBufferCommands::textArgument(context, text, error)) {
		return fail(context, error);
	}

	if (!buffer->insertText(text)) {
		return fail(context, QStringLiteral(
			"Правка не выполнена: нет выделения и текст пуст"));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Текст вставлен: %1").arg(summary(*buffer)));
	return true;
}

bool BufferEditCommand::deleteText(const std::shared_ptr<CommandContext>& context,
	bool backwards) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер занят другим писателем: правка недоступна"));
	}

	if (!buffer->deleteAtCursors(backwards)) {
		return fail(context, QStringLiteral(
			"Удаление не выполнено: удалять нечего"));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Удалено: %1").arg(summary(*buffer)));
	return true;
}

bool BufferEditCommand::replaceRange(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер занят другим писателем: правка недоступна"));
	}

	QString text;
	if (hasParameter(context, QStringLiteral("text"))
		|| hasParameter(context, QStringLiteral("from"))) {
		QString error;
		if (!ContextBufferCommands::textArgument(context, text, error)) {
			return fail(context, error);
		}
	}

	if (!buffer->replaceRange(
		intParameter(context, QStringLiteral("start-line"), 0),
		intParameter(context, QStringLiteral("start-column"), 0),
		intParameter(context, QStringLiteral("end-line"), 0),
		intParameter(context, QStringLiteral("end-column"), 0),
		text)) {
		return fail(context, QStringLiteral(
			"Диапазон не заменён: координаты некорректны или текст не изменился"));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Диапазон заменён: %1").arg(summary(*buffer)));
	return true;
}

bool BufferEditCommand::appendText(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	ContextBufferCommands::BufferWriteGuard access(buffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер занят другим писателем: правка недоступна"));
	}

	QString text;
	QString error;
	if (!ContextBufferCommands::textArgument(context, text, error)) {
		return fail(context, error);
	}

	if (buffer->lineCount() <= 0) {
		return fail(context, QStringLiteral("Буфер пуст и не может быть дополнен"));
	}

	const int lastLine = buffer->lineCount() - 1;
	const int lastColumn = buffer->lineAt(lastLine).size();
	if (!buffer->replaceRange(lastLine, lastColumn, lastLine, lastColumn, text)) {
		return fail(context, QStringLiteral(
			"Текст не дописан: не изменилось содержимое"));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Текст дописан: %1").arg(summary(*buffer)));
	return true;
}
