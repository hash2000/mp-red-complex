#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/context_buffer_command_support.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

namespace {

using ContextBufferCommands::boolParameter;
using ContextBufferCommands::fail;
using ContextBufferCommands::hasParameter;
using ContextBufferCommands::intParameter;
using ContextBufferCommands::stringParameter;

/// Буфер по параметру `name` в рабочем контексте команды.
std::shared_ptr<ContextBuffer> resolveBuffer(
	const std::shared_ptr<CommandContext>& context,
	std::shared_ptr<CommandContext>* owner = nullptr) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return nullptr;
	}

	const auto working = ContextBufferCommands::workingContext(context);
	if (owner) {
		*owner = working;
	}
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

QString cursorTitle(const ContextBufferCursor& cursor) {
	return QStringLiteral("%1:%2").arg(cursor.line).arg(cursor.column);
}

QString selectionTitle(const ContextBufferCursor& cursor) {
	if (!cursor.hasSelection()) {
		return QStringLiteral("—");
	}

	int startLine = 0;
	int startColumn = 0;
	int endLine = 0;
	int endColumn = 0;
	cursor.normalized(startLine, startColumn, endLine, endColumn);
	return QStringLiteral("%1:%2–%3:%4")
		.arg(startLine)
		.arg(startColumn)
		.arg(endLine)
		.arg(endColumn);
}

ContextBufferCursor cursorFromParameters(
	const std::shared_ptr<CommandContext>& context) {
	const int line = intParameter(context, QStringLiteral("line"), 0);
	const int column = intParameter(context, QStringLiteral("column"), 0);
	if (!hasParameter(context, QStringLiteral("anchor-line"))) {
		return ContextBufferCursor::caret(line, column);
	}

	const int anchorLine = intParameter(context, QStringLiteral("anchor-line"), 0);
	const int anchorColumn = intParameter(context,
		QStringLiteral("anchor-column"), 0);
	return ContextBufferCursor::selection(anchorLine, anchorColumn, line, column);
}

QString cursorSummary(const ContextBuffer& buffer) {
	return QStringLiteral("курсоров: %1, выделено символов: %2")
		.arg(buffer.cursorCount())
		.arg(buffer.selectionSize());
}

} // namespace

BufferCursorCommand::BufferCursorCommand(QObject* parent) : ICommand(parent) {
}

BufferCursorCommand::~BufferCursorCommand() = default;

QString BufferCursorCommand::name() const {
	return QStringLiteral("buffer-cursor");
}

QString BufferCursorCommand::description() const {
	return QStringLiteral("Управляет курсорами и выделением буфера контекста");
}

QString BufferCursorCommand::help() const {
	return QStringLiteral(
		"buffer-cursor action=<действие>, name=<буфер>[, context=<namespace>]\n"
		"\n"
		"Курсоры хранятся в буфере; действия применяются сразу ко всем курсорам.\n"
		"На одной строке — не больше одного курсора.\n"
		"\n"
		"Действия:\n"
		"  set        — заменить набор: line=, column=[, anchor-line=, anchor-column=]\n"
		"  add        — добавить курсор (или переместить курсор этой строки)\n"
		"  remove     — удалить курсор строки: line=\n"
		"  clear      — один курсор в начале буфера\n"
		"  list       — таблица курсоров\n"
		"  line-start — в начало строки (select=true — с выделением)\n"
		"  line-end   — в конец строки (select=true — с выделением)\n"
		"  to         — в позицию: line=, column= (select=true — с выделением)\n"
		"  by         — относительно места: lines=, columns= (select=true)\n"
		"  select-all — выделить весь буфер\n"
		"\n"
		"Примеры:\n"
		"  buffer-cursor action=set, name=doc, line=0, column=0\n"
		"  buffer-cursor action=add, name=doc, line=2, column=4\n"
		"  buffer-cursor action=line-end, name=doc, select=true\n"
		"  buffer-cursor action=by, name=doc, columns=3, select=true");
}

