#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/tab_color_editor.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/documents_active_context.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/ui/doc_area.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/main_window/new_document_dialog.h"
#include "Libs/DocumentsUI/ui/doc_widget_stub.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/commands/widget_zone_command.h"
#include "Libs/Resources/resources.h"

#include <QApplication>
#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QSpinBox>
#include <QStatusBar>
#include <QTemporaryDir>

#include "Libs/Base/background_task_registry.h"
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QtTest/QtTest>

#include <algorithm>
#include <memory>

namespace {

class TestCommandController : public DocumentsUiController {
public:
	explicit TestCommandController(Resources* resources = nullptr)
		: DocumentsUiController(resources, nullptr) {}
	~TestCommandController() override = default;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}
	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

/// Регистрирует простой виджет и считает вызовы фабрики.
struct WidgetFixture {
	int built = 0;

	explicit WidgetFixture(DocumentsUiController& controller) {
		controller.widgets()->registerFactory({ "Test.Widget", "test-widget", /*singletone*/ false,
			QStringLiteral("Тестовый виджет") },
			[this](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
				built++;
				auto* label = new QLabel(QStringLiteral("test"), handler.parent);
				label->setObjectName(QStringLiteral("TestWidget"));
				return label;
			});
	}
};

/// Метаданные тестового документа: по переменной каждого типа редактора.
class TestDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override {
		return {
			{ QStringLiteral("path"), { QString::fromLatin1(DocumentVariableMime::kFilePath) } },
			{ QStringLiteral("count"), { QString::fromLatin1(DocumentVariableMime::kInteger) } },
			{ QStringLiteral("enabled"), { QString::fromLatin1(DocumentVariableMime::kBoolean) } },
			{ QStringLiteral("note"), { QString::fromLatin1(DocumentVariableMime::kText) } }
		};
	}
};

/// Редактор свойства в PropertiesListWidget по идентификатору переменной.
template<typename T>
T* findPropertyEditor(PropertiesListWidget* properties, const QString& id) {
	for (auto* child : properties->findChildren<QWidget*>()) {
		if (child->property("propertyId").toString() != id) {
			continue;
		}

		if (auto* editor = qobject_cast<T*>(child)) {
			return editor;
		}
		if (auto* nested = child->findChild<T*>()) {
			return nested;
		}
	}

	return nullptr;
}

std::shared_ptr<CommandContext> commandContext(DocumentsUiController& controller,
	const QMap<QString, QVariant>& variables) {
	static int counter = 0;
	auto context = controller.globalContext()->createScopedContext(
		QStringLiteral("command-%1").arg(++counter));
	for (auto it = variables.cbegin(); it != variables.cend(); it++) {
		context->setVariable(it.key(), it.value());
	}
	return context;
}

} // namespace

class TestUiZones : public QObject {
	Q_OBJECT

private slots:
	void createWidgetInEveryZone();
	void repeatedIdReusesWidget();
	void idCannotMoveBetweenZones();
	void closeRemovesWidget();
	void declarativePanelKeepsType();
	void showAndListActions();
	void commandRunsThroughProcessor();
	void commandValidatesParameters();
	void widgetGetsDocumentContext();
	void documentCreatedFromDocumentNests();
	void variableChangeIsNotified();
	void documentAttachmentIsNotified();
	void documentActivationIsNotified();
	void activeDocumentContextIsPublished();
	void existingDocumentInvocationIsNotified();
	void registryDescribesTypes();
	void singletoneDocumentKeepsXtypeName();
	void singletoneCreateWidgetNormalizesId();
	void commandUsesRegistryDefaults();
	void documentStateIsStoredInContext();
	void commandParametersBecomeDocumentVariables();
	void commandAppliesMarkedNodeVariables();
	void createWidgetAppliesVariableMimeTypes();
	void sharedVariablesCopiedToCreator();
	void newDocumentDialogFiltersTypes();
	void newDocumentDialogFiltersByMetadataVariable();
	void newDocumentDialogUsesDocumentMetadata();
	void openFileUsesDocumentPathVariable();
	void openFileCreatesDocumentWithPathVariable();
	void dropFileOnDocumentAreaOpensNewDocumentDialog();
	void newDocumentDialogSortsByClass();
	void newDocumentDialogShowsTypeGlyph();
	void newDocumentDialogAcceptsOnDoubleClick();
	void propertiesListWidgetAddsAndRemoves();
	void registryBuildWrapsWidgetIntoDocument();
	void documentContentDoesNotStretchWindow();
	void statusBarKeepsHeightWithMultilineTaskLabel();
};

void TestUiZones::createWidgetInEveryZone() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);
	QCOMPARE(controller.mainWindow(), &window);

	QWidget* document = window.createWidget(QStringLiteral("doc"),
		MainWindow::WidgetKind::Document, QStringLiteral("Документ"),
		QStringLiteral("#"), [&fixture] { return fixture.built++, new QLabel(QStringLiteral("doc")); },
		QString(), QStringLiteral("test-widget"));
	QWidget* bottom = window.createWidget(QStringLiteral("info"),
		MainWindow::WidgetKind::BottomPanel, QStringLiteral("Вывод"),
		QStringLiteral(">"), [&fixture] { return fixture.built++, new QLabel(QStringLiteral("info")); },
		QString(), QStringLiteral("test-widget"));
	QWidget* side = window.createWidget(QStringLiteral("side"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Свойства"),
		QStringLiteral("*"), [&fixture] { return fixture.built++, new QLabel(QStringLiteral("side")); },
		QString(), QStringLiteral("test-widget"));

	QVERIFY(document);
	QVERIFY(bottom);
	QVERIFY(side);
	QCOMPARE(fixture.built, 3);
	QCOMPARE(window.widgetKind(QStringLiteral("doc")), std::optional<MainWindow::WidgetKind>(MainWindow::WidgetKind::Document));
	QCOMPARE(window.widgetKind(QStringLiteral("info")), std::optional<MainWindow::WidgetKind>(MainWindow::WidgetKind::BottomPanel));
	QCOMPARE(window.widgetKind(QStringLiteral("side")), std::optional<MainWindow::WidgetKind>(MainWindow::WidgetKind::SidePanel));
	QCOMPARE(window.widgetType(QStringLiteral("doc")), QStringLiteral("test-widget"));
	QCOMPARE(window.documentArea()->documents().size(), 1);
}

void TestUiZones::repeatedIdReusesWidget() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QWidget* first = window.createWidget(QStringLiteral("singleton"),
		MainWindow::WidgetKind::Document, QStringLiteral("Первый"), QString(),
		[&fixture] { return fixture.built++, new QLabel; });
	QWidget* second = window.createWidget(QStringLiteral("singleton"),
		MainWindow::WidgetKind::Document, QStringLiteral("Второй"), QString(),
		[&fixture] { return fixture.built++, new QLabel; });

	QVERIFY(first);
	QCOMPARE(second, first);
	QCOMPARE(fixture.built, 1);
	QCOMPARE(window.widgetTitle(QStringLiteral("singleton")), QStringLiteral("Первый"));
}

void TestUiZones::idCannotMoveBetweenZones() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);
	WidgetZoneCommand infoPanels(QStringLiteral("info-panels"), MainWindow::WidgetKind::BottomPanel);

	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "same" }
	})));
	QVERIFY(window.widget("same"));

	// Тот же id в другой области не создаётся и не подменяет виджет.
	QVERIFY(!infoPanels.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "same" }
	})));
	QCOMPARE(window.widgetKind("same"), std::optional<MainWindow::WidgetKind>(MainWindow::WidgetKind::Document));
	QCOMPARE(fixture.built, 1);
}

void TestUiZones::closeRemovesWidget() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);
	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "doc-1" }
	})));
	QCOMPARE(window.widgetIds().size(), 1);

	QVERIFY(documents.execute(commandContext(controller, { { "action", "close" }, { "id", "doc-1" } })));
	QVERIFY(!window.widget("doc-1"));
	QVERIFY(window.widgetIds().isEmpty());
	QVERIFY(window.documentArea()->documents().isEmpty());
}

void TestUiZones::declarativePanelKeepsType() {
	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	auto* panel = new QLabel;
	window.registerBottomPanel(QStringLiteral("console"), QStringLiteral(">"),
		QStringLiteral("Консоль"), panel, QString(), QStringLiteral("console"));

	QCOMPARE(window.widget(QLatin1String("console")), panel);
	QCOMPARE(window.widgetType(QStringLiteral("console")), QStringLiteral("console"));
	QCOMPARE(window.widgetKind(QStringLiteral("console")),
		std::optional<MainWindow::WidgetKind>(MainWindow::WidgetKind::BottomPanel));
}

