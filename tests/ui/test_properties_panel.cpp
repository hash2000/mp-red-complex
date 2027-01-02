#include "Libs/BaseWidgets/properties/elided_path_field.h"
#include "Libs/BaseWidgets/properties/properties_group_widget.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/tab_color_editor.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/documents/document_state_commands.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_state_clipboard.h"
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include "Libs/EngineAbstractions/scripting/documents_active_context.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/properties_panel.h"

#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QToolButton>
#include <QtTest/QtTest>

namespace {

class TestCommandController : public DocumentsUiController {
public:
	TestCommandController() : DocumentsUiController(nullptr, nullptr) {}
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

/// Реестр сервисов, в который тест кладёт свою реализацию.
class TestServicesRegistry final : public ServicesRegistry {
public:
	template<typename T>
	void add(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

/// Подмена модуля маршрутизатора: считает запросы команды восстановления
/// и отдаёт заранее заданный текст скрипта.
class RecordingStateClipboard final : public IDocumentStateClipboard {
public:
	int calls = 0;
	QString script = QStringLiteral("variable action=set-many, context={{destination-context-name}}");

	QString createRestoreCommand(QString* error) override {
		calls++;
		if (error) {
			error->clear();
		}
		return script;
	}
};

/// Команда-шпион сохранения узла: запоминает параметр `context`.
class RecordingSaveNodeCommand final : public ICommand {
public:
	RecordingSaveNodeCommand()
		: ICommand(nullptr) {
	}

	QString name() const override {
		return QStringLiteral("system-router-save-node");
	}

	QString description() const override {
		return QStringLiteral("Записывает контекст сохранения узла");
	}

	bool execute(std::shared_ptr<CommandContext> context) override {
		executed = true;
		nameSpace = context ? context->variable(QStringLiteral("context")).toString()
			: QString();
		return true;
	}

	bool executed = false;
	QString nameSpace;
};

/// Метаданные тестового документа: в узел попадают только объявленные
/// переменные.
class TestDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override {
		return { { QStringLiteral("path"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } } };
	}
};

/// Контроллер с реестром сервисов и процессором команд (для кнопок
/// состояния документа).
class ServicesCommandController final : public DocumentsUiController {
public:
	ServicesCommandController() : DocumentsUiController(nullptr, nullptr) {
		servicesRegistry = std::make_unique<TestServicesRegistry>();
		processor = std::make_unique<CommandProcessor>(nullptr);
	}
	~ServicesCommandController() override = default;

	CommandProcessor* commandProcessor() const override {
		return processor.get();
	}
	ServicesRegistry* services() const override {
		return servicesRegistry.get();
	}
	TestServicesRegistry* registry() const {
		return servicesRegistry.get();
	}

private:
	void initContext() override {
	}

