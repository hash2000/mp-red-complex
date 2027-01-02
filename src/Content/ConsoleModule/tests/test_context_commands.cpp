#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"

#include "Content/ConsoleModule/commands/buffers_command.h"
#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/variables_command.h"

#include <QCoreApplication>
#include <QSignalSpy>
#include <QVariantMap>
#include <QtTest/QtTest>

#include <memory>

namespace {

class ContextCommandsTestController : public CommandController {
public:
	ContextCommandsTestController() : CommandController(nullptr, nullptr) {
		processor = std::make_unique<CommandProcessor>(nullptr);
		processor->registerCommand(std::make_unique<VariablesCommand>());
		processor->registerCommand(std::make_unique<VariableCommand>());
		processor->registerCommand(std::make_unique<BuffersCommand>());
	}

	~ContextCommandsTestController() override = default;

	CommandProcessor* commandProcessor() const override {
		return processor.get();
	}
	ServicesRegistry* services() const override {
		return nullptr;
	}

	bool run(const QString& text,
		const std::shared_ptr<CommandContext>& context,
		QSignalSpy& output) {
		output.clear();
		const bool result = processor->execute(text, context);
		QCoreApplication::processEvents();
		return result;
	}

	QString collected(const QSignalSpy& output) const {
		QString result;
		for (int i = 0; i < output.count(); i++) {
			result += output.at(i).at(0).toString();
			result += QLatin1Char('\n');
		}
		return result;
	}

private:
	void initContext() override {
	}

	std::unique_ptr<CommandProcessor> processor;
};

} // namespace

class TestContextCommands : public QObject {
	Q_OBJECT

private slots:
	void testVariablesCommand_ListsOwnAndInherited();
	void testVariablesCommand_RendersMapValue();
	void testVariableCommand_GetSetRemoveAndMime();
	void testVariableCommand_SetManyOverwritesContextState();
	void testBuffersCommand_ListsVisibleBuffers();
};

void TestContextCommands::testVariablesCommand_ListsOwnAndInherited() {
	// Given: переменная в базовом контексте и собственная в дочернем
	ContextCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("ctx"));
	auto child = parent->createScopedContext(QStringLiteral("child"));
	QVERIFY(parent->setVariable(QStringLiteral("alpha"), QStringLiteral("one")));
	QVERIFY(child->setVariable(QStringLiteral("beta"), 7));
	child->setVariableMimeType(QStringLiteral("beta"),
		QStringLiteral("application/x-integer"));

	QSignalSpy output(&controller, &CommandController::outputRequested);

	// When
	QVERIFY(controller.run(QStringLiteral("variables"),
		child, output));

	// Then: видны обе переменные, происхождение различается
	const QString text = controller.collected(output);
	QVERIFY2(text.contains(QStringLiteral("beta")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("alpha")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("собственная")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("унаследованная")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("application/x-integer")),
		qPrintable(text));
}

void TestContextCommands::testVariablesCommand_RendersMapValue() {
	// Given: переменная-объект (так хранится `documents.active.context`)
	ContextCommandsTestController controller;
	auto context = controller.globalContext()->createScopedContext(
		QStringLiteral("ctx"));
	QVariantMap descriptor;
	descriptor.insert(QStringLiteral("namespace"),
		QStringLiteral(".documents.editor"));
	QVERIFY(context->setVariable(
		QStringLiteral("documents.active.context"), descriptor));

	QSignalSpy output(&controller, &CommandController::outputRequested);

	// When
	QVERIFY(controller.run(QStringLiteral("variables"), context, output));

	// Then: объект выводится данными, а не пустой строкой
	const QString table = controller.collected(output);
	QVERIFY2(table.contains(QStringLiteral("namespace")), qPrintable(table));
	QVERIFY2(table.contains(QStringLiteral(".documents.editor")),
		qPrintable(table));

	// raw=true — компактный JSON без HTML-таблицы
	QVERIFY(controller.run(QStringLiteral(
		"variable action=get, name=documents.active.context, raw=true"),
		context, output));
	QVERIFY2(controller.collected(output).contains(
		QStringLiteral("{\"namespace\":\".documents.editor\"}")),
		qPrintable(controller.collected(output)));
}