void TestUiZones::showAndListActions() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);
	WidgetZoneCommand infoPanels(QStringLiteral("info-panels"), MainWindow::WidgetKind::BottomPanel);

	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "doc-show" }, { "title", "Заголовок" }
	})));
	QVERIFY(documents.execute(commandContext(controller, { { "action", "show" }, { "id", "doc-show" } })));
	QVERIFY(documents.execute(commandContext(controller, { { "action", "list" } })));
	// Чужая область не должна активировать этот id.
	QVERIFY(!infoPanels.execute(commandContext(controller, { { "action", "show" }, { "id", "doc-show" } })));
	QVERIFY(!documents.execute(commandContext(controller, { { "action", "show" }, { "id", "missing" } })));
	QCOMPARE(window.widgetTitle(QStringLiteral("doc-show")), QStringLiteral("Заголовок"));
}

void TestUiZones::commandRunsThroughProcessor() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	CommandProcessor processor(nullptr);
	processor.registerCommand(std::make_unique<WidgetZoneCommand>(
		QStringLiteral("documents"), MainWindow::WidgetKind::Document));
	QVERIFY(processor.findCommand(QStringLiteral("documents")));

	auto caller = controller.globalContext()->createScopedContext(QStringLiteral("console"));

	// Текстовый вызов проходит парсер и создаёт документ.
	QVERIFY(processor.execute(
		QStringLiteral("documents action=create, target=test-widget, id=parsed-id, title=\"Из консоли\""),
		caller));
	QVERIFY(window.widget(QStringLiteral("parsed-id")));
	QCOMPARE(window.widgetTitle(QStringLiteral("parsed-id")), QStringLiteral("Из консоли"));

	// Программный вызов с параметрами закрывает его.
	QVERIFY(processor.executeCommand(QStringLiteral("documents"),
		{ { QStringLiteral("action"), QStringLiteral("close") },
		  { QStringLiteral("id"), QStringLiteral("parsed-id") } }, caller));
	QVERIFY(!window.widget(QStringLiteral("parsed-id")));
	QCOMPARE(processor.availableCommands(), QStringList{ QStringLiteral("documents") });
}

void TestUiZones::commandValidatesParameters() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);

	// Без target создать нельзя.
	QVERIFY(!documents.execute(commandContext(controller, { { "action", "create" } })));
	// Неизвестный target — фабрика не найдена.
	QVERIFY(!documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "unknown-widget" }, { "id", "x" }
	})));
	// Закрытие неизвестного id.
	QVERIFY(!documents.execute(commandContext(controller, { { "action", "close" }, { "id", "x" } })));
	// Неизвестное действие.
	QVERIFY(!documents.execute(commandContext(controller, { { "action", "destroy" } })));

	QVERIFY(window.widgetIds().isEmpty());
}

void TestUiZones::widgetGetsDocumentContext() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	auto* document = window.createWidget(QStringLiteral("doc"),
		MainWindow::WidgetKind::Document, QStringLiteral("Документ"), QString(),
		[&fixture] { return fixture.built++, new QLabel(QStringLiteral("doc")); },
		QString(), QStringLiteral("test-widget"));
	QVERIFY(document);

	// Любой виджет любой зоны — документ со своим контекстом.
	auto* panel = window.createWidget(QStringLiteral("side"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Панель"), QString(),
		[&fixture] { return fixture.built++, new QLabel(QStringLiteral("side")); },
		QString(), QStringLiteral("test-widget"));
	QVERIFY(panel);

	auto documentContext = window.documentContext(QStringLiteral("doc"));
	auto panelContext = window.documentContext(QStringLiteral("side"));
	QVERIFY(documentContext);
	QVERIFY(panelContext);
	QVERIFY(documentContext->isDocumentContext());
	QCOMPARE(documentContext->documentId(), QStringLiteral("doc"));
	QCOMPARE(panelContext->documentId(), QStringLiteral("side"));
	QCOMPARE(documentContext->nameSpace(), QStringLiteral(".documents.doc"));
	// Документы ищутся среди документов своего создателя.
	QVERIFY(controller.globalContext()->documentContext(QStringLiteral("doc")));
	QCOMPARE(controller.documentsContext()->name(), QStringLiteral("documents"));
	QCOMPARE(window.document(QStringLiteral("doc"))->context(), documentContext);
}

void TestUiZones::documentCreatedFromDocumentNests() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	auto* explorer = window.createWidget(QStringLiteral("explorer"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Проводник"), QString(),
		[&fixture] { return fixture.built++, new QLabel(QStringLiteral("explorer")); },
		QString(), QStringLiteral("test-widget"));
	QVERIFY(explorer);

	auto explorerContext = window.documentContext(QStringLiteral("explorer"));
	QVERIFY(explorerContext);

	// Документ, созданный документом, попадает в его контекст документов.
	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);
	auto caller = explorerContext->createScopedContext(QStringLiteral("command"));
	caller->setVariable(QStringLiteral("action"), QStringLiteral("create"));
	caller->setVariable(QStringLiteral("target"), QStringLiteral("test-widget"));
	caller->setVariable(QStringLiteral("id"), QStringLiteral("editor"));
	QVERIFY(documents.execute(caller));

	auto editorContext = window.documentContext(QStringLiteral("editor"));
	QVERIFY(editorContext);
	QCOMPARE(editorContext->nameSpace(),
		QStringLiteral(".documents.explorer.documents.editor"));
	QCOMPARE(editorContext->owningDocumentContext(), explorerContext);
}

void TestUiZones::variableChangeIsNotified() {
	TestCommandController controller;
	auto context = controller.globalContext()->createScopedContext(QStringLiteral("view"));
	QSignalSpy spy(context.get(), &CommandContext::variableChanged);

	QVERIFY(context->setVariable(QStringLiteral("zoom"), 1));
	QCOMPARE(spy.count(), 1);

	const auto args = spy.takeFirst();
	QCOMPARE(args.at(0).toString(), QStringLiteral(".view"));
	QCOMPARE(args.at(1).toString(), QStringLiteral("zoom"));
	QVERIFY(!args.at(2).isValid());        // старого значения не было
	QCOMPARE(args.at(3).toInt(), 1);

	// Повторная запись того же значения не считается изменением.
	QVERIFY(context->setVariable(QStringLiteral("zoom"), 1));
	QCOMPARE(spy.count(), 0);

	QVERIFY(context->setVariable(QStringLiteral("zoom"), 2));
	QCOMPARE(spy.count(), 1);
	const auto changed = spy.takeFirst();
	QCOMPARE(changed.at(2).toInt(), 1);
	QCOMPARE(changed.at(3).toInt(), 2);
}

void TestUiZones::documentAttachmentIsNotified() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	auto documentsContext = controller.documentsContext();
	QVERIFY(documentsContext);
	QSignalSpy spy(documentsContext.get(), &CommandContext::documentAttached);

	QVERIFY(window.createWidget(QStringLiteral("doc"),
		MainWindow::WidgetKind::Document, QStringLiteral("Документ"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }, QString(), QStringLiteral("test-widget")));

	QCOMPARE(spy.count(), 1);
	QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("doc"));
}

