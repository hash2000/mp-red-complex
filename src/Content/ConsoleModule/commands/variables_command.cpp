#include "Content/ConsoleModule/commands/variables_command.h"
#include "Content/ConsoleModule/commands/context_console_support.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

namespace {
using ConsoleContextCommands::fail;
using ConsoleContextCommands::mimeTypeText;
using ConsoleContextCommands::valueText;
} // namespace

VariablesCommand::VariablesCommand(QObject* parent) : ICommand(parent) {
}

VariablesCommand::~VariablesCommand() = default;

QString VariablesCommand::name() const {
	return QStringLiteral("variables");
}

QString VariablesCommand::description() const {
	return QStringLiteral("Показывает переменные текущего контекста");
}

QString VariablesCommand::help() const {
	return QStringLiteral(
		"variables [context=<namespace>]\n"
		"Выводит таблицу видимых переменных контекста: имя, значение,\n"
		"mime-типы и происхождение (собственная или унаследованная).\n"
		"По умолчанию используется контекст, из которого вызвана команда.");
}

bool VariablesCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	const auto working = ConsoleContextCommands::workingContext(context);
	if (!working) {
		return fail(context, QStringLiteral("Не найден контекст переменных"));
	}

	const QVariantMap visible = working->variables();
	if (visible.isEmpty()) {
		context->commandController()->print(
			QStringLiteral("В контексте %1 нет переменных")
				.arg(working->nameSpace()));
		return true;
	}

	const QVariantMap own = working->ownVariables();
	ConsoleTable table({ QStringLiteral("имя"), QStringLiteral("значение"),
		QStringLiteral("mime"), QStringLiteral("происхождение") });

	for (auto it = visible.cbegin(); it != visible.cend(); ++it) {
		const QStringList mimeTypes = working->variableMimeTypes(it.key());
		table.addRow({
			it.key(),
			valueText(it.value(), mimeTypes),
			mimeTypeText(mimeTypes),
			own.contains(it.key())
				? QStringLiteral("собственная")
				: QStringLiteral("унаследованная")
			});
	}

	context->commandController()->print(
		QStringLiteral("Контекст: %1").arg(working->nameSpace()));
	printConsole(context->commandController(), table);
	return true;
}