	std::unique_ptr<TestServicesRegistry> servicesRegistry;
	std::unique_ptr<CommandProcessor> processor;
};

/// Свойство узла в JSON буфера обмена.
LazyTreeNodeClipboard::Property clipboardProperty(const QVariant& value,
	const QStringList& mimeTypes) {
	LazyTreeNodeClipboard::Property property;
	property.value = value;
	property.mimeTypes = mimeTypes;
	return property;
}

/// Документ с дополнительной группой свойств (как «Параметры поиска»
/// у редактора кода).
class GroupDocument : public DocumentWidget {
public:
	QWidget* createPropertiesEditor(QWidget* parent) override {
		auto* editor = DocumentWidget::createPropertiesEditor(parent);
		auto* form = qobject_cast<QFormLayout*>(editor->layout());
		if (form) {
			auto* label = new QLabel(QStringLiteral("doc-property"), editor);
			label->setObjectName(QStringLiteral("TestDocumentProperty"));
			form->addRow(QStringLiteral("Параметр:"), label);
		}
		return editor;
	}

	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override {
		DocumentPropertyGroup group;
		group.id = QStringLiteral("search");
		group.title = QStringLiteral("Параметры поиска");
		group.editor = new QLabel(QStringLiteral("search-property"), parent);
		group.editor->setObjectName(QStringLiteral("TestSearchProperty"));
		return { group };
	}
};

/// Редактор свойства по идентификатору переменной.
template<typename T>
T* findPropertyEditor(QWidget* root, const QString& id) {
	for (auto* child : root->findChildren<QWidget*>()) {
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

/// Удалённые через deleteLater редакторы не должны попадать в поиск.
void flushDeferredDeletes() {
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

} // namespace

class TestPropertiesPanel : public QObject {
	Q_OBJECT

private slots:
	void initTestCase();
	void cleanupTestCase();

	void emptyPanelShowsHint();
	void showsDocumentContextName();
	void copiesContextName();
	void createsTopLevelGroups();
	void groupHeaderTitleIsLeftAligned();
	void revealsDocumentPropertyGroup();
	void revealsTabPropertiesGroup();
	void contextVariablesAreLazy();
	void showsContextVariables();
	void updatesContextVariablesOnChange();
	void documentWithoutContextHasNoSection();
	void mainWindowShowsPropertiesGroup();
	void firstShowFillsGroups();
	void savingNodeRunsSystemRouterCommand();
	void copiesDocumentStateToClipboard();
	void pastesDocumentStateFromClipboard();

private:
	/// Невидимое окно-владелец: без видимого top-level окна OLE-буфер обмена
	/// Windows иногда отказывает в OpenClipboard, и тесты копирования падают
	/// в зависимости от того, запущено ли рядом приложение.
	QWidget* clipboardOwner = nullptr;
};

void TestPropertiesPanel::initTestCase() {
	clipboardOwner = new QWidget();
	clipboardOwner->setWindowTitle(QStringLiteral("TestPropertiesPanel"));
	clipboardOwner->resize(200, 100);
	clipboardOwner->show();
	QTest::qWait(50);
}

void TestPropertiesPanel::cleanupTestCase() {
	delete clipboardOwner;
	clipboardOwner = nullptr;
}

void TestPropertiesPanel::emptyPanelShowsHint() {
	PropertiesPanel panel;

	auto* hint = panel.findChild<QLabel*>(QStringLiteral("EmptyHint"));
	QVERIFY(hint);
	QCOMPARE(hint->text(), QStringLiteral("Нет выбранного документа"));
	QVERIFY(!panel.findChild<ElidedPathField*>(QStringLiteral("PropertiesContextName")));
	QVERIFY(panel.groupIds().isEmpty());
}

void TestPropertiesPanel::showsDocumentContextName() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	auto* name = panel.findChild<ElidedPathField*>(QStringLiteral("PropertiesContextName"));
	QVERIFY(name);
	QCOMPARE(name->text(), QStringLiteral(".documents.notes"));
	QVERIFY(name->label());

	auto* hint = panel.findChild<QLabel*>(QStringLiteral("EmptyHint"));
	QVERIFY(hint);
	QVERIFY(hint->isHidden());
}

void TestPropertiesPanel::copiesContextName() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("editor"));

	DocumentWidget document;
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	auto* copy = panel.findChild<QToolButton*>(QStringLiteral("PropertiesContextCopy"));
	QVERIFY(copy);

	copy->click();
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral(".documents.editor"));
}

void TestPropertiesPanel::createsTopLevelGroups() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	GroupDocument document;
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	const auto ids = panel.groupIds();
	QVERIFY(ids.contains(QStringLiteral("document")));
	QVERIFY(ids.contains(QStringLiteral("tab")));
	QVERIFY(ids.contains(QStringLiteral("context")));
	QVERIFY(ids.contains(QStringLiteral("context.variables")));
	QVERIFY(ids.contains(QStringLiteral("search")));

	// Все группы верхнего уровня открыты; список переменных — по раскрытию.
	QVERIFY(panel.isGroupExpanded(QStringLiteral("document")));
	QVERIFY(panel.isGroupExpanded(QStringLiteral("tab")));
	QVERIFY(panel.isGroupExpanded(QStringLiteral("context")));
	QVERIFY(!panel.isGroupExpanded(QStringLiteral("context.variables")));

	// Документ отдал свою группу в «Свойства документа».
	QVERIFY(panel.findChild<QLabel*>(QStringLiteral("TestDocumentProperty")));
	QVERIFY(panel.findChild<QLabel*>(QStringLiteral("TestSearchProperty")));
}