void TestUiZones::documentActivationIsNotified() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVERIFY(window.createWidget(QStringLiteral("one"),
		MainWindow::WidgetKind::Document, QStringLiteral("Первый"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));
	QVERIFY(window.createWidget(QStringLiteral("two"),
		MainWindow::WidgetKind::Document, QStringLiteral("Второй"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));

	auto first = window.documentContext(QStringLiteral("one"));
	auto second = window.documentContext(QStringLiteral("two"));
	QVERIFY(first);
	QVERIFY(second);

	QSignalSpy firstActivated(first.get(), &CommandContext::documentActivated);
	QSignalSpy firstDeactivated(first.get(), &CommandContext::documentDeactivated);
	QSignalSpy secondActivated(second.get(), &CommandContext::documentActivated);

	window.showWidget(QStringLiteral("one"));
	QCOMPARE(window.activeDocumentId(), QStringLiteral("one"));
	QCOMPARE(firstActivated.count(), 1);

	window.showWidget(QStringLiteral("two"));
	QCOMPARE(window.activeDocumentId(), QStringLiteral("two"));
	QCOMPARE(firstDeactivated.count(), 1);
	QCOMPARE(secondActivated.count(), 1);
}

void TestUiZones::activeDocumentContextIsPublished() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVERIFY(window.createWidget(QStringLiteral("one"),
		MainWindow::WidgetKind::Document, QStringLiteral("Первый"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));
	QCOMPARE(DocumentsActiveContext::nameSpace(controller.globalContext()),
		QStringLiteral(".documents.one"));

	QVERIFY(window.createWidget(QStringLiteral("two"),
		MainWindow::WidgetKind::Document, QStringLiteral("Второй"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));
	QCOMPARE(DocumentsActiveContext::nameSpace(controller.globalContext()),
		QStringLiteral(".documents.two"));

	// Переключение вкладки в центральной области публикует её контекст.
	window.showWidget(QStringLiteral("one"));
	QCOMPARE(DocumentsActiveContext::nameSpace(controller.globalContext()),
		QStringLiteral(".documents.one"));

	// Активным документом считается документ центральной области:
	// боковая панель его не подменяет.
	QVERIFY(window.createWidget(QStringLiteral("panel"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Панель"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));
	QCOMPARE(DocumentsActiveContext::nameSpace(controller.globalContext()),
		QStringLiteral(".documents.one"));

	// Посторонняя запись (скрипт узла через `variable action=set-many` может
	// записать в переменную строку) не ломает систему: значение чинится и
	// снова описывает активный документ.
	controller.globalContext()->setVariable(DocumentsActiveContext::variableName(),
		QStringLiteral("/tmp/location"));
	QCOMPARE(DocumentsActiveContext::nameSpace(controller.globalContext()),
		QStringLiteral(".documents.one"));
	QCOMPARE(controller.globalContext()->variable(DocumentsActiveContext::variableName())
		.toString(), QStringLiteral(".documents.one"));
}

void TestUiZones::existingDocumentInvocationIsNotified() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVERIFY(window.createWidget(QStringLiteral("logger"),
		MainWindow::WidgetKind::BottomPanel, QStringLiteral("Журнал"), QString(),
		[&fixture] { return fixture.built++, new QLabel; }));

	auto loggerContext = window.documentContext(QStringLiteral("logger"));
	QVERIFY(loggerContext);
	QSignalSpy invoked(loggerContext.get(), &CommandContext::documentInvoked);

	// Повторное создание существующего документа — это вызов его другим документом.
	QVERIFY(window.createWidget(QStringLiteral("logger"),
		MainWindow::WidgetKind::BottomPanel, QStringLiteral("Журнал"), QString(),
		[&fixture] { return fixture.built++, new QLabel; },
		QString(), QString(), controller.documentsContext()));

	QCOMPARE(fixture.built, 1);   // фабрика повторно не вызывается
	QCOMPARE(invoked.count(), 1);
	QCOMPARE(invoked.at(0).at(0).toString(), QStringLiteral("logger"));
}

void TestUiZones::registryDescribesTypes() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerFactory({ "Test.Singleton", "test-singleton", /*singletone*/ true,
		QStringLiteral("Одиночный") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new QLabel(handler.title, handler.parent);
		});

	const auto types = controller.widgets()->types();
	QCOMPARE(types.size(), 2);
	QCOMPARE(types.at(0).xtype, QStringLiteral("test-singleton"));
	QCOMPARE(types.at(0).className, QStringLiteral("Test.Singleton"));
	QVERIFY(types.at(0).singletone);
	QCOMPARE(types.at(0).title, QStringLiteral("Одиночный"));

	QCOMPARE(types.at(1).xtype, QStringLiteral("test-widget"));
	QVERIFY(!types.at(1).singletone);
	QCOMPARE(types.at(1).title, QStringLiteral("Тестовый виджет"));

	// Поиск описания по xtype и по полному имени класса.
	const auto byClass = controller.widgets()->typeInfo(QStringLiteral("Test.Singleton"));
	QVERIFY(byClass);
	QCOMPARE(byClass->xtype, QStringLiteral("test-singleton"));
	QVERIFY(!controller.widgets()->typeInfo(QStringLiteral("unknown")));

	// Для singletone id всегда равен xtype, иначе сохраняется предложенный.
	QCOMPARE(controller.widgets()->documentId(QStringLiteral("test-singleton"),
		QStringLiteral("custom")), QStringLiteral("test-singleton"));
	QCOMPARE(controller.widgets()->documentId(QStringLiteral("test-widget"),
		QStringLiteral("custom")), QStringLiteral("custom"));

	// Метаданные документа ищутся и по xtype, и по полному имени класса.
	QVERIFY(!controller.widgets()->documentMetadata(QStringLiteral("test-widget")));
	controller.widgets()->registerDocumentMetadata(QStringLiteral("Test.Widget"),
		std::make_unique<TestDocumentMetadata>());

	const auto* metadata = controller.widgets()->documentMetadata(QStringLiteral("test-widget"));
	QVERIFY(metadata);
	QCOMPARE(metadata->variables().size(), 4);
	QCOMPARE(metadata->variables().first().name, QStringLiteral("path"));
	QCOMPARE(controller.widgets()->documentMetadata(QStringLiteral("Test.Widget")), metadata);
	QVERIFY(!controller.widgets()->documentMetadata(QStringLiteral("test-singleton")));
}

void TestUiZones::singletoneDocumentKeepsXtypeName() {
	TestCommandController controller;
	int built = 0;
	controller.widgets()->registerFactory({ "Test.Singleton", "test-singleton", /*singletone*/ true,
		QStringLiteral("Одиночный") },
		[&built](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			built++;
			return new QLabel(handler.title, handler.parent);
		});
	MainWindow window(controller.globalContext(), nullptr, false);
	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);

	// У команды передан id=test, но документ-синглтон получает имя xtype.
	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-singleton" }, { "id", "test" }
	})));
	QVERIFY(window.widget(QStringLiteral("test-singleton")));
	QVERIFY(!window.widget(QStringLiteral("test")));
	QCOMPARE(built, 1);
	QCOMPARE(window.widgetTitle(QStringLiteral("test-singleton")), QStringLiteral("Одиночный"));
	// Глиф по умолчанию задаёт тема, а не регистрация типа.
	QCOMPARE(window.document(QStringLiteral("test-singleton"))->glyph(),
		DocumentWidget::defaultGlyph());

	// Повторное создание с другим id активирует уже открытый документ.
	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-singleton" }, { "id", "other" }
	})));
	QCOMPARE(built, 1);
	QCOMPARE(window.widgetIds(MainWindow::WidgetKind::Document).size(), 1);
	QCOMPARE(window.activeDocumentId(), QStringLiteral("test-singleton"));
}

void TestUiZones::singletoneCreateWidgetNormalizesId() {
	TestCommandController controller;
	int built = 0;
	controller.widgets()->registerFactory({ "Test.Singleton", "test-singleton", /*singletone*/ true,
		QStringLiteral("Одиночный") },
		[&built](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			built++;
			return new QLabel(handler.title, handler.parent);
		});
	MainWindow window(controller.globalContext(), nullptr, false);

	// Имя singletone-документа приводится к xtype уже в createWidget,
	// поэтому фабрика вызывается один раз, а id=test не появляется.
	QVERIFY(window.createWidget(QStringLiteral("test"),
		MainWindow::WidgetKind::Document, QStringLiteral("Документ"), QString(),
		[&built] { return built++, new QLabel; }, QString(), QStringLiteral("test-singleton")));
	QVERIFY(window.widget(QStringLiteral("test-singleton")));
	QVERIFY(!window.widget(QStringLiteral("test")));
	QCOMPARE(built, 1);

	// Повторное создание с другим id активирует уже открытый документ.
	QVERIFY(window.createWidget(QStringLiteral("other"),
		MainWindow::WidgetKind::Document, QStringLiteral("Другой"), QString(),
		[&built] { return built++, new QLabel; }, QString(), QStringLiteral("test-singleton")));
	QCOMPARE(built, 1);
	QCOMPARE(window.widgetIds(MainWindow::WidgetKind::Document).size(), 1);
	QCOMPARE(window.activeDocumentId(), QStringLiteral("test-singleton"));
}

