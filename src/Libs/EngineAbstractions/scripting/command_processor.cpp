#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include "Libs/EngineAbstractions/scripting/parser/commands/parser_command.h"
#include "Libs/EngineAbstractions/scripting/parser/i_ast.h"
#include "Libs/EngineAbstractions/scripting/parser/source_cursor.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {

/// Блок подстановки значения переменной контекста в значение параметра.
const QRegularExpression& variableBlockExpression() {
	static const QRegularExpression expression(QStringLiteral(R"(\{\{\s*([^{}]+?)\s*\}\})"));
	return expression;
}

/// Текст значения переменной для подстановки. Структуры выводятся компактным
/// JSON, двоичные данные — как текст UTF-8: подставляется именно значение.
QString substitutionText(const QVariant& value) {
	const auto type = value.metaType().id();
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList
		|| type == QMetaType::QVariantHash) {
		return QString::fromUtf8(QJsonDocument::fromVariant(value)
			.toJson(QJsonDocument::Compact));
	}

	if (type == QMetaType::QJsonDocument) {
		const auto document = value.toJsonDocument();
		if (document.isNull()) {
			return QString();
		}

		return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
	}

	if (type == QMetaType::QJsonObject) {
		return QString::fromUtf8(QJsonDocument(value.toJsonObject())
			.toJson(QJsonDocument::Compact));
	}

	if (type == QMetaType::QJsonArray) {
		return QString::fromUtf8(QJsonDocument(value.toJsonArray())
			.toJson(QJsonDocument::Compact));
	}

	if (type == QMetaType::QByteArray) {
		return QString::fromUtf8(value.toByteArray());
	}

	return value.toString();
}

} // namespace

class CommandProcessor::Private {
public:
	/// Разобранный параметр вызова команды.
	struct Parameter {
		QString name;
		QVariant value;
		QString mimeType;
	};

	Private(CommandProcessor* parent) : q(parent) { }
	CommandProcessor* q;

	Resources* resources;
	std::map<QString, std::unique_ptr<ICommand>> commands;

	static IAstPtr parseCommandLine(const QString& line, std::optional<ParseError>& error);
	static std::vector<Parameter> parametersOf(const IAstPtr& ast);

	ICommand* findCommandUnsafe(const QString& name) const;
	void printElapsedTimeForCommand(const QElapsedTimer& timer, bool success, std::shared_ptr<CommandContext> context);

	/// Создаёт контекст команды: дочерний к `parent`, с именем команды и режимом Mutable.
	std::shared_ptr<CommandContext> createCommandContext(const QString& name,
		const std::vector<Parameter>& parameters,
		std::shared_ptr<CommandContext> parent);

	/// Подставляет значения переменных контекста в значения параметров:
	/// блок `{{имя}}` заменяется значением переменной из контекста вызывающей
	/// стороны. false — переменной нет; ошибка печатается в консоль.
	bool substituteVariables(std::vector<Parameter>& parameters,
		const std::shared_ptr<CommandContext>& context);

	/// Выполняет команду с уже разобранными параметрами.
	bool executeWithParameters(const QString& name,
		std::vector<Parameter> parameters,
		std::shared_ptr<CommandContext> context);
};

CommandProcessor::CommandProcessor(Resources* resources, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
	d->resources = resources;
}

CommandProcessor::~CommandProcessor() = default;

IAstPtr CommandProcessor::Private::parseCommandLine(const QString& line, std::optional<ParseError>& error) {
	SourceCursor cursor(line);
	return ParserCommand().parse(cursor, error);
}

std::vector<CommandProcessor::Private::Parameter> CommandProcessor::Private::parametersOf(const IAstPtr& ast) {
	std::vector<Parameter> result;

	for (const auto& node : ast->children("parameter")) {
		Parameter parameter;
		parameter.name = node->parameter("name").toString();
		parameter.value = node->parameter("value");
		parameter.mimeType = node->parameter("mime-type").toString();
		result.push_back(std::move(parameter));
	}

	return result;
}

void CommandProcessor::Private::printElapsedTimeForCommand(const QElapsedTimer& timer, bool success, std::shared_ptr<CommandContext> context) {
	if (!context) {
		return;
	}

	const auto controller = context->commandController();
	const auto ms = timer.elapsed();
	const double secs = ms / 1000.0;
	const auto formatted = QString("Cmd elapsed %1 Sec")
		.arg(QString::number(secs, 'f', 2));

	if (success) {
		controller->printSuccess(formatted);
	}
	else {
		controller->printError(formatted);
	}
}

std::shared_ptr<CommandContext> CommandProcessor::Private::createCommandContext(const QString& name,
	const std::vector<Parameter>& parameters,
	std::shared_ptr<CommandContext> parent) {
	if (!parent) {
		return nullptr;
	}

	// Контекст команды — scoped-контекст вызывающей стороны. В дерево
	// namespace он не попадает: живёт только на время вызова, поэтому
	// повторные вызовы не конфликтуют по namespace.
	auto commandContext = parent->createScopedContext(name, false);

	// Параметры пишутся как собственные переменные контекста команды,
	// после чего контекст открывается для изменения переменных базовых контекстов.
	for (const auto& parameter : parameters) {
		commandContext->setVariable(parameter.name, parameter.value);
		commandContext->setVariableMimeType(parameter.name, parameter.mimeType);
	}

	commandContext->setVariablesMode(CommandContext::VariablesMode::Mutable);
	return commandContext;
}