void TestContextCommands::testVariableCommand_GetSetRemoveAndMime() {
	// Given
	ContextCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("ctx"));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	// When: запись целого числа с mime-типом
	QVERIFY(controller.run(
		QStringLiteral("variable action=set, name=count, value=42, "
			"mime=application/x-integer"), parent, output));

	// Then
	QCOMPARE(parent->variable(QStringLiteral("count")).toInt(), 42);
	QCOMPARE(parent->variableMimeTypes(QStringLiteral("count")),
		QStringList({ QStringLiteral("application/x-integer") }));

	// When: тип не задан — он выводится из значения DSL
	QVERIFY(controller.run(
		QStringLiteral("variable action=set, name=inferred, value=5"),
		parent, output));
	QCOMPARE(parent->variable(QStringLiteral("inferred")).toDouble(), 5.0);
	QCOMPARE(parent->variableMimeTypes(QStringLiteral("inferred")),
		QStringList({ QStringLiteral("application/x-number") }));

	// When: запись JSON-блока с mime-типом
	QVERIFY(controller.run(
		QStringLiteral("variable action=set, name=json, "
			"value=<<json>>{\"a\":1}<</json>>, mime=application/json"),
		parent, output));
	QCOMPARE(parent->variable(QStringLiteral("json")).toJsonDocument()
		.object().value(QStringLiteral("a")).toInt(), 1);

	// When/Then: чтение значения
	QVERIFY(controller.run(
		QStringLiteral("variable action=get, name=count"), parent, output));
	QVERIFY2(controller.collected(output).contains(QStringLiteral("42")),
		qPrintable(controller.collected(output)));

	// When/Then: удаление
	QVERIFY(controller.run(
		QStringLiteral("variable action=remove, name=count"), parent, output));
	QVERIFY(!parent->hasVariable(QStringLiteral("count")));

	// Неизвестная переменная — ошибка
	QVERIFY(!controller.run(
		QStringLiteral("variable action=get, name=missing"), parent, output));
}

void TestContextCommands::testVariableCommand_SetManyOverwritesContextState() {
	// Given: контекст-источник с состоянием документа и контекст-приёмник
	ContextCommandsTestController controller;
	auto source = controller.globalContext()->createScopedContext(
		QStringLiteral("snapshot"));
	auto target = controller.globalContext()->createDocumentContext(
		QStringLiteral("notes"));

	QVERIFY(source->setVariable(QStringLiteral("title"), QStringLiteral("Заметки")));
	QVERIFY(source->setVariable(QStringLiteral("count"), 3));
	source->setVariableMimeType(QStringLiteral("count"),
		QStringLiteral("application/x-integer"));
	QVERIFY(source->setVariable(QStringLiteral("flag"), true));
	// Служебные пометки узла маршрутизатора в состояние документа не входят.
	source->setVariableMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain"),
			QStringLiteral("application/x-mp-context-variable"),
			QStringLiteral("application/x-mp-command-parameter") });

	QSignalSpy output(&controller, &CommandController::outputRequested);

	// When: команда узла перезаписывает переменные указанного контекста
	QVERIFY(controller.run(
		QStringLiteral("variable action=set-many, context=\".documents.notes\""),
		source, output));

	// Then
	QCOMPARE(target->variable(QStringLiteral("title")).toString(),
		QStringLiteral("Заметки"));
	QCOMPARE(target->variable(QStringLiteral("count")).toInt(), 3);
	QCOMPARE(target->variableMimeTypes(QStringLiteral("count")),
		QStringList({ QStringLiteral("application/x-integer") }));
	QCOMPARE(target->variable(QStringLiteral("flag")).toBool(), true);
	QCOMPARE(target->variableMimeTypes(QStringLiteral("title")),
		QStringList({ QStringLiteral("text/plain") }));

	// When: задан список имён — переносятся только они
	QVERIFY(source->setVariable(QStringLiteral("other"), QStringLiteral("x")));
	QVERIFY(controller.run(QStringLiteral(
		"variable action=set-many, context=\".documents.notes\", "
		"names=<<json>>[\"other\"]<</json>>"), source, output));

	QCOMPARE(target->variable(QStringLiteral("other")).toString(), QStringLiteral("x"));

	// Неизвестный контекст — ошибка
	QVERIFY(!controller.run(
		QStringLiteral("variable action=set-many, context=\".documents.missing\""),
		source, output));
}

void TestContextCommands::testBuffersCommand_ListsVisibleBuffers() {
	// Given: буфер в базовом контексте
	ContextCommandsTestController controller;
	auto parent = controller.globalContext()->createScopedContext(
		QStringLiteral("ctx"));
	auto child = parent->createScopedContext(QStringLiteral("child"));
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("one\ntwo"));
	QVERIFY(parent->setBuffer(QStringLiteral("data"), buffer));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	// When
	QVERIFY(controller.run(QStringLiteral("buffers"),
		child, output));

	// Then
	const QString text = controller.collected(output);
	QVERIFY2(text.contains(QStringLiteral("data")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("свободен")), qPrintable(text));
	QVERIFY2(text.contains(QStringLiteral("унаследованный")), qPrintable(text));
}

QTEST_MAIN(TestContextCommands)
#include "test_context_commands.moc"