void TestPropertiesPanel::groupHeaderTitleIsLeftAligned() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	auto* title = panel.findChild<QLabel*>(QStringLiteral("PropertiesGroupTitle"));
	QVERIFY(title);
	QVERIFY(title->alignment() & Qt::AlignLeft);
	QVERIFY(!(title->alignment() & Qt::AlignHCenter));
}

void TestPropertiesPanel::revealsDocumentPropertyGroup() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	GroupDocument document;
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	QVERIFY(!panel.isGroupExpanded(QStringLiteral("search")));

	QSignalSpy spy(&panel, &PropertiesPanel::groupExpanded);
	panel.revealGroup(QStringLiteral("search"));

	QVERIFY(panel.isGroupExpanded(QStringLiteral("search")));
	QVERIFY(panel.isGroupExpanded(QStringLiteral("document")));
	QVERIFY(!spy.isEmpty());
	QCOMPARE(spy.last().at(0).toString(), QStringLiteral("search"));
}

void TestPropertiesPanel::revealsTabPropertiesGroup() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	panel.revealGroup(QStringLiteral("tab"));
	QVERIFY(panel.isGroupExpanded(QStringLiteral("tab")));

	// Редактор цвета вкладки живёт в группе «Свойства вкладки».
	QVERIFY(panel.findChild<TabColorEditor*>(QStringLiteral("DocumentColorEditor")));

	// Галочка «Изменён» отражает состояние документа в реальном времени.
	auto* modified = panel.findChild<QCheckBox*>();
	QVERIFY(modified);
	QVERIFY(!modified->isChecked());
	document.setModified(true);
	QVERIFY(modified->isChecked());
	document.setModified(false);
	QVERIFY(!modified->isChecked());
}

void TestPropertiesPanel::contextVariablesAreLazy() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setContext(context);
	QVERIFY(document.setVariable(QStringLiteral("path"), QStringLiteral("C:/tmp/notes.txt")));

	PropertiesPanel panel;
	panel.setDocument(&document);

	// Вложенная группа существует, но список не загружен до раскрытия.
	QVERIFY(panel.groupIds().contains(QStringLiteral("context.variables")));
	QVERIFY(!panel.isGroupExpanded(QStringLiteral("context.variables")));
	QVERIFY(!panel.findChild<PropertiesListWidget*>(
		QStringLiteral("PropertiesContextVariables")));

	panel.revealGroup(QStringLiteral("context.variables"));

	QVERIFY(panel.isGroupExpanded(QStringLiteral("context.variables")));
	auto* variables = panel.findChild<PropertiesListWidget*>(
		QStringLiteral("PropertiesContextVariables"));
	QVERIFY(variables);
	QVERIFY(!variables->isScrollable());
	QVERIFY(variables->propertyIds().contains(QStringLiteral("path")));
}

void TestPropertiesPanel::showsContextVariables() {
	TestCommandController controller;
	controller.initSystemContexts();
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setXtype(QStringLiteral("notes"));
	document.setContext(context);
	QVERIFY(document.setVariable(QStringLiteral("path"), QStringLiteral("C:/tmp/notes.txt")));
	QVERIFY(document.setVariable(QStringLiteral("zoom"), 3));

	PropertiesPanel panel;
	panel.setDocument(&document);
	panel.revealGroup(QStringLiteral("context.variables"));

	auto* variables = panel.findChild<PropertiesListWidget*>(
		QStringLiteral("PropertiesContextVariables"));
	QVERIFY(variables);
	// Внутри панели свойств список не создаёт второй вертикальный скролл:
	// прокручивается сама панель.
	QVERIFY(!variables->isScrollable());
	QVERIFY2(variables->findChildren<QScrollArea*>().isEmpty(),
		"у списка остался внутренний QScrollArea");

	const auto ids = variables->propertyIds();
	QVERIFY(ids.contains(QStringLiteral("title")));
	QVERIFY(ids.contains(QStringLiteral("xtype")));
	QVERIFY(ids.contains(QStringLiteral("path")));
	QVERIFY(ids.contains(QStringLiteral("zoom")));

	// Сначала переменные текущего контекста, затем унаследованные.
	const int inherited = ids.indexOf(QStringLiteral("documents.tabs.order"));
	QVERIFY(inherited >= 0);
	for (const auto& own : { QStringLiteral("title"), QStringLiteral("xtype"),
		QStringLiteral("path"), QStringLiteral("zoom") }) {
		const int index = ids.indexOf(own);
		QVERIFY(index >= 0);
		QVERIFY(index < inherited);
	}

	// Второе имя переменной (алиас) — отдельная строка списка: значение одно,
	// но в перечислении видны оба имени. Панель перестраивается по сигналу
	// об изменении переменной.
	QVERIFY(context->setVariableAlias(QStringLiteral("location"),
		QStringLiteral("path")));
	QVERIFY(document.setVariable(QStringLiteral("zoom"), 4));
	QVERIFY2(variables->propertyIds().contains(QStringLiteral("location")),
		"алиас не появился в списке переменных контекста");

	auto* pathEditor = findPropertyEditor<QLineEdit>(variables, QStringLiteral("path"));
	QVERIFY(pathEditor);
	QCOMPARE(pathEditor->text(), QStringLiteral("C:/tmp/notes.txt"));
	QVERIFY(pathEditor->isReadOnly());

	// Переменные документа помечены как собственные, их mime-тип — в подсказке.
	QLabel* pathLabel = nullptr;
	for (auto* label : variables->findChildren<QLabel*>()) {
		if (label->text() == QStringLiteral("path")) {
			pathLabel = label;
			break;
		}
	}
	QVERIFY(pathLabel);
	QVERIFY(pathLabel->toolTip().contains(QStringLiteral("собственная переменная")));
}

