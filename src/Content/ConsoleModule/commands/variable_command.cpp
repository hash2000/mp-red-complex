#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/context_console_support.h"
#include "Libs/Engine/console/console_table.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

namespace {
using ConsoleContextCommands::fail;
using ConsoleContextCommands::hasParameter;
using ConsoleContextCommands::mimeTypeText;
using ConsoleContextCommands::valueText;

QString variableName(const std::shared_ptr<CommandContext>& context) {
	return ConsoleContextCommands::stringParameter(context,
		QStringLiteral("name")).trimmed();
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
		"variable action=<get|set|remove>, name=<имя>[, ...]\n"
		"\n"
		"  get    — показать значение и mime-типы (по умолчанию);\n"
		"           raw=true — вывести только значение\n"
		"  set    — записать значение: value=..., mime=<тип>\n"
		"           (без mime сохраняются текущие mime-типы переменной)\n"
		"  remove — удалить собственную переменную контекста\n"
		"\n"
		"context=<namespace> — другой контекст; по умолчанию вызывающая сторона.\n"
		"\n"
		"Примеры:\n"
		"  variable action=get, name=documents.text.encoding\n"
		"  variable action=set, name=count, value=3, mime=application/x-integer\n"
		"  variable action=set, name=flag, value=true, "
		"mime=application/x-boolean\n"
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
	context->commandController()->print(table);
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
