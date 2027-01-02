#include "test_command.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include "Libs/EngineAbstractions/scripting/parser/commands/parser_command.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>

#include <memory>
#include <optional>
#include <utility>

namespace {

class TestCommandController : public CommandController {
public:
	TestCommandController() : CommandController(nullptr, nullptr) {
	}
	~TestCommandController() override = default;
	virtual CommandProcessor* commandProcessor() const override {
		return nullptr;
	}
	virtual ServicesRegistry* services() const {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

/// Команда-шпион: запоминает контекст, с которым её вызвали.
class SpyCommand : public ICommand {
public:
	explicit SpyCommand(QString name)
		: ICommand(nullptr)
		, _name(std::move(name)) {
	}

	bool execute(std::shared_ptr<CommandContext> context) override {
		executed = true;
		received = std::move(context);
		return true;
	}

	QString name() const override {
		return _name;
	}

	QString description() const override {
		return "Test command";
	}

	bool executed = false;
	std::shared_ptr<CommandContext> received;

private:
	QString _name;
};

} // namespace

void TestEngine::testParser_ParseCommand_ShouldReturnNameAndParameters() {
	// Given
	QString testScript = R"(windows action=create, target=fetch-api, id=42)";
	SourceCursor source(testScript);
	std::optional<ParseError> error;

	// When
	auto result = ParserCommand().parse(source, error);

	// Then
	QCOMPARE(error.has_value(), false);
	QVERIFY(result != nullptr);
	QCOMPARE(result->parameter("name").toString(), QString("windows"));

	const auto parameters = result->children("parameter");
	QCOMPARE(parameters.size(), size_t(3));

	QCOMPARE(parameters[0]->parameter("name").toString(), QString("action"));
	QCOMPARE(parameters[0]->parameter("value").toString(), QString("create"));
	QCOMPARE(parameters[0]->parameter("mime-type").toString(), QString("text/plane"));

	QCOMPARE(parameters[1]->parameter("name").toString(), QString("target"));
	QCOMPARE(parameters[1]->parameter("value").toString(), QString("fetch-api"));

	QCOMPARE(parameters[2]->parameter("name").toString(), QString("id"));
	QCOMPARE(parameters[2]->parameter("value").toInt(), 42);
}

void TestEngine::testParser_ParseCommand_ShouldParseQuotedAndBlockValues() {
	// Given
	QString testScript = R"(echo title="Hello world", body=<<json>>{"items":[1,2]}<</json>>)";
	SourceCursor source(testScript);
	std::optional<ParseError> error;

	// When
	auto result = ParserCommand().parse(source, error);

	// Then
	QCOMPARE(error.has_value(), false);
	QVERIFY(result != nullptr);
	QCOMPARE(result->parameter("name").toString(), QString("echo"));

	const auto parameters = result->children("parameter");
	QCOMPARE(parameters.size(), size_t(2));

	QCOMPARE(parameters[0]->parameter("value").toString(), QString("Hello world"));
	QCOMPARE(parameters[0]->parameter("mime-type").toString(), QString("text/plane"));

	const auto jsonMimeType = parameters[1]->parameter("mime-type").toString();
	QCOMPARE(jsonMimeType, QString("application/json"));

	const auto json = parameters[1]->parameter("value").toJsonDocument().object();
	QCOMPARE(json.value("items").toArray().size(), 2);
}

void TestEngine::testParser_ParseCommand_ShouldRejectLegacyBlockValues() {
	// Given: старый формат блока значения больше не поддерживается
	QString testScript = R"(echo body=<json>{"a":1}</json>)";
	SourceCursor source(testScript);
	std::optional<ParseError> error;

	// When
	auto result = ParserCommand().parse(source, error);

	// Then
	QVERIFY(result == nullptr);
	QCOMPARE(error.has_value(), true);
}

void TestEngine::testParser_ParseCommand_ShouldFailWithoutEquals() {
	// Given: старый синтаксис с двоеточием больше не поддерживается
	QString testScript = R"(echo action:create)";
	SourceCursor source(testScript);
	std::optional<ParseError> error;

	// When
	auto result = ParserCommand().parse(source, error);

	// Then
	QVERIFY(result == nullptr);
	QCOMPARE(error.has_value(), true);
}

void TestEngine::testParser_ParseCommand_ShouldRequireCommaSeparator() {
	// Given: параметры не разделены запятой
	QString testScript = R"(windows action=create target=fetch-api)";
	SourceCursor source(testScript);
	std::optional<ParseError> error;

	// When
	auto result = ParserCommand().parse(source, error);

	// Then
	QVERIFY(result == nullptr);
	QCOMPARE(error.has_value(), true);
}

void TestEngine::testCommandProcessor_Execute_CreatesMutableCommandContext() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	// When
	const auto result = processor.execute("probe action=create, id=42", ctl->globalContext());