void TestUiZones::commandUsesRegistryDefaults() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);
	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);

	// Без title в команде берётся подпись из регистрации; глиф по умолчанию
	// задаёт тема (в тесте темы нет — действует глиф документа по умолчанию).
	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "defaults" }
	})));

	auto* document = window.document(QStringLiteral("defaults"));
	QVERIFY(document);
	QCOMPARE(document->title(), QStringLiteral("Тестовый виджет"));
	QCOMPARE(document->glyph(), DocumentWidget::defaultGlyph());
	QCOMPARE(window.widgetType(QStringLiteral("defaults")), QStringLiteral("test-widget"));
}

void TestUiZones::documentStateIsStoredInContext() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVERIFY(window.createWidget(QStringLiteral("doc"), MainWindow::WidgetKind::Document,
		QStringLiteral("Заголовок"), QStringLiteral("#"),
		[&fixture] { return fixture.built++, new QLabel(QStringLiteral("doc")); },
		QString(), QStringLiteral("test-widget"), controller.globalContext(),
		{ { QStringLiteral("path"), QStringLiteral("notes.txt") },
		  { QStringLiteral("count"), 42 } }));

	auto* document = window.document(QStringLiteral("doc"));
	auto context = window.documentContext(QStringLiteral("doc"));
	QVERIFY(document);
	QVERIFY(context);

	// Состояние документа живёт в переменных его контекста.
	QCOMPARE(context->ownVariables().value(QStringLiteral("title")).toString(),
		QStringLiteral("Заголовок"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("glyph")).toString(),
		QStringLiteral("#"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("path")).toString(),
		QStringLiteral("notes.txt"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("count")).toInt(), 42);

	// Изменение свойства документа обновляет контекст.
	document->setTitle(QStringLiteral("Новый"));
	QCOMPARE(context->variable(QStringLiteral("title")).toString(), QStringLiteral("Новый"));

	// Изменение переменной контекста обновляет документ.
	context->setVariable(QStringLiteral("title"), QStringLiteral("Из контекста"));
	QCOMPARE(document->title(), QStringLiteral("Из контекста"));

	// Значения по умолчанию создаются в контексте при чтении.
	QCOMPARE(document->variable(QStringLiteral("missing"), QStringLiteral("default")).toString(),
		QStringLiteral("default"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("missing")).toString(),
		QStringLiteral("default"));
}

void TestUiZones::commandParametersBecomeDocumentVariables() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);
	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);

	// Остальные параметры команды становятся переменными контекста документа.
	QVERIFY(documents.execute(commandContext(controller, {
		{ "action", "create" }, { "target", "test-widget" }, { "id", "vars" },
		{ "path", "hello.txt" }, { "count", 3 }
	})));

	auto context = window.documentContext(QStringLiteral("vars"));
	QVERIFY(context);
	QCOMPARE(context->ownVariables().value(QStringLiteral("path")).toString(),
		QStringLiteral("hello.txt"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("count")).toInt(), 3);
	// Служебные параметры команды в контекст документа не попадают.
	QVERIFY(!context->ownVariables().contains(QStringLiteral("action")));
	QVERIFY(!context->ownVariables().contains(QStringLiteral("target")));
}

void TestUiZones::commandAppliesMarkedNodeVariables() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);
	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);

	// Параметры узла SystemRouter помечены application/x-mp-context-variable:
	// при выполнении узла они попадают в контекст выполнения, а команда
	// создания документа передаёт их новому документу.
	const QString marker =
		QString::fromLatin1(DocumentVariableMime::kContextVariable);
	auto nodeContext = controller.globalContext()->createScopedContext(
		QStringLiteral("node"));
	nodeContext->setVariable(QStringLiteral("path"), QStringLiteral("C:/notes.txt"));
	nodeContext->setVariableMimeType(QStringLiteral("path"),
		QStringLiteral("text/x-file-path, ") + marker);
	nodeContext->setVariable(QStringLiteral("count"), 3);
	nodeContext->setVariableMimeType(QStringLiteral("count"),
		QStringLiteral("application/x-integer, ") + marker);
	nodeContext->setVariable(QStringLiteral("noise"), QStringLiteral("ignored"));

	// Контекст команды — дочерний к контексту узла, как в CommandProcessor.
	auto command = nodeContext->createScopedContext(QStringLiteral("documents"),
		/*registerInGlobal*/ false);
	command->setVariable(QStringLiteral("action"), QStringLiteral("create"));
	command->setVariable(QStringLiteral("target"), QStringLiteral("test-widget"));
	command->setVariable(QStringLiteral("id"), QStringLiteral("restored"));
	command->setVariablesMode(CommandContext::VariablesMode::Mutable);

	QVERIFY(documents.execute(command));

	auto context = window.documentContext(QStringLiteral("restored"));
	QVERIFY(context);
	QCOMPARE(context->ownVariables().value(QStringLiteral("path")).toString(),
		QStringLiteral("C:/notes.txt"));
	QCOMPARE(context->ownVariables().value(QStringLiteral("count")).toInt(), 3);
	// Непомеченные переменные контекста-источника в документ не попадают.
	QVERIFY(!context->ownVariables().contains(QStringLiteral("noise")));
}

void TestUiZones::createWidgetAppliesVariableMimeTypes() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVariantMap variables;
	variables.insert(QStringLiteral("path"), QStringLiteral("hello.txt"));
	variables.insert(QStringLiteral("count"), 3);

	// У переменной может быть несколько mime-типов: тип значения и пометка
	// shared, по которой значение передаётся в контекст создателя документа.
	QMap<QString, QStringList> variableMimeTypes;
	variableMimeTypes.insert(QStringLiteral("path"),
		{ QString::fromLatin1(DocumentVariableMime::kFilePath),
			QString::fromLatin1(DocumentVariableMime::kShared) });
	variableMimeTypes.insert(QStringLiteral("count"),
		{ QString::fromLatin1(DocumentVariableMime::kInteger) });

	QVERIFY(window.createWidget(QStringLiteral("mime"), MainWindow::WidgetKind::Document,
		QStringLiteral("Mime"), QString(),
		[&fixture] { return fixture.built++, new QLabel(QStringLiteral("mime")); },
		QString(), QStringLiteral("test-widget"), controller.globalContext(),
		variables, variableMimeTypes));

	auto context = window.documentContext(QStringLiteral("mime"));
	QVERIFY(context);
	QCOMPARE(context->variableMimeTypes(QStringLiteral("path")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kFilePath),
			QString::fromLatin1(DocumentVariableMime::kShared) }));
	QCOMPARE(context->variableMimeType(QStringLiteral("path")),
		QStringLiteral("text/x-file-path, application/x-mp-shared"));
	QCOMPARE(context->variableMimeTypes(QStringLiteral("count")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kInteger) }));
}

void TestUiZones::sharedVariablesCopiedToCreator() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);

	QVERIFY(window.createWidget(QStringLiteral("explorer"), MainWindow::WidgetKind::Document,
		QStringLiteral("Проводник"), QString(), [&fixture] {
			return fixture.built++, new QLabel(QStringLiteral("explorer"));
		}, QString(), QStringLiteral("test-widget"), controller.globalContext()));
	auto explorerContext = window.documentContext(QStringLiteral("explorer"));
	QVERIFY(explorerContext);

	auto caller = explorerContext->createScopedContext(QStringLiteral("open-editor"));
	caller->setVariable(QStringLiteral("action"), QStringLiteral("create"));
	caller->setVariable(QStringLiteral("target"), QStringLiteral("test-widget"));
	caller->setVariable(QStringLiteral("id"), QStringLiteral("editor"));
	caller->setVariable(QStringLiteral("data"), QStringLiteral("blob data"));
	caller->setVariableMimeType(QStringLiteral("data"),
		QString::fromLatin1(DocumentVariableMime::kShared));
	caller->setVariable(QStringLiteral("secret"), QStringLiteral("hidden"));
	caller->setVariableMimeType(QStringLiteral("secret"), QStringLiteral("text/plain"));

	WidgetZoneCommand documents(QStringLiteral("documents"), MainWindow::WidgetKind::Document);
	QVERIFY(documents.execute(caller));

	// Переменная, помеченная shared, скопирована в контекст создателя документа.
	QCOMPARE(explorerContext->variable(QStringLiteral("data")).toString(),
		QStringLiteral("blob data"));
	QCOMPARE(explorerContext->variableMimeType(QStringLiteral("data")),
		QString::fromLatin1(DocumentVariableMime::kShared));
	QVERIFY(!explorerContext->ownVariables().contains(QStringLiteral("secret")));

	auto editorContext = window.documentContext(QStringLiteral("editor"));
	QVERIFY(editorContext);
	QCOMPARE(editorContext->variable(QStringLiteral("data")).toString(),
		QStringLiteral("blob data"));
}