void TestPropertiesPanel::updatesContextVariablesOnChange() {
	TestCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));

	DocumentWidget document;
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);
	panel.revealGroup(QStringLiteral("context.variables"));

	auto* variables = panel.findChild<PropertiesListWidget*>(
		QStringLiteral("PropertiesContextVariables"));
	QVERIFY(variables);
	QVERIFY(!variables->propertyIds().contains(QStringLiteral("zoom")));

	// Переменная появилась в контексте извне — список свойств обновился.
	QVERIFY(context->setVariable(QStringLiteral("zoom"), 7));
	flushDeferredDeletes();

	QVERIFY(variables->propertyIds().contains(QStringLiteral("zoom")));
	auto* zoomEditor = findPropertyEditor<QLineEdit>(variables, QStringLiteral("zoom"));
	QVERIFY(zoomEditor);
	QCOMPARE(zoomEditor->text(), QStringLiteral("7"));
}

void TestPropertiesPanel::documentWithoutContextHasNoSection() {
	DocumentWidget document;
	document.setTitle(QStringLiteral("Без контекста"));

	PropertiesPanel panel;
	panel.setDocument(&document);

	QVERIFY(!panel.groupIds().contains(QStringLiteral("context")));
	QVERIFY(!panel.groupIds().contains(QStringLiteral("context.variables")));
	QVERIFY(!panel.findChild<QLineEdit*>(QStringLiteral("PropertiesContextName")));
	QVERIFY(!panel.findChild<PropertiesListWidget*>(QStringLiteral("PropertiesContextVariables")));

	// Своих параметров у документа нет: группа «Свойства документа» не нужна,
	// но группа «Свойства вкладки» есть у любого документа.
	QVERIFY(!panel.groupIds().contains(QStringLiteral("document")));
	QVERIFY(panel.groupIds().contains(QStringLiteral("tab")));
}