	// Then
	QVERIFY(result);
	QVERIFY(spy->executed);
	QVERIFY(spy->received != nullptr);
	QCOMPARE(spy->received->name(), QString("probe"));
	QCOMPARE(spy->received->variablesMode(), CommandContext::VariablesMode::Mutable);
	QCOMPARE(spy->received->variable("action").toString(), QString("create"));
	QCOMPARE(spy->received->variable("id").toInt(), 42);
	QCOMPARE(spy->received->variableMimeType("action"), QString("text/plane"));
	QCOMPARE(spy->received->parentContext().get(), ctl->globalContext().get());
}

void TestEngine::testCommandProcessor_Execute_KeepsParentVariables() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	ctl->globalContext()->setVariable("action", "base");

	// When: параметр команды совпадает по имени с переменной базового контекста
	const auto result = processor.execute("probe action=create", ctl->globalContext());

	// Then: параметр остался в контексте команды, базовый контекст не изменился
	QVERIFY(result);
	QCOMPARE(spy->received->variable("action").toString(), QString("create"));
	QCOMPARE(ctl->globalContext()->variable("action").toString(), QString("base"));
}

void TestEngine::testCommandProcessor_Execute_SubstitutesContextVariables() {
	// Given: в контексте вызывающей стороны есть значения
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	ctl->globalContext()->setVariable("test.value", "hello");
	ctl->globalContext()->setVariable("count", 5);
	QVariantMap payload;
	payload.insert("a", 1);
	ctl->globalContext()->setVariable("payload", payload);

	// When: параметры ссылаются на переменные контекста
	const auto result = processor.execute(
		"probe test={{test.value}}, count={{count}}, "
		"text=prefix-{{test.value}}-suffix, body={{payload}}",
		ctl->globalContext());

	// Then: в параметры подставлены значения переменных
	QVERIFY(result);
	QVERIFY(spy->executed);
	QCOMPARE(spy->received->variable("test").toString(), QString("hello"));
	QCOMPARE(spy->received->variable("count").toString(), QString("5"));
	QCOMPARE(spy->received->variable("text").toString(), QString("prefix-hello-suffix"));
	QCOMPARE(spy->received->variable("body").toString(), QString("{\"a\":1}"));
	// Исходные переменные не изменились.
	QCOMPARE(ctl->globalContext()->variable("test.value").toString(), QString("hello"));
}

void TestEngine::testCommandProcessor_Execute_SubstitutesBindingStyleName() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	ctl->globalContext()->setVariable("documents.active.context", ".documents.notes");

	// When: имя записано в стиле биндинга DSL — с ведущей точкой
	const auto result = processor.execute(
		"probe context={{.documents.active.context}}", ctl->globalContext());

	// Then
	QVERIFY(result);
	QCOMPARE(spy->received->variable("context").toString(), QString(".documents.notes"));
}

void TestEngine::testCommandProcessor_Execute_FailsWithoutContextVariable() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	QSignalSpy output(ctl.get(), &CommandController::outputRequested);

	// When: переменной, на которую ссылается параметр, нет в контексте
	const auto result = processor.execute("probe test={{missing.value}}",
		ctl->globalContext());

	// Then: команда не выполнена, в консоль выведена ошибка
	QVERIFY(!result);
	QVERIFY(!spy->executed);
	QVERIFY(!ctl->globalContext()->context(".probe"));

	QCoreApplication::processEvents();
	QVERIFY(!output.isEmpty());

	QStringList messages;
	for (const auto& arguments : output) {
		messages.append(arguments.at(0).toString());
	}
	const auto error = messages.filter(QStringLiteral("В контексте нет переменной"));
	QVERIFY2(!error.isEmpty(), qPrintable(messages.join(QStringLiteral(" | "))));
	QVERIFY2(error.last().contains(QStringLiteral("missing.value")),
		qPrintable(error.last()));
}

void TestEngine::testCommandProcessor_ExecuteCommand_SubstitutesContextVariables() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	ctl->globalContext()->setVariable("target.name", "notes");

	// When: параметры передаются картой строк
	QMap<QString, QString> args;
	args.insert("name", "{{target.name}}");
	const auto result = processor.executeCommand("probe", args, ctl->globalContext());

	// Then
	QVERIFY(result);
	QCOMPARE(spy->received->variable("name").toString(), QString("notes"));
}

void TestEngine::testCommandProcessor_Execute_CommandContextIsScoped() {
	// Given
	auto ctl = std::make_unique<TestCommandController>();
	CommandProcessor processor(nullptr);

	auto command = std::make_unique<SpyCommand>("probe");
	auto* spy = command.get();
	processor.registerCommand(std::move(command));

	// When
	const auto result = processor.execute("probe action=create", ctl->globalContext());

	// Then: контекст команды — дочерний к вызывающей стороне и не попадает
	// в дерево namespace, поэтому повторные вызовы не конфликтуют.
	QVERIFY(result);
	QVERIFY(spy->received != nullptr);
	QCOMPARE(spy->received->parentContext().get(), ctl->globalContext().get());
	QCOMPARE(spy->received->nameSpace(), QString(".probe"));
	QVERIFY(!ctl->globalContext()->context(".probe"));
}