void TestUiZones::openFileUsesDocumentPathVariable() {
	TestCommandController controller;
	WidgetFixture fixture(controller);

	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	const auto firstPath = temporary.filePath(QStringLiteral("first.txt"));
	const auto secondPath = temporary.filePath(QStringLiteral("second.txt"));
	for (const auto& path : { firstPath, secondPath }) {
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("data");
	}

	MainWindow window(controller.globalContext(), nullptr, false);
	QVariantMap firstVariables;
	firstVariables.insert(QStringLiteral("path"), firstPath);
	QVariantMap secondVariables;
	secondVariables.insert(QStringLiteral("path"), secondPath);

	auto* first = qobject_cast<DocumentWidget*>(window.createWidget(
		QStringLiteral("first"), MainWindow::WidgetKind::Document,
		QStringLiteral("Первый"), QString(),
		[] { return new QLabel; }, QString(), QStringLiteral("test-widget"),
		controller.globalContext(), firstVariables));
	auto* second = qobject_cast<DocumentWidget*>(window.createWidget(
		QStringLiteral("second"), MainWindow::WidgetKind::Document,
		QStringLiteral("Второй"), QString(),
		[] { return new QLabel; }, QString(), QStringLiteral("test-widget"),
		controller.globalContext(), secondVariables));
	QVERIFY(first);
	QVERIFY(second);

	window.documentArea()->setCurrentDocument(second);
	QCOMPARE(window.documentArea()->currentDocument(), second);

	// Файл уже открыт: документ находится по переменной контекста `path`.
	window.openFile(firstPath);
	QCOMPARE(window.documentArea()->currentDocument(), first);
	QCOMPARE(window.documentArea()->documents().size(), 2);
}