void TestPropertiesPanel::mainWindowShowsPropertiesGroup() {
	TestCommandController controller;
	auto* registry = controller.widgets();
	registry->registerFactory({ QStringLiteral("Test.Panels.Properties"),
		QStringLiteral("properties"), /*singletone*/ true, QStringLiteral("Свойства") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new PropertiesPanel(handler.parent);
		});

	MainWindow window(controller.globalContext(), nullptr, false);

	// Панель свойств регистрируется как боковая панель (как в описании
	// приложения) и оборачивается в документ.
	auto* panelWidget = window.createWidget(QStringLiteral("properties"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Свойства"), QStringLiteral("🛠"),
		[&registry] {
			return registry->build(QStringLiteral("properties"), WidgetBuildHandler());
		},
		QString(), QStringLiteral("properties"), controller.globalContext());
	QVERIFY(panelWidget);

	auto* panel = window.propertiesPanel();
	QVERIFY(panel);

	GroupDocument document;
	document.setContext(controller.globalContext()->createDocumentContext(QStringLiteral("notes")));

	// Так документ открывает свойства действия: панель показывает документ
	// и раскрывает указанную группу.
	QVERIFY(window.showDocumentProperties(&document, QStringLiteral("search")));
	QCOMPARE(panel->document(), &document);
	QVERIFY(panel->isGroupExpanded(QStringLiteral("search")));

	// Без панели свойств запрос отклоняется.
	MainWindow emptyWindow(controller.globalContext(), nullptr, false);
	QVERIFY(!emptyWindow.showDocumentProperties(&document, QStringLiteral("search")));
}

void TestPropertiesPanel::firstShowFillsGroups() {
	TestCommandController controller;
	auto* registry = controller.widgets();
	registry->registerFactory({ QStringLiteral("Test.Panels.Properties"),
		QStringLiteral("properties"), /*singletone*/ true, QStringLiteral("Свойства") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new PropertiesPanel(handler.parent);
		});

	MainWindow window(controller.globalContext(), nullptr, false);
	QVERIFY(window.createWidget(QStringLiteral("properties"),
		MainWindow::WidgetKind::SidePanel, QStringLiteral("Свойства"), QStringLiteral("🛠"),
		[&registry] {
			return registry->build(QStringLiteral("properties"), WidgetBuildHandler());
		},
		QString(), QStringLiteral("properties"), controller.globalContext()));

	auto* panel = window.propertiesPanel();
	QVERIFY(panel);

	GroupDocument document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setContext(controller.globalContext()->createDocumentContext(QStringLiteral("notes")));

	// Панель скрыта, как при первом открытии документа: свойства строятся
	// до того, как панель станет видимой.
	panel->setDocument(&document);
	QVERIFY(!panel->isVisible());

	// Документ может попросить перестроить свойства ещё до первого показа
	// панели (например, редактор кода открывает файл очередью событий).
	emit document.propertiesChanged();
	QCoreApplication::processEvents();

	QVERIFY(window.showDocumentProperties(&document));
	window.show();
	QCoreApplication::processEvents();

	QVERIFY(panel->isVisible());
	QVERIFY(panel->isGroupExpanded(QStringLiteral("document")));

	auto* label = panel->findChild<QLabel*>(QStringLiteral("TestDocumentProperty"));
	QVERIFY(label);
	QVERIFY2(label->isVisible(), "свойства документа не видны при первом показе");
	QVERIFY2(label->height() > 0, "у свойства нулевая высота при первом показе");

	panel->revealGroup(QStringLiteral("tab"));
	QCoreApplication::processEvents();
	auto* colorEditor = panel->findChild<TabColorEditor*>(QStringLiteral("DocumentColorEditor"));
	QVERIFY(colorEditor);
	QVERIFY2(colorEditor->isVisible(), "свойства вкладки не видны при первом показе");
	QVERIFY2(colorEditor->height() > 0, "у свойства вкладки нулевая высота");
}

void TestPropertiesPanel::savingNodeRunsSystemRouterCommand() {
	ServicesCommandController controller;
	auto recorder = std::make_unique<RecordingSaveNodeCommand>();
	auto* recorded = recorder.get();
	controller.commandProcessor()->registerCommand(std::move(recorder));

	auto context = controller.globalContext()->createDocumentContext(
		QStringLiteral("notes"));
	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setClassName(QStringLiteral("TestDocument"));
	document.setContext(context);

	PropertiesPanel panel;
	panel.setDocument(&document);

	auto* save = panel.findChild<QToolButton*>(
		QStringLiteral("PropertiesSaveNodeButton"));
	QVERIFY(save);
	QCOMPARE(save->toolTip(),
		QStringLiteral("Сохранить узел в системный маршрутизатор…"));
	QVERIFY(save->isEnabled());
	// Кнопки состояния документа компактные: не занимают ширину заголовка.
	QCOMPARE(save->minimumWidth(), 22);
	QCOMPARE(save->maximumWidth(), 22);
	QCOMPARE(save->minimumHeight(), 22);
	QCOMPARE(save->maximumHeight(), 22);

	// Кнопки восстановления узла в заголовке больше нет.
	QVERIFY(!panel.findChild<QToolButton*>(
		QStringLiteral("PropertiesPasteNodeButton")));

	save->click();

	// Команда получила контекст текущего документа.
	QVERIFY(recorded->executed);
	QCOMPARE(recorded->nameSpace, context->nameSpace());
}

void TestPropertiesPanel::copiesDocumentStateToClipboard() {
	ServicesCommandController controller;
	auto recorder = std::make_unique<RecordingStateClipboard>();
	auto* recorded = recorder.get();
	controller.registry()->add<IDocumentStateClipboard>(std::move(recorder));

	// Тип документа с метаданными: в узел попадают только объявленные
	// переменные, лишние собственные переменные контекста игнорируются.
	controller.widgets()->registerDocumentMetadata(QStringLiteral("TestDocument"),
		std::make_unique<TestDocumentMetadata>());

	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));
	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setClassName(QStringLiteral("TestDocument"));
	document.setContext(context);
	context->setVariable(QStringLiteral("path"), QStringLiteral("/tmp/a.txt"));
	context->setVariableMimeType(QStringLiteral("path"), QStringLiteral("text/x-file-path"));
	context->setVariable(QStringLiteral("internal"), QStringLiteral("не для узла"));
	document.setGlyph(QStringLiteral("⚙"));

	// Контекст активного документа берётся из глобальной переменной.
	DocumentsActiveContext::set(controller.globalContext(), context->nameSpace());

	PropertiesPanel panel;
	panel.setDocument(&document);

	// Копирование JSON осталось программным API панели: кнопка теперь
	// открывает диалог сохранения в узел (см. следующий тест).
	QVERIFY(panel.copyNodeToClipboard());

	QCOMPARE(recorded->calls, 1);

	const auto root = QJsonDocument::fromJson(
		QGuiApplication::clipboard()->text().toUtf8()).object();
	const auto item = root.value(QStringLiteral("item")).toObject();
	QCOMPARE(item.value(QStringLiteral("name")).toString(), QStringLiteral("Заметки"));
	// Узел создаётся по данным JSON, а не дублированием записи.
	QVERIFY(!item.contains(QStringLiteral("id")));

	const auto properties = item.value(QStringLiteral("properties")).toObject();
	QVERIFY(properties.contains(QStringLiteral("path")));
	// В узел попадают все собственные переменные, но маркер контекстной
	// переменной получают только параметры из метаданных и глиф.
	QVERIFY(properties.contains(QStringLiteral("internal")));
	const auto internalEntry = properties.value(QStringLiteral("internal")).toObject();
	QCOMPARE(internalEntry.value(QStringLiteral("value")).toString(),
		QStringLiteral("не для узла"));
	QVERIFY(!internalEntry.value(QStringLiteral("mime-types")).toVariant().toStringList()
		.contains(QStringLiteral("application/x-mp-context-variable")));

	// Глиф не объявлен в метаданных, но всегда сохраняется: без него узел
	// потеряет назначенный значок.
	QVERIFY(properties.contains(QStringLiteral("glyph")));
	const auto glyph = properties.value(QStringLiteral("glyph")).toObject();
	QCOMPARE(glyph.value(QStringLiteral("value")).toString(), QStringLiteral("⚙"));
	QVERIFY(glyph.value(QStringLiteral("mime-types")).toVariant().toStringList()
		.contains(QStringLiteral("application/x-mp-context-variable")));

	const auto pathEntry = properties.value(QStringLiteral("path")).toObject();
	QCOMPARE(pathEntry.value(QStringLiteral("value")).toString(), QStringLiteral("/tmp/a.txt"));

	const auto mimeTypes = pathEntry.value(QStringLiteral("mime-types"))
		.toVariant().toStringList();
	QVERIFY(mimeTypes.contains(QStringLiteral("text/x-file-path")));
	QVERIFY(mimeTypes.contains(QStringLiteral("application/x-mp-context-variable")));
	// Параметр команды подставляется по mime-типу source, а не как параметр.
	QVERIFY(!mimeTypes.contains(QStringLiteral("application/x-mp-command-parameter")));

	// Параметр-команда: скрипт, который перезапишет переменные контекста.
	QVERIFY(properties.contains(QStringLiteral("restore-context")));
	const auto command = properties.value(QStringLiteral("restore-context")).toObject();
	QCOMPARE(command.value(QStringLiteral("value")).toString(), recorded->script);
	QCOMPARE(command.value(QStringLiteral("mime-types")).toVariant().toStringList(),
		QStringList({ QStringLiteral("application/x-mp-command") }));

	// Имя контекста-получателя не зашито: значение — имя переменной.
	QVERIFY(properties.contains(QStringLiteral("destination-context-name")));
	const auto destination = properties.value(QStringLiteral("destination-context-name")).toObject();
	QCOMPARE(destination.value(QStringLiteral("value")).toString(),
		QStringLiteral("documents.active.context"));
	QCOMPARE(destination.value(QStringLiteral("mime-types")).toVariant().toStringList(),
		QStringList({ QStringLiteral("application/x-mp-context-variable-source") }));
}

