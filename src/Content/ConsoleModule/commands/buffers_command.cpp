#include "Content/ConsoleModule/commands/buffers_command.h"
#include "Content/ConsoleModule/commands/context_console_support.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

namespace {
using ConsoleContextCommands::fail;
using ConsoleContextCommands::mimeTypeText;
} // namespace

BuffersCommand::BuffersCommand(QObject* parent) : ICommand(parent) {
}

BuffersCommand::~BuffersCommand() = default;

QString BuffersCommand::name() const {
	return QStringLiteral("buffers");
}

QString BuffersCommand::description() const {
	return QStringLiteral("Показывает буферы текущего контекста");
}

QString BuffersCommand::help() const {
	return QStringLiteral(
		"buffers [context=<namespace>]\n"
		"Выводит таблицу видимых буферов контекста: имя, строки, mime-типы,\n"
		"курсоры, доступ писателя и происхождение.\n"
		"По умолчанию используется контекст, из которого вызвана команда.");
}

bool BuffersCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	const auto working = ConsoleContextCommands::workingContext(context);
	if (!working) {
		return fail(context, QStringLiteral("Не найден контекст буферов"));
	}

	const QStringList names = working->bufferNames();
	if (names.isEmpty()) {
		context->commandController()->print(
			QStringLiteral("В контексте %1 нет буферов")
				.arg(working->nameSpace()));
		return true;
	}

	const QStringList own = working->ownBufferNames();
	ConsoleTable table({ QStringLiteral("имя"), QStringLiteral("строки"),
		QStringLiteral("mime"), QStringLiteral("курсоры"),
		QStringLiteral("доступ"), QStringLiteral("происхождение") });
	table.setColumnAlignment(QStringLiteral("строки"), ConsoleTable::Right);
	table.setColumnAlignment(QStringLiteral("курсоры"), ConsoleTable::Right);

	for (const QString& name : names) {
		const auto buffer = working->buffer(name);
		if (!buffer) {
			continue;
		}

		table.addRow({
			name,
			QString::number(buffer->lineCount()),
			mimeTypeText(buffer->mimeTypes()),
			QString::number(buffer->cursorCount()),
			buffer->isWriteAccessFree()
				? QStringLiteral("свободен")
				: QStringLiteral("занят писателем"),
			own.contains(name)
				? QStringLiteral("собственный")
				: QStringLiteral("унаследованный")
			});
	}

	context->commandController()->print(
		QStringLiteral("Контекст: %1").arg(working->nameSpace()));
	printConsole(context->commandController(), table);
	return true;
}