void TestUiZones::openFileCreatesDocumentWithPathVariable() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerDocumentMetadata(QStringLiteral("Test.Widget"),
		std::make_unique<TestDocumentMetadata>());
	controller.widgets()->registerFactory({ "No.Metadata", "no-metadata", false,
		QStringLiteral("Без метаданных") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new QLabel(handler.title, handler.parent);
		});

	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	const auto path = temporary.filePath(QStringLiteral("document.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("file data");
	file.close();

	MainWindow window(controller.globalContext(), nullptr, false);
	bool dialogSeen = false;
	bool filterApplied = false;
	QTimer::singleShot(0, [&] {
		auto* dialog = qobject_cast<NewDocumentDialog*>(
			QApplication::activeModalWidget());
		if (!dialog) {
			return;
		}

		dialogSeen = true;
		auto* list = dialog->findChild<QListWidget*>(
			QStringLiteral("NewDocumentDialogTypes"));
		if (list) {
			int visible = 0;
			for (int row = 0; row < list->count(); row++) {
				if (!list->item(row)->isHidden()) {
					visible++;
				}
			}
			filterApplied = visible == 1;
		}
		dialog->accept();
	});

	window.openFile(path);
	QVERIFY(dialogSeen);
	QVERIFY(filterApplied);
	QCOMPARE(window.documentArea()->documents().size(), 1);

	auto* document = window.documentArea()->currentDocument();
	QVERIFY(document);
	auto context = document->context();
	QVERIFY(context);
	QCOMPARE(context->variable(QStringLiteral("path")).toString(), path);

	// Повторное открытие того же файла активирует созданный документ.
	window.openFile(path);
	QCOMPARE(window.documentArea()->documents().size(), 1);
	QCOMPARE(window.documentArea()->currentDocument(), document);
}

void TestUiZones::dropFileOnDocumentAreaOpensNewDocumentDialog() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerDocumentMetadata(QStringLiteral("Test.Widget"),
		std::make_unique<TestDocumentMetadata>());

	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());
	const auto path = temporary.filePath(QStringLiteral("dropped.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("dropped data");
	file.close();
	// Область документов отдаёт абсолютный путь файла.
	const auto droppedPath = QFileInfo(path).absoluteFilePath();

	MainWindow window(controller.globalContext(), nullptr, false);
	auto* area = window.documentArea();
	QVERIFY(area);
	QVERIFY(area->acceptDrops());

	// Текст и каталог область не принимает: она открывает только файлы.
	{
		QMimeData textData;
		textData.setText(QStringLiteral("text"));
		QDragEnterEvent textEvent(QPoint(10, 10), Qt::CopyAction, &textData,
			Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(area, &textEvent);
		QVERIFY(!textEvent.isAccepted());

		QMimeData directoryData;
		directoryData.setUrls({ QUrl::fromLocalFile(temporary.path()) });
		QDragEnterEvent directoryEvent(QPoint(10, 10), Qt::CopyAction, &directoryData,
			Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(area, &directoryEvent);
		QVERIFY(!directoryEvent.isAccepted());
	}

	// Брошенный файл открывает диалог нового документа с поиском переменной
	// `path` и заполненным в неё путём — как при открытии файла из проводника.
	QMimeData data;
	data.setUrls({ QUrl::fromLocalFile(path) });
	QDragEnterEvent enterEvent(QPoint(10, 10), Qt::CopyAction, &data,
		Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(area, &enterEvent);
	QVERIFY(enterEvent.isAccepted());

	bool dialogSeen = false;
	bool filterApplied = false;
	bool pathPrefilled = false;
	QTimer::singleShot(0, [&] {
		auto* dialog = qobject_cast<NewDocumentDialog*>(
			QApplication::activeModalWidget());
		if (!dialog) {
			return;
		}

		dialogSeen = true;
		auto* list = dialog->findChild<QListWidget*>(
			QStringLiteral("NewDocumentDialogTypes"));
		if (list) {
			int visible = 0;
			for (int row = 0; row < list->count(); row++) {
				if (!list->item(row)->isHidden()) {
					visible++;
				}
			}
			filterApplied = visible == 1;
		}
		pathPrefilled = dialog->variables().value(QStringLiteral("path")).toString()
			== droppedPath;
		dialog->accept();
	});

	QDropEvent dropEvent(QPointF(10, 10), Qt::CopyAction, &data,
		Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(area, &dropEvent);
	QVERIFY(dropEvent.isAccepted());
	QVERIFY(dialogSeen);
	QVERIFY(filterApplied);
	QVERIFY(pathPrefilled);
	QCOMPARE(window.documentArea()->documents().size(), 1);

	auto* document = window.documentArea()->currentDocument();
	QVERIFY(document);
	auto createdContext = document->context();
	QVERIFY(createdContext);
	QCOMPARE(createdContext->variable(QStringLiteral("path")).toString(), droppedPath);

	// Повторный сброс того же файла активирует уже открытый документ.
	// Как и в настоящем перетаскивании, сбросу предшествует вход курсора
	// в область (иначе Qt событие сброса не доставляет).
	QDragEnterEvent repeatedEnter(QPoint(10, 10), Qt::CopyAction, &data,
		Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(area, &repeatedEnter);
	QVERIFY(repeatedEnter.isAccepted());
	QDropEvent repeatedDrop(QPointF(10, 10), Qt::CopyAction, &data,
		Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(area, &repeatedDrop);
	QVERIFY(repeatedDrop.isAccepted());
	QCOMPARE(window.documentArea()->documents().size(), 1);
	QCOMPARE(window.documentArea()->currentDocument(), document);
}

void TestUiZones::newDocumentDialogSortsByClass() {
	TestCommandController controller;
	controller.widgets()->registerFactory({ "Bbb.Class", "zzz-xtype", false,
		QStringLiteral("Bbb") },
		[](const QString&, const WidgetBuildHandler&) -> QWidget* {
			return new QLabel(QStringLiteral("b"));
		});
	controller.widgets()->registerFactory({ "Aaa.Class", "yyy-xtype", false,
		QStringLiteral("Aaa") },
		[](const QString&, const WidgetBuildHandler&) -> QWidget* {
			return new QLabel(QStringLiteral("a"));
		});

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("NewDocumentDialogTypes"));
	QVERIFY(list);
	QVERIFY(list->count() >= 2);

	QStringList classes;
	for (int i = 0; i < list->count(); i++) {
		const auto text = list->item(i)->text();
		const int close = text.indexOf(QStringLiteral(") "));
		QVERIFY(close >= 0);
		classes << text.mid(close + 2);
	}

	QStringList sorted = classes;
	std::sort(sorted.begin(), sorted.end(),
		[](const QString& left, const QString& right) {
			return QString::localeAwareCompare(left, right) < 0;
		});
	QCOMPARE(classes, sorted);
}

void TestUiZones::newDocumentDialogShowsTypeGlyph() {
	Resources resources;
	resources.Directories.set(QStringLiteral("path.theme"),
		QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
			+ QStringLiteral("/assets/themes/dark")));
	TestCommandController controller(&resources);
	controller.widgets()->registerFactory({ "Content.DirectoryExplorer.DualExplorer",
		"dual-explorer", false, QStringLiteral("Проводник") },
		[](const QString&, const WidgetBuildHandler&) -> QWidget* {
			return new QLabel();
		});

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());
	auto* list = dialog.findChild<QListWidget*>(
		QStringLiteral("NewDocumentDialogTypes"));
	QVERIFY(list);

	QString text;
	for (int i = 0; i < list->count(); i++) {
		if (list->item(i)->text().contains(QStringLiteral("dual-explorer"))) {
			text = list->item(i)->text();
			break;
		}
	}
	QVERIFY(!text.isEmpty());
	QVERIFY2(text.startsWith(QStringLiteral("🗂")), qPrintable(text));
}

void TestUiZones::newDocumentDialogFiltersByMetadataVariable() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerDocumentMetadata(QStringLiteral("Test.Widget"),
		std::make_unique<TestDocumentMetadata>());
	controller.widgets()->registerFactory({ "No.Metadata", "no-metadata", false,
		QStringLiteral("Без метаданных") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new QLabel(handler.title, handler.parent);
		});

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("NewDocumentDialogTypes"));
	auto* filter = dialog.findChild<QToolButton*>(
		QStringLiteral("NewDocumentDialogFilterButton"));
	QVERIFY(list);
	QVERIFY(filter);
	QVERIFY(filter->menu());

	const auto visibleCount = [list] {
		int visible = 0;
		for (int row = 0; row < list->count(); row++) {
			if (!list->item(row)->isHidden()) {
				visible++;
			}
		}
		return visible;
	};

	// По умолчанию — поиск по классу/xtype и по вхождению.
	QCOMPARE(dialog.searchField(), NewDocumentDialog::SearchField::ClassOrXtype);
	QCOMPARE(dialog.searchMatch(), NewDocumentDialog::SearchMatch::Contains);
	QCOMPARE(visibleCount(), 2);

	// Поиск по имени переменной метаданных: только типы, объявившие `path`.
	dialog.setSearchFilter(NewDocumentDialog::SearchField::DocumentVariable,
		NewDocumentDialog::SearchMatch::Exact, QStringLiteral("path"));
	QCOMPARE(visibleCount(), 1);
	QCOMPARE(list->currentItem()->text(), QStringLiteral("(test-widget) Test.Widget"));
	QCOMPARE(dialog.searchText(), QStringLiteral("path"));

	auto* classAction = dialog.findChild<QAction*>(
		QStringLiteral("NewDocumentDialogFilterClass"));
	auto* variableAction = dialog.findChild<QAction*>(
		QStringLiteral("NewDocumentDialogFilterVariable"));
	auto* exactAction = dialog.findChild<QAction*>(
		QStringLiteral("NewDocumentDialogMatchExact"));
	QVERIFY(classAction);
	QVERIFY(variableAction);
	QVERIFY(exactAction);
	QVERIFY(!classAction->isChecked());
	QVERIFY(variableAction->isChecked());
	QVERIFY(exactAction->isChecked());

	// По вхождению `pat` тоже находит переменную `path`, а точное — нет.
	dialog.setSearchFilter(NewDocumentDialog::SearchField::DocumentVariable,
		NewDocumentDialog::SearchMatch::Contains, QStringLiteral("pat"));
	QCOMPARE(visibleCount(), 1);
	dialog.setSearchFilter(NewDocumentDialog::SearchField::DocumentVariable,
		NewDocumentDialog::SearchMatch::Exact, QStringLiteral("pat"));
	QCOMPARE(visibleCount(), 0);
	QVERIFY(!list->currentItem());

	// Поиск по классу остаётся доступным и понимает точное совпадение.
	dialog.setSearchFilter(NewDocumentDialog::SearchField::ClassOrXtype,
		NewDocumentDialog::SearchMatch::Exact, QStringLiteral("Test.Widget"));
	QCOMPARE(visibleCount(), 1);
	QCOMPARE(list->currentItem()->text(), QStringLiteral("(test-widget) Test.Widget"));
}

void TestUiZones::newDocumentDialogUsesDocumentMetadata() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerDocumentMetadata(QStringLiteral("Test.Widget"),
		std::make_unique<TestDocumentMetadata>());
	// Начальное значение обязательной переменной берётся из контекста.
	controller.globalContext()->setVariable(QStringLiteral("path"), QStringLiteral("from-context.txt"));

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());

	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("NewDocumentDialogTypes"));
	auto* properties = dialog.findChild<PropertiesListWidget*>(
		QStringLiteral("NewDocumentDialogVariables"));
	QVERIFY(list);
	QVERIFY(properties);
	QCOMPARE(list->count(), 1);
	list->setCurrentRow(0);

	// Список заполнен обязательными переменными из метаданных типа.
	auto variables = dialog.variables();
	QCOMPARE(variables.size(), 4);
	QCOMPARE(variables.value(QStringLiteral("path")).toString(),
		QStringLiteral("from-context.txt"));
	QCOMPARE(variables.value(QStringLiteral("count")).toInt(), 0);
	QCOMPARE(variables.value(QStringLiteral("enabled")).toBool(), false);
	QCOMPARE(variables.value(QStringLiteral("note")).toString(), QString());

	// Значения, изменённые в редакторах PropertiesListWidget, попадают в результат.
	auto* noteEdit = findPropertyEditor<QLineEdit>(properties, QStringLiteral("note"));
	auto* countEdit = findPropertyEditor<QSpinBox>(properties, QStringLiteral("count"));
	auto* enabledEdit = findPropertyEditor<QCheckBox>(properties, QStringLiteral("enabled"));
	QVERIFY(noteEdit);
	QVERIFY(countEdit);
	QVERIFY(enabledEdit);

	QTest::keyClicks(noteEdit, QStringLiteral("hello"));
	countEdit->setValue(7);
	enabledEdit->setChecked(true);

	variables = dialog.variables();
	QCOMPARE(variables.value(QStringLiteral("note")).toString(), QStringLiteral("hello"));
	QCOMPARE(variables.value(QStringLiteral("count")).toInt(), 7);
	QCOMPARE(variables.value(QStringLiteral("enabled")).toBool(), true);
	QCOMPARE(variables.value(QStringLiteral("path")).toString(),
		QStringLiteral("from-context.txt"));

	auto* addButton = dialog.findChild<QToolButton*>(QStringLiteral("NewDocumentDialogAddVariable"));
	auto* removeButton = dialog.findChild<QToolButton*>(
		QStringLiteral("NewDocumentDialogRemoveVariable"));
	auto* mimeButton = dialog.findChild<QToolButton*>(
		QStringLiteral("NewDocumentDialogEditVariableMime"));
	auto* selector = dialog.findChild<QComboBox*>(
		QStringLiteral("NewDocumentDialogVariableSelector"));
	QVERIFY(addButton);
	QVERIFY(removeButton);
	QVERIFY(mimeButton);
	QVERIFY(selector);
	QCOMPARE(selector->count(), 4);

	// Обязательную переменную типа удалить нельзя.
	selector->setCurrentIndex(selector->findData(QStringLiteral("path")));
	QVERIFY(!removeButton->isEnabled());

	// Добавление параметра через общий диалог: имя и набор mime-типов.
	const auto addVariable = [&](const QString& name, const QStringList& mimeTypes) {
		QTimer::singleShot(0, [name, mimeTypes] {
			auto* addDialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
			if (!addDialog) {
				return;
			}
			if (auto* nameEdit = addDialog->findChild<QLineEdit*>(
				QStringLiteral("PropertyDescriptorName"))) {
				nameEdit->setText(name);
			}
			if (auto* mimeList = addDialog->findChild<QListWidget*>(
				QStringLiteral("PropertyDescriptorMimeList"))) {
				for (int row = 0; row < mimeList->count(); row++) {
					auto* item = mimeList->item(row);
					const bool checked = mimeTypes.contains(item->text(), Qt::CaseInsensitive);
					item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
				}
			}
			addDialog->accept();
		});
		addButton->click();
	};

	addVariable(QStringLiteral("extra"),
		{ QString::fromLatin1(DocumentVariableMime::kInteger) });
	QVERIFY(dialog.variables().contains(QStringLiteral("extra")));
	QCOMPARE(dialog.variables().value(QStringLiteral("extra")).toInt(), 0);
	QCOMPARE(dialog.variableMimeTypes().value(QStringLiteral("extra")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kInteger) }));
	QVERIFY(selector->findData(QStringLiteral("extra")) >= 0);

	auto* extraSpin = findPropertyEditor<QSpinBox>(properties, QStringLiteral("extra"));
	QVERIFY(extraSpin);
	extraSpin->setValue(5);
	QCOMPARE(dialog.variables().value(QStringLiteral("extra")).toInt(), 5);

	// У параметра может быть несколько mime-типов: служебная пометка shared
	// сохраняется в наборе, но редактор выбирается по типу значения.
	addVariable(QStringLiteral("shared-count"),
		{ QString::fromLatin1(DocumentVariableMime::kShared),
			QString::fromLatin1(DocumentVariableMime::kInteger) });
	QCOMPARE(dialog.variableMimeTypes().value(QStringLiteral("shared-count")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kShared),
			QString::fromLatin1(DocumentVariableMime::kInteger) }));
	auto* sharedCountSpin = findPropertyEditor<QSpinBox>(properties,
		QStringLiteral("shared-count"));
	QVERIFY(sharedCountSpin);
	sharedCountSpin->setValue(3);
	QCOMPARE(dialog.variables().value(QStringLiteral("shared-count")).toInt(), 3);

	// Без выбора mime-типа параметр считается обычным текстом.
	addVariable(QStringLiteral("plain"), QStringList());
	auto* plainEdit = findPropertyEditor<QLineEdit>(properties, QStringLiteral("plain"));
	QVERIFY(plainEdit);
	QTest::keyClicks(plainEdit, QStringLiteral("text"));
	QCOMPARE(dialog.variables().value(QStringLiteral("plain")).toString(),
		QStringLiteral("text"));
	QCOMPARE(dialog.variableMimeTypes().value(QStringLiteral("plain")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kText) }));

	// Произвольный mime-тип добавляется в диалоге вручную.
	QTimer::singleShot(0, [] {
		auto* addDialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
		if (!addDialog) {
			return;
		}
		if (auto* nameEdit = addDialog->findChild<QLineEdit*>(
			QStringLiteral("PropertyDescriptorName"))) {
			nameEdit->setText(QStringLiteral("custom"));
		}
		if (auto* customEdit = addDialog->findChild<QLineEdit*>(
			QStringLiteral("PropertyDescriptorCustomMime"))) {
			customEdit->setText(QStringLiteral("application/x-custom"));
		}
		if (auto* addMime = addDialog->findChild<QToolButton*>(
			QStringLiteral("PropertyDescriptorAddMime"))) {
			addMime->click();
		}
		addDialog->accept();
	});
	addButton->click();
	QCOMPARE(dialog.variableMimeTypes().value(QStringLiteral("custom")),
		QStringList({ QStringLiteral("application/x-custom") }));

	// Набор mime-типов существующего параметра правится тем же диалогом.
	selector->setCurrentIndex(selector->findData(QStringLiteral("plain")));
	QVERIFY(mimeButton->isEnabled());
	QTimer::singleShot(0, [] {
		auto* mimeDialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
		if (!mimeDialog) {
			return;
		}
		if (auto* mimeList = mimeDialog->findChild<QListWidget*>(
			QStringLiteral("PropertyDescriptorMimeList"))) {
			const QStringList checked = {
				QString::fromLatin1(DocumentVariableMime::kText),
				QString::fromLatin1(DocumentVariableMime::kShared)
			};
			for (int row = 0; row < mimeList->count(); row++) {
				auto* item = mimeList->item(row);
				item->setCheckState(checked.contains(item->text(), Qt::CaseInsensitive)
					? Qt::Checked : Qt::Unchecked);
			}
		}
		mimeDialog->accept();
	});
	mimeButton->click();
	// Перестройка списка откладывает удаление старых редакторов:
	// обрабатываем отложенные удаления до дальнейших проверок.
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QCOMPARE(dialog.variableMimeTypes().value(QStringLiteral("plain")),
		QStringList({ QString::fromLatin1(DocumentVariableMime::kText),
			QString::fromLatin1(DocumentVariableMime::kShared) }));

	// Удаление добавленного параметра.
	selector->setCurrentIndex(selector->findData(QStringLiteral("extra")));
	QVERIFY(removeButton->isEnabled());
	removeButton->click();
	QVERIFY(!dialog.variables().contains(QStringLiteral("extra")));
	QVERIFY(selector->findData(QStringLiteral("extra")) < 0);
	QVERIFY(!findPropertyEditor<QSpinBox>(properties, QStringLiteral("extra")));
}