bool BufferCursorCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	QString action = stringParameter(context, QStringLiteral("action"))
		.trimmed().toLower();
	if (action.isEmpty()) {
		action = QStringLiteral("list");
	}

	if (action == QLatin1String("set")) {
		return setCursor(context);
	}
	if (action == QLatin1String("add")) {
		return addCursor(context);
	}
	if (action == QLatin1String("remove") || action == QLatin1String("delete")) {
		return removeCursor(context);
	}
	if (action == QLatin1String("clear")) {
		return clearCursors(context);
	}
	if (action == QLatin1String("list")) {
		return listCursors(context);
	}
	if (action == QLatin1String("line-start")
		|| action == QLatin1String("home")
		|| action == QLatin1String("line-end")
		|| action == QLatin1String("end")
		|| action == QLatin1String("to")
		|| action == QLatin1String("by")
		|| action == QLatin1String("select-all")) {
		return moveCursors(context, action);
	}

	return fail(context,
		QStringLiteral("Неизвестное действие buffer-cursor: %1").arg(action));
}

bool BufferCursorCommand::setCursor(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	buffer->setCursors({ cursorFromParameters(context) });
	context->commandController()->printSuccess(
		QStringLiteral("Курсор установлен: %1").arg(cursorSummary(*buffer)));
	return true;
}

bool BufferCursorCommand::addCursor(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	const ContextBufferCursor cursor = cursorFromParameters(context);
	buffer->addCursor(cursor.line, cursor.column,
		cursor.hasSelection() ? cursor.anchorLine : -1, cursor.anchorColumn);
	context->commandController()->printSuccess(
		QStringLiteral("Курсор добавлен: %1").arg(cursorSummary(*buffer)));
	return true;
}

bool BufferCursorCommand::removeCursor(const std::shared_ptr<CommandContext>& context) {
	if (!hasParameter(context, QStringLiteral("line"))) {
		return fail(context, QStringLiteral(
			"Не задана строка курсора: укажите line=..."));
	}

	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	const int line = intParameter(context, QStringLiteral("line"), 0);
	if (!buffer->removeCursorAtLine(line)) {
		return fail(context, QStringLiteral(
			"На строке %1 нет курсора").arg(line));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Курсор строки %1 удалён: %2")
			.arg(line).arg(cursorSummary(*buffer)));
	return true;
}

bool BufferCursorCommand::clearCursors(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	buffer->clearCursors();
	context->commandController()->printSuccess(
		QStringLiteral("Курсоры сброшены: %1").arg(cursorSummary(*buffer)));
	return true;
}

bool BufferCursorCommand::listCursors(const std::shared_ptr<CommandContext>& context) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	ConsoleTable table({ QStringLiteral("№"), QStringLiteral("строка"),
		QStringLiteral("колонка"), QStringLiteral("якорь"),
		QStringLiteral("выделение") });
	table.setColumnAlignment(QStringLiteral("№"), ConsoleTable::Right);
	table.setColumnAlignment(QStringLiteral("строка"), ConsoleTable::Right);
	table.setColumnAlignment(QStringLiteral("колонка"), ConsoleTable::Right);

	int index = 1;
	for (const ContextBufferCursor& cursor : buffer->cursors()) {
		table.addRow({
			QString::number(index++),
			QString::number(cursor.line),
			QString::number(cursor.column),
			QStringLiteral("%1:%2").arg(cursor.anchorLine).arg(cursor.anchorColumn),
			selectionTitle(cursor)
			});
	}

	printConsole(context->commandController(), table);
	return true;
}

bool BufferCursorCommand::moveCursors(const std::shared_ptr<CommandContext>& context,
	const QString& action) {
	const auto buffer = resolveBuffer(context);
	if (!buffer) {
		return false;
	}

	const bool keepAnchor = boolParameter(context, QStringLiteral("select"));

	if (action == QLatin1String("line-start")
		|| action == QLatin1String("home")) {
		buffer->moveCursorsToLineStart(keepAnchor);
	}
	else if (action == QLatin1String("line-end")
		|| action == QLatin1String("end")) {
		buffer->moveCursorsToLineEnd(keepAnchor);
	}
	else if (action == QLatin1String("to")) {
		buffer->moveCursorsTo(intParameter(context, QStringLiteral("line"), 0),
			intParameter(context, QStringLiteral("column"), 0), keepAnchor);
	}
	else if (action == QLatin1String("by")) {
		buffer->moveCursorsBy(intParameter(context, QStringLiteral("lines"), 0),
			intParameter(context, QStringLiteral("columns"), 0), keepAnchor);
	}
	else {
		buffer->selectAll();
	}

	context->commandController()->printSuccess(
		QStringLiteral("Курсоры перемещены: %1").arg(cursorSummary(*buffer)));
	return true;
}