void TestPropertiesPanel::pastesDocumentStateFromClipboard() {
	ServicesCommandController controller;
	auto context = controller.globalContext()->createDocumentContext(QStringLiteral("notes"));
	DocumentWidget document;
	document.setTitle(QStringLiteral("Заметки"));
	document.setContext(context);
	context->setVariable(QStringLiteral("path"), QStringLiteral("/old"));

	LazyTreeNodeClipboard::Item item;
	item.name = QStringLiteral("Из буфера");
	item.properties.insert(QStringLiteral("path"), clipboardProperty(QStringLiteral("/new"), {
		QStringLiteral("text/plain"),
		QStringLiteral("application/x-mp-context-variable"),
		QStringLiteral("application/x-mp-command-parameter")
	}));
	item.properties.insert(QStringLiteral("count"),
		clipboardProperty(5, { QStringLiteral("application/x-integer") }));
	item.properties.insert(QStringLiteral("glyph"),
		clipboardProperty(QStringLiteral("⚙"), { QStringLiteral("text/plain"),
			QStringLiteral("application/x-mp-context-variable") }));
	item.properties.insert(QStringLiteral("restore-context"),
		clipboardProperty(QStringLiteral("variable action=set-many"),
			{ QStringLiteral("application/x-mp-command") }));
	item.properties.insert(QStringLiteral("destination-context-name"),
		clipboardProperty(QStringLiteral("documents.active.context"),
			{ QStringLiteral("application/x-mp-context-variable-source") }));
	// Буфер обмена Windows иногда кратковременно занят другим процессом
	// (OleSetClipboard отказывает): повторяем установку, пока данные не
	// прочитаются обратно.
	bool copied = false;
	for (int attempt = 0; attempt < 20 && !copied; attempt++) {
		copied = LazyTreeNodeClipboard::copyToClipboard(item);
		if (copied) {
			LazyTreeNodeClipboard::Item probe;
			copied = LazyTreeNodeClipboard::pasteFromClipboard(&probe)
				&& probe.name == item.name;
		}
		if (!copied) {
			QTest::qWait(100);
		}
	}
	QVERIFY(copied);

	PropertiesPanel panel;
	panel.setDocument(&document);

	// В заголовке кнопки нет; программный API восстановления сохранён.
	QVERIFY(!panel.findChild<QToolButton*>(
		QStringLiteral("PropertiesPasteNodeButton")));
	QVERIFY(panel.pasteNodeFromClipboard());

	// Значения переменных контекста обновились из буфера обмена.
	QCOMPARE(context->variable(QStringLiteral("path")).toString(), QStringLiteral("/new"));
	QCOMPARE(context->variable(QStringLiteral("count")).toInt(), 5);
	QCOMPARE(context->variable(QStringLiteral("glyph")).toString(), QStringLiteral("⚙"));
	QCOMPARE(context->variableMimeTypes(QStringLiteral("count")),
		QStringList({ QStringLiteral("application/x-integer") }));
	// Служебные mime-типы узла в контекст документа не попадают.
	QCOMPARE(context->variableMimeTypes(QStringLiteral("path")),
		QStringList({ QStringLiteral("text/plain") }));
	// Параметры узла (команда и имя контекста-получателя) относятся к дереву
	// маршрутизатора, а не к контексту документа.
	QVERIFY(!context->hasVariable(QStringLiteral("restore-context")));
	QVERIFY(!context->hasVariable(QStringLiteral("destination-context-name")));
}

QTEST_MAIN(TestPropertiesPanel)
#include "test_properties_panel.moc"