void TestUiZones::newDocumentDialogAcceptsOnDoubleClick() {
	TestCommandController controller;
	controller.widgets()->registerFactory({ "Aaa.Class", "aaa-xtype", false,
		QStringLiteral("Aaa") },
		[](const QString&, const WidgetBuildHandler&) -> QWidget* {
			return new QLabel(QStringLiteral("a"));
		});
	controller.widgets()->registerFactory({ "Bbb.Class", "bbb-xtype", false,
		QStringLiteral("Bbb") },
		[](const QString&, const WidgetBuildHandler&) -> QWidget* {
			return new QLabel(QStringLiteral("b"));
		});

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("NewDocumentDialogTypes"));
	QVERIFY(list);
	QVERIFY(list->count() >= 2);

	// Первый по классу — "Aaa.Class"; двойной щелчок по второй строке должен
	// и выбрать тип, и подтвердить диалог.
	auto* target = list->item(1);
	QVERIFY(target->text().contains(QStringLiteral("bbb-xtype")));

	dialog.resize(900, 600);
	dialog.show();
	QVERIFY(QTest::qWaitForWindowExposed(&dialog));
	QVERIFY(dialog.result() != QDialog::Accepted);

	const QPoint center = list->visualItemRect(target).center();
	// Настоящий двойной щелчок приходит как отдельное событие MouseButtonDblClick
	// в ту же точку; QTest::mouseDClick в этом окружении его не порождает
	// (нажатия расходятся по времени), поэтому отправляем событие явно.
	QTest::mousePress(list->viewport(), Qt::LeftButton, Qt::NoModifier, center);
	QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(center),
		QPointF(list->viewport()->mapToGlobal(center)), Qt::LeftButton,
		Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(list->viewport(), &doubleClick);
	QTest::mouseRelease(list->viewport(), Qt::LeftButton, Qt::NoModifier, center);

	QCOMPARE(dialog.result(), int(QDialog::Accepted));
	QCOMPARE(dialog.documentType(), QStringLiteral("bbb-xtype"));
	QVERIFY(!dialog.documentName().isEmpty());
}

void TestUiZones::propertiesListWidgetAddsAndRemoves() {
	PropertiesListWidget widget;

	PropertyData first;
	first.id = QStringLiteral("first");
	first.label = QStringLiteral("Первый");
	first.type = PropertyType::Text;
	first.value = QStringLiteral("one");
	widget.setProperties({ first });

	auto* firstEdit = findPropertyEditor<QLineEdit>(&widget, QStringLiteral("first"));
	QVERIFY(firstEdit);
	QCOMPARE(firstEdit->text(), QStringLiteral("one"));

	PropertyData second;
	second.id = QStringLiteral("second");
	second.label = QStringLiteral("Второй");
	second.type = PropertyType::Boolean;
	second.value = false;
	widget.addProperty(second);

	auto* secondEdit = findPropertyEditor<QCheckBox>(&widget, QStringLiteral("second"));
	QVERIFY(secondEdit);
	QVERIFY(!secondEdit->isChecked());
	secondEdit->setChecked(true);
	QVERIFY(secondEdit->isChecked());

	QVERIFY(widget.removeProperty(QStringLiteral("first")));
	QVERIFY(!findPropertyEditor<QLineEdit>(&widget, QStringLiteral("first")));
	QVERIFY(findPropertyEditor<QCheckBox>(&widget, QStringLiteral("second")));
	QVERIFY(!widget.removeProperty(QStringLiteral("missing")));

	widget.clearProperties();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QVERIFY(!findPropertyEditor<QCheckBox>(&widget, QStringLiteral("second")));
}