bool CommandProcessor::Private::substituteVariables(std::vector<Parameter>& parameters,
	const std::shared_ptr<CommandContext>& context) {
	if (!context) {
		return false;
	}

	QStringList unresolved;
	for (auto& parameter : parameters) {
		// Подставляются только текстовые значения: числа, bool и блоки
		// разбора DSL пришли уже типизированными.
		if (parameter.value.metaType().id() != QMetaType::QString) {
			continue;
		}

		const auto text = parameter.value.toString();
		auto iterator = variableBlockExpression().globalMatch(text);
		if (!iterator.hasNext()) {
			continue;
		}

		QString result;
		int last = 0;
		while (iterator.hasNext()) {
			const auto match = iterator.next();
			result += text.mid(last, match.capturedStart() - last);
			last = match.capturedEnd();

			auto name = match.captured(1).trimmed();
			// Имя допустимо писать в стиле биндинга DSL: `{{.имя}}`.
			if (name.startsWith(QLatin1Char('.'))) {
				name.remove(0, 1);
			}

			if (!name.isEmpty() && context->hasVariable(name)) {
				result += substitutionText(context->variable(name));
				continue;
			}

			// Значения нет — блок остаётся как есть, ошибка печатается ниже.
			result += match.captured(0);
			if (!name.isEmpty() && !unresolved.contains(name)) {
				unresolved.append(name);
			}
		}

		result += text.mid(last);
		parameter.value = result;
	}

	if (unresolved.isEmpty()) {
		return true;
	}

	context->commandController()->printError(QString("В контексте нет переменной: %1")
		.arg(unresolved.join(QStringLiteral(", "))));
	return false;
}

bool CommandProcessor::Private::executeWithParameters(const QString& name,
	std::vector<Parameter> parameters,
	std::shared_ptr<CommandContext> context) {
	if (!context) {
		qWarning() << "CommandContext is null";
		return false;
	}

	const auto controller = context->commandController();

	auto command = findCommandUnsafe(name.toLower());
	if (!command) {
		controller->printError(QString("Command '%1' not found")
			.arg(name));
		return false;
	}

	// Проверка количества аргументов
	const auto argumentsCount = static_cast<int>(parameters.size());
	if (argumentsCount < command->minArgs()) {
		controller->printError(QString("Command '%1' requires at least %2 arguments")
			.arg(name)
			.arg(command->minArgs()));
		controller->print(QString("Usage: %1")
			.arg(command->help()));
		emit q->commandError(name, "Insufficient arguments");
		return false;
	}

	if (command->maxArgs() >= 0 && argumentsCount > command->maxArgs()) {
		controller->printError(QString("Command '%1' accepts at most %2 arguments")
			.arg(name)
			.arg(command->maxArgs()));
		controller->print(QString("Usage: %1")
			.arg(command->help()));
		emit q->commandError(name, "Too many arguments");
		return false;
	}

	// Подстановка в значения параметров выполняется до создания контекста
	// команды: значения берутся из контекста вызывающей стороны.
	if (!substituteVariables(parameters, context)) {
		emit q->commandError(name, "Context variable is not found");
		return false;
	}

	const auto commandContext = createCommandContext(name, parameters, context);
	if (!commandContext) {
		controller->printError(QString("Can't create context for command '%1'")
			.arg(name));
		return false;
	}

	bool success = false;
	try {
		success = command->execute(commandContext);
	}
	catch (const std::exception& e) {
		controller->printError(QString("Exception in command '%1': %2")
			.arg(name)
			.arg(e.what()));
		success = false;
	}
	catch (...) {
		controller->printError(QString("Unknown exception in command '%1'")
			.arg(name));
		success = false;
	}

	emit q->commandExecuted(name, success);
	return success;
}

void CommandProcessor::registerCommand(std::unique_ptr<ICommand> command) {
	QString name = command->name().toLower();
	if (d->commands.contains(name)) {
		qWarning() << "Command already registered:" << name;
		return;
	}

	d->commands.emplace(name, std::move(command));
}

bool CommandProcessor::executeCommand(const QString& commandName, const QMap<QString, QString>& args, std::shared_ptr<CommandContext> context) {
	std::vector<Private::Parameter> parameters;
	parameters.reserve(static_cast<size_t>(args.size()));

	for (auto it = args.cbegin(); it != args.cend(); it++) {
		parameters.push_back({ it.key(), it.value(), QString("text/plane") });
	}

	return d->executeWithParameters(commandName, parameters, context);
}

bool CommandProcessor::execute(const QString& commandLine, std::shared_ptr<CommandContext> context) {
	QElapsedTimer timer;
	timer.start();

	std::optional<ParseError> error;
	auto ast = Private::parseCommandLine(commandLine.trimmed(), error);
	if (!ast) {
		if (error.has_value() && context) {
			context->commandController()->printError(
				QString("Parse error at line %1, column %2: %3")
					.arg(error->location.line)
					.arg(error->location.column)
					.arg(error->message));
		}

		d->printElapsedTimeForCommand(timer, false, context);
		return true;
	}

	const auto commandName = ast->parameter("name").toString();
	auto result = d->executeWithParameters(commandName, Private::parametersOf(ast), context);
	d->printElapsedTimeForCommand(timer, result, context);
	return result;
}

QStringList CommandProcessor::availableCommands() const {
	QStringList result;
	for (auto it = d->commands.cbegin(); it != d->commands.cend(); it++) {
		result << it->first;
	}
	return result;
}

ICommand* CommandProcessor::findCommand(const QString& name) const {
	QString key = name.toLower();
	return d->findCommandUnsafe(key);
}

ICommand* CommandProcessor::Private::findCommandUnsafe(const QString& name) const {
	auto it = commands.find(name);
	return (it != commands.end()) ? it->second.get() : nullptr;
}