void TestUiZones::documentContentDoesNotStretchWindow() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	MainWindow window(controller.globalContext(), nullptr, false);
	window.resize(1000, 700);
	window.show();
	QApplication::processEvents();

	const int minimumBefore = window.minimumSizeHint().width();

	// Контент с огромной минимальной шириной: длинная строка без пробелов
	// (адрес, путь, JSON в одну строку). Правило системы: контент документа
	// не растягивает и не двигает главное окно.
	const auto wideContent = []() -> QWidget* {
		auto* label = new QLabel(QString(5000, QLatin1Char('x')));
		label->setWordWrap(false);
		return label;
	};

	window.createWidget(QStringLiteral("wide-document"),
		MainWindow::WidgetKind::Document, QStringLiteral("Широкий документ"),
		QStringLiteral("#"), wideContent, QString(), QStringLiteral("test-widget"));
	window.createWidget(QStringLiteral("wide-side"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Широкая панель"),
		QStringLiteral("*"), wideContent, QString(), QStringLiteral("test-widget"));
	QApplication::processEvents();

	QVERIFY2(window.minimumSizeHint().width() <= minimumBefore + 1,
		qPrintable(QStringLiteral("минимальная ширина окна выросла: %1 → %2")
			.arg(minimumBefore).arg(window.minimumSizeHint().width())));
	// Область документов тоже не перенимает минимум контента.
	QVERIFY(window.documentArea()->minimumSizeHint().width() < 100);
	QCOMPARE(window.size(), QSize(1000, 700));
}

void TestUiZones::statusBarKeepsHeightWithMultilineTaskLabel() {
	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);
	window.resize(1000, 700);
	window.show();
	QApplication::processEvents();

	QStatusBar* bar = window.statusBar();
	QVERIFY(bar);
	const int heightBefore = bar->height();

	// Вставка многострочного текста в поле поиска редактора делает таким же
	// запрос, а он попадает в подпись фоновой задачи. Подпись живёт в
	// статус-баре, и его высота не должна от этого меняться.
	auto* tasks = controller.backgroundTasks();
	QVERIFY(tasks);
	tasks->beginTask(QStringLiteral("editor.search"),
		QStringLiteral("Поиск: %1\n%2\n%3")
			.arg(QString(400, QLatin1Char('a')))
			.arg(QString(400, QLatin1Char('b')))
			.arg(QString(400, QLatin1Char('c'))));
	QApplication::processEvents();

	QCOMPARE(bar->height(), heightBefore);

	auto* indicator = bar->findChild<QWidget*>(QStringLiteral("BackgroundTasksIndicator"));
	QVERIFY(indicator);
	auto* label = indicator->findChild<QLabel*>(QStringLiteral("BackgroundTasksIndicatorLabel"));
	QVERIFY(label);
	// Подпись сокращена и не содержит переводов строк.
	QVERIFY(!label->text().contains(QLatin1Char('\n')));
	QVERIFY(label->text().endsWith(QChar(0x2026)));
	QVERIFY(label->height() <= label->fontMetrics().height() * 2);
	// Статус-бар не перестраивается и после обновления подписи.
	QCOMPARE(bar->height(), heightBefore);

	tasks->endTask(QStringLiteral("editor.search"));
	QApplication::processEvents();
	QCOMPARE(bar->height(), heightBefore);
}

void TestUiZones::registryBuildWrapsWidgetIntoDocument() {
	TestCommandController controller;
	WidgetFixture fixture(controller);

	WidgetBuildHandler handler;
	auto* document = controller.widgets()->build(QStringLiteral("test-widget"), handler);
	QVERIFY(document);
	QCOMPARE(fixture.built, 1);
	// Фабрика вернула QLabel — build обернул его в документ.
	QVERIFY(qobject_cast<DocumentWidgetStub*>(document));

	// buildWidget возвращает содержимое без обёртки (для вьюпорта).
	auto* raw = controller.widgets()->buildWidget(QStringLiteral("test-widget"), handler);
	QVERIFY(raw);
	QCOMPARE(fixture.built, 2);
	QVERIFY(!qobject_cast<DocumentWidget*>(raw));
	QVERIFY(!qobject_cast<DocumentWidgetStub*>(raw));

	delete raw;
	delete document;
}

void TestUiZones::newDocumentDialogFiltersTypes() {
	TestCommandController controller;
	WidgetFixture fixture(controller);
	controller.widgets()->registerFactory({ "Test.Singleton", "test-singleton", /*singletone*/ true,
		QStringLiteral("Одиночный") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new QLabel(handler.title, handler.parent);
		});

	NewDocumentDialog dialog(controller.widgets(), controller.globalContext());

	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("NewDocumentDialogTypes"));
	auto* search = dialog.findChild<QLineEdit*>(QStringLiteral("NewDocumentDialogSearch"));
	auto* name = dialog.findChild<QLineEdit*>(QStringLiteral("NewDocumentDialogName"));
	auto* glyph = dialog.findChild<QLineEdit*>(QStringLiteral("NewDocumentDialogGlyph"));
	auto* title = dialog.findChild<QLineEdit*>(QStringLiteral("NewDocumentDialogTitle"));
	auto* random = dialog.findChild<QToolButton*>(QStringLiteral("NewDocumentDialogRandomName"));
	auto* properties = dialog.findChild<PropertiesListWidget*>(
		QStringLiteral("NewDocumentDialogVariables"));
	auto* color = dialog.findChild<TabColorEditor*>(QStringLiteral("NewDocumentDialogColor"));
	QVERIFY(list);
	QVERIFY(search);
	QVERIFY(name);
	QVERIFY(glyph);
	QVERIFY(title);
	QVERIFY(random);
	QVERIFY(properties);
	QVERIFY(color);

	QCOMPARE(list->count(), 2);
	QCOMPARE(list->item(0)->text(), QStringLiteral("(test-singleton) Test.Singleton"));
	QCOMPARE(list->item(1)->text(), QStringLiteral("(test-widget) Test.Widget"));

	// Тип-синглтон: имя совпадает с xtype и не редактируется.
	list->setCurrentRow(0);
	QVERIFY(dialog.isSingletone());
	QCOMPARE(dialog.documentType(), QStringLiteral("test-singleton"));
	QCOMPARE(dialog.documentName(), QStringLiteral("test-singleton"));
	QVERIFY(!name->isEnabled());
	QCOMPARE(name->text(), QStringLiteral("test-singleton"));
	// Стандартный глиф типа задаёт тема, а не регистрация; в тесте темы нет.
	QCOMPARE(glyph->text(), QString());
	QCOMPARE(title->text(), QStringLiteral("Одиночный"));
	QVERIFY(color->isEnabled());
	QVERIFY(!dialog.documentColor().isValid());

	// Обычный документ: имя можно изменить и сгенерировать заново.
	list->setCurrentRow(1);
	QVERIFY(!dialog.isSingletone());
	QVERIFY(name->isEnabled());
	QVERIFY(!name->text().isEmpty());
	const auto generated = name->text();
	random->click();
	QVERIFY(name->text() != generated);
	QCOMPARE(glyph->text(), QString());
	QCOMPARE(title->text(), QStringLiteral("Тестовый виджет"));

	// Выбранный цвет вкладки попадает в переменные нового документа.
	QVERIFY(dialog.variables().isEmpty());
	color->setColor(QColor("#ff8800"));
	QCOMPARE(dialog.documentColor(), QColor("#ff8800"));
	QCOMPARE(dialog.variables().value(QStringLiteral("color")).value<QColor>(),
		QColor("#ff8800"));

	// Сброс цвета убирает переменную: документ вернётся к цвету темы.
	color->setColor(QColor());
	QVERIFY(!dialog.documentColor().isValid());
	QVERIFY(dialog.variables().isEmpty());

	// Поиск по вхождению в xtype/класс: остаётся только совпавший тип.
	search->setText(QStringLiteral("singleton"));
	QVERIFY(!list->item(0)->isHidden());
	QVERIFY(list->item(1)->isHidden());
	QCOMPARE(dialog.documentType(), QStringLiteral("test-singleton"));

	search->clear();
	QVERIFY(!list->item(0)->isHidden());
	QVERIFY(!list->item(1)->isHidden());
}

QTEST_MAIN(TestUiZones)
#include "test_ui_zones.moc"
