#include "Content/SystemRouter/documents/system_router_node_view_document.h"
#include "Content/SystemRouter/documents/system_router_tree_document.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/models/system_router_script.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_node_view_widget.h"
#include "Content/SystemRouter/widgets/system_router_parameter_dialog.h"
#include "Content/SystemRouter/widgets/system_router_save_node_dialog.h"
#include "Content/SystemRouter/widgets/system_router_script_dialog.h"
#include "Content/SystemRouter/widgets/system_router_tree_widget.h"
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/themes/reading_layout_theme.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/Resources/resources.h"
#include "basewidgets/test_language_database.h"
#include "basewidgets/mock_lazy_tree_provider.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFontMetricsF>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtTest/QtTest>

#include <algorithm>
#include <memory>

namespace {
/// Скрипт команды: значение свойства с mime-типом application/x-mp-command.
const QString kScript = QStringLiteral("authorize url={{url}}");

/// Контроллер команд без процессора и сервисов: нужен только для контекста
/// документов и оболочки MainWindow в тестах активации узла.
class TestCommandController : public DocumentsUiController {
public:
	explicit TestCommandController(Resources* resources = nullptr)
		: DocumentsUiController(resources, nullptr) {
	}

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

/// Реестр сервисов, в который тест кладёт язык подсветки.
class TestServicesRegistry final : public ServicesRegistry {
public:
	void setLanguageService(std::unique_ptr<LanguageService> service) {
		registerService<LanguageService>(std::move(service));
	}
};

/// Контроллер с реестром сервисов: диалог свойств узла берёт из него
/// mime-типы языков подсветки.
class LanguagesCommandController final : public CommandController {
public:
	LanguagesCommandController()
		: CommandController(nullptr, nullptr) {
	}

	~LanguagesCommandController() override = default;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return &_services;
	}

	void setLanguageService(std::unique_ptr<LanguageService> service) {
		_services.setLanguageService(std::move(service));
	}

private:
	void initContext() override {
	}

	mutable TestServicesRegistry _services;
};

/// Команда-шпион: запоминает контекст, с которым её вызвали.
class SpyCommand : public ICommand {
public:
	SpyCommand()
		: ICommand(nullptr) {
	}

	bool execute(std::shared_ptr<CommandContext> context) override {
		executed = true;
		received = std::move(context);
		return true;
	}

	QString name() const override {
		return QStringLiteral("probe");
	}

	QString description() const override {
		return QStringLiteral("Тестовая команда");
	}

	bool executed = false;
	std::shared_ptr<CommandContext> received;
};

/// Контроллер с настоящим процессором команд: скрипт узла выполняется так же,
/// как в приложении, включая подстановку параметров.
class ProbeCommandController : public CommandController {
public:
	ProbeCommandController()
		: CommandController(nullptr, nullptr) {
		_processor = std::make_unique<CommandProcessor>(nullptr);
		auto command = std::make_unique<SpyCommand>();
		_spy = command.get();
		_processor->registerCommand(std::move(command));
	}

	~ProbeCommandController() override = default;

	CommandProcessor* commandProcessor() const override {
		return _processor.get();
	}

	ServicesRegistry* services() const override {
		return nullptr;
	}

	SpyCommand* spy() const {
		return _spy;
	}

private:
	void initContext() override {
	}

	std::unique_ptr<CommandProcessor> _processor;
	SpyCommand* _spy = nullptr;
};

/// Метаданные тестового документа: для восстановления нужен только `path`,
/// хотя в контексте есть и другие собственные переменные.
class RestoreTestMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override {
		return { { QStringLiteral("path"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } } };
	}

	QStringList restoreVariables() const override {
		return { QStringLiteral("path") };
	}
};

/// Значение редактора PropertiesListWidget/просмотра по идентификатору
/// свойства.
template<typename T>
T* findEditorByProperty(QWidget* root, const QString& propertyId) {
	for (auto* child : root->findChildren<T*>()) {
		if (child->property("propertyId").toString() == propertyId) {
			return child;
		}
	}

	return nullptr;
}
} // namespace

class TestSystemRouter : public QObject {
	Q_OBJECT
private slots:
	void init();
	void cleanup();

	void createsItems();
	void renamesAndMovesItems();
	void rejectsEmptyNameAndProviderErrors();
	void documentHostsLazyTreeWidget();
	void nodeViewEditModeShowsEditControls();
	void nodeViewEditParameterDialog();
	void nodeViewAddParameterDialog();
	void nodeViewRemoveParameter();
	void nodeViewEditModeSettings();
	void doubleClickEmitsNodeActivated();
	void doubleClickWithoutParametersOpensView();
	void doubleClickWithParametersOpensView();
	void doubleClickWithCommandOpensView();
	void treeContextMenuOffersCommandRun();
	void treeOpensViewerInEditMode();
	void doubleClickWithHiddenParametersOpensView();
	void nodeViewDocumentShowsSortedParameters();
	void nodeViewHeaderShowsIdOnNameLine();
	void nodeViewCopyButtonsCopyNameAndValue();
	void nodeViewButtonsAlignRightAndCollapse();
	void nodeViewHonoursCollapsedAndExpanded();
	void nodeViewRunButtons();
	void nodeViewValueBlocksGrowAndUseHighlightedEditor();
	void nodeViewTextEditorsUseTabSpacesOption();
	void mimeTypesDialogFiltersAndSorts();
	void nodeViewKeepsRowsAtTopAndScrolls();
	void nodeViewReadingInsetsComeFromTheme();
	void nodeViewRefreshesOnNodeChange();
	void scriptDialogOffersView();
	void saveNodeDialogStoresVariablesAndCommand();
	void previewsKeepScriptText();
	void previewsForNodeUsesPropertyValues();
	void scriptExecuteSubstitutesNodeParameters();
	void scriptExecuteUsesGlobalContext();
	void scriptExecuteResolvesContextVariableSource();
	void scriptExecuteFailsWithoutContextVariable();
	void scriptDialogShowsPreview();

private:
	std::unique_ptr<MockLazyTreeProvider> _provider;
	std::unique_ptr<SystemRouterService> _service;
};

void TestSystemRouter::init() {
	_provider = std::make_unique<MockLazyTreeProvider>();
	_provider->setChildren(QVariant(), {});
	_service = std::make_unique<SystemRouterService>(_provider.get());
}

void TestSystemRouter::cleanup() {
	_service.reset();
	_provider.reset();
}

void TestSystemRouter::createsItems() {
	QVariantMap properties;
	properties.insert(QStringLiteral("icon"), QStringLiteral("⚙"));

	auto item = _service->createItem(QVariant(), QStringLiteral("  Настройки  "), properties);
	QVERIFY(item);
	QCOMPARE(item->name(), QStringLiteral("Настройки"));
	QCOMPARE(item->properties().value(QStringLiteral("icon")).toString(), QStringLiteral("⚙"));
	QVERIFY(item->id().isValid());
	QCOMPARE(_provider->addedNodes.size(), 1);

	auto child = _service->createItem(item->id(), QStringLiteral("Общие"));
	QVERIFY(child);
	QCOMPARE(child->parentId(), item->id());
}

void TestSystemRouter::renamesAndMovesItems() {
	auto first = _service->createItem(QVariant(), QStringLiteral("Первый"));
	auto second = _service->createItem(QVariant(), QStringLiteral("Второй"));
	QVERIFY(first);
	QVERIFY(second);

	QVERIFY(_service->renameItem(first->id(), QStringLiteral("  Переименован  ")));
	QCOMPARE(_service->item(first->id())->name(), QStringLiteral("Переименован"));

	auto child = _service->createItem(first->id(), QStringLiteral("Дочерний"));
	QVERIFY(child);
	QVERIFY(!_service->moveItem(first->id(), child->id()));

	QVERIFY(_service->moveItem(first->id(), second->id()));
	QCOMPARE(_service->item(first->id())->parentId(), second->id());

	QVERIFY(_service->removeItem(first->id()));
	QCOMPARE(_provider->removedIds.size(), 1);
}

void TestSystemRouter::rejectsEmptyNameAndProviderErrors() {
	QVERIFY(!_service->createItem(QVariant(), QStringLiteral("   ")));
	QVERIFY(!_service->lastError().isEmpty());

	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);

	QVERIFY(!_service->createItem(QVariant(), QStringLiteral("узел")));
	QVERIFY(!_service->lastError().isEmpty());

	_provider->updateResult = false;
	QVERIFY(!_service->renameItem(item->id(), QStringLiteral("Новое")));
	QVERIFY(!_service->lastError().isEmpty());

	QVERIFY(!_service->moveItem(item->id(), item->id()));
}

void TestSystemRouter::documentHostsLazyTreeWidget() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	_provider->setChildren(QVariant(), { item });

	SystemRouterTreeDocument document(_service.get());

	QCOMPARE(document.title(), QStringLiteral("Системный маршрутизатор"));
	QCOMPARE(document.glyph(), QStringLiteral("🧭"));
	QVERIFY(document.tree());

	const int callsBefore = _provider->getCalls.size();
	document.refresh();
	QCOMPARE(_provider->getCalls.size(), callsBefore + 1);

	auto* model = qobject_cast<QStandardItemModel*>(document.tree()->treeView()->model());
	QVERIFY(model);
	QCOMPARE(model->invisibleRootItem()->rowCount(), 1);
	QCOMPARE(model->invisibleRootItem()->child(0)->text(), QStringLiteral("Узел"));
}

void TestSystemRouter::nodeViewEditModeShowsEditControls() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	QVERIFY(!view->isEditMode());

	auto* editButton = view->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewEditMode"));
	QVERIFY(editButton);
	QVERIFY(editButton->isCheckable());
	QVERIFY(!editButton->isChecked());

	const auto findControl = [view](const QString& objectName,
		const QString& property) -> QToolButton* {
		for (auto* button : view->findChildren<QToolButton*>(objectName)) {
			if (button->property("propertyId").toString() == property) {
				return button;
			}
		}
		return nullptr;
	};

	auto* edit = findControl(QStringLiteral("SystemRouterNodeViewEditParameter"),
		QStringLiteral("title"));
	auto* remove = findControl(QStringLiteral("SystemRouterNodeViewRemoveParameter"),
		QStringLiteral("title"));
	QVERIFY(edit);
	QVERIFY(remove);
	QVERIFY(edit->parentWidget());
	QCOMPARE(edit->parentWidget()->objectName(),
		QStringLiteral("SystemRouterNodeViewEditButtons"));

	auto* add = view->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewAddParameter"));
	QVERIFY(add);
	auto* addRow = view->findChild<QWidget*>(
		QStringLiteral("SystemRouterNodeViewAddRow"));
	QVERIFY(addRow);
	auto* settings = view->findChild<QWidget*>(
		QStringLiteral("SystemRouterNodeViewNodeSettings"));
	QVERIFY(settings);

	// В просмотре кнопок редактирования нет.
	QVERIFY(edit->parentWidget()->isHidden());
	QVERIFY(addRow->isHidden());
	QVERIFY(settings->isHidden());

	// Кнопка в заголовке включает режим: появляются кнопки и «+».
	editButton->click();
	QVERIFY(view->isEditMode());
	QVERIFY(document.isEditMode());
	QVERIFY(editButton->isChecked());
	// Режим хранится в `edit`, title остаётся чистым именем узла; `*` — маркер modified.
	QCOMPARE(document.title(), QStringLiteral("Узел"));
	QVERIFY(!document.isModified());
	document.setModified(true);
	QCOMPARE(document.title(), QStringLiteral("Узел"));
	QCOMPARE(document.tabTitle(), QStringLiteral("*Узел"));
	document.setModified(false);
	QVERIFY(!edit->parentWidget()->isHidden());
	QVERIFY(!addRow->isHidden());
	QVERIFY(!settings->isHidden());

	// Повторное нажатие возвращает просмотр.
	editButton->click();
	QVERIFY(!view->isEditMode());
	QVERIFY(!document.isEditMode());
	// Просмотр — режим по умолчанию: заголовок вкладки — просто имя узла.
	QCOMPARE(document.title(), QStringLiteral("Узел"));
	QVERIFY(edit->parentWidget()->isHidden());
	QVERIFY(addRow->isHidden());
	QVERIFY(settings->isHidden());
}

void TestSystemRouter::nodeViewEditParameterDialog() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("count"), 3));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("count"),
		{ QStringLiteral("application/x-integer") }));
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	document.setEditMode(true);

	QToolButton* edit = nullptr;
	for (auto* button : view->findChildren<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewEditParameter"))) {
		if (button->property("propertyId").toString() == QStringLiteral("count")) {
			edit = button;
		}
	}
	QVERIFY(edit);

	bool dialogSeen = false;
	QTimer::singleShot(0, [&dialogSeen]() {
		auto* dialog = qobject_cast<SystemRouterParameterDialog*>(
			QApplication::activeModalWidget());
		QVERIFY(dialog);
		dialogSeen = true;
		QCOMPARE(dialog->name(), QStringLiteral("count"));
		QCOMPARE(dialog->mimeTypes(),
			QStringList({ QStringLiteral("application/x-integer") }));
		QCOMPARE(dialog->value(), QStringLiteral("3"));

		auto* name = dialog->findChild<QLineEdit*>(
			QStringLiteral("SystemRouterParameterName"));
		auto* value = dialog->findChild<PagedTextEditor*>(
			QStringLiteral("SystemRouterParameterValue"));
		QVERIFY(name);
		QVERIFY(value);
		QVERIFY(!value->isReadOnly());
		// Значение правится в text-editor: перенос строк включён всегда,
		// а ширина табуляции — та же, что у блоков просмотра.
		QVERIFY(value->wordWrap());
		QCOMPARE(value->tabWidth(), SystemOptions::kDocumentsTextTabSpacesDefault);

		// Значение правится в text-editor, имя и mime-набор — в том же диалоге.
		name->setText(QStringLiteral("total"));
		value->setText(QStringLiteral("42"));
		dialog->accept();
	});

	edit->click();
	QVERIFY(dialogSeen);

	auto stored = _service->item(item->id());
	QVERIFY(stored);
	QVERIFY(!stored->properties().contains(QStringLiteral("count")));
	QCOMPARE(stored->properties().value(QStringLiteral("total")).toInt(), 42);
	QCOMPARE(stored->propertyMimeTypes(QStringLiteral("total")),
		QStringList({ QStringLiteral("application/x-integer") }));
	QTRY_VERIFY(view->propertyNames().contains(QStringLiteral("total")));
}

void TestSystemRouter::nodeViewAddParameterDialog() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	document.setEditMode(true);

	auto* add = view->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewAddParameter"));
	QVERIFY(add);

	bool dialogSeen = false;
	QTimer::singleShot(0, [&dialogSeen]() {
		auto* dialog = qobject_cast<SystemRouterParameterDialog*>(
			QApplication::activeModalWidget());
		QVERIFY(dialog);
		dialogSeen = true;
		QCOMPARE(dialog->mimeTypes(), QStringList({ QStringLiteral("text/plain") }));

		dialog->findChild<QLineEdit*>(QStringLiteral("SystemRouterParameterName"))
			->setText(QStringLiteral("note"));
		dialog->findChild<PagedTextEditor*>(QStringLiteral("SystemRouterParameterValue"))
			->setText(QStringLiteral("hello"));
		dialog->accept();
	});

	add->click();
	QVERIFY(dialogSeen);

	auto stored = _service->item(item->id());
	QCOMPARE(stored->properties().value(QStringLiteral("note")).toString(),
		QStringLiteral("hello"));
	QTRY_VERIFY(view->propertyNames().contains(QStringLiteral("note")));

	// Повторное имя отклоняется: диалог показывает ошибку и не закрывается.
	bool duplicateRejected = false;
	QTimer::singleShot(0, [&duplicateRejected]() {
		auto* dialog = qobject_cast<SystemRouterParameterDialog*>(
			QApplication::activeModalWidget());
		QVERIFY(dialog);
		dialog->findChild<QLineEdit*>(QStringLiteral("SystemRouterParameterName"))
			->setText(QStringLiteral("note"));
		dialog->accept();

		auto* error = dialog->findChild<QLabel*>(
			QStringLiteral("SystemRouterParameterError"));
		QVERIFY(error);
		QVERIFY(error->isVisible());
		QVERIFY(dialog->isVisible());
		duplicateRejected = true;
		dialog->reject();
	});

	add->click();
	QVERIFY(duplicateRejected);
	QCOMPARE(_service->item(item->id())->properties().size(), 2);
}

void TestSystemRouter::nodeViewRemoveParameter() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("count"), 1));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("count"),
		{ QStringLiteral("application/x-integer") }));
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	document.setEditMode(true);

	QToolButton* remove = nullptr;
	for (auto* button : view->findChildren<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewRemoveParameter"))) {
		if (button->property("propertyId").toString() == QStringLiteral("count")) {
			remove = button;
		}
	}
	QVERIFY(remove);
	remove->click();

	auto stored = _service->item(item->id());
	QVERIFY(!stored->properties().contains(QStringLiteral("count")));
	QVERIFY(stored->propertyMimeTypes(QStringLiteral("count")).isEmpty());
	QTRY_VERIFY(!view->propertyNames().contains(QStringLiteral("count")));
	QVERIFY(view->propertyNames().contains(QStringLiteral("title")));
}

void TestSystemRouter::nodeViewEditModeSettings() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	document.setEditMode(true);

	auto* expanded = view->findChild<QCheckBox*>(
		QStringLiteral("SystemRouterNodeViewAlwaysExpanded"));
	QVERIFY(expanded);
	QVERIFY(!expanded->isChecked());
	expanded->setChecked(true);
	QCOMPARE(_provider->expandedCalls.size(), 1);
	QCOMPARE(_provider->expandedCalls.front().first, item->id());
	QCOMPARE(_provider->expandedCalls.front().second, true);
	QVERIFY(item->expanded());

	auto* glyph = view->findChild<QLineEdit*>(
		QStringLiteral("SystemRouterNodeViewGlyphEdit"));
	QVERIFY(glyph);
	glyph->setText(QStringLiteral("⚙"));
	QVERIFY(QMetaObject::invokeMethod(glyph, "editingFinished"));
	QCOMPARE(TreeNodeGlyph::assigned(_service->item(item->id())),
		QStringLiteral("⚙"));
}

void TestSystemRouter::doubleClickEmitsNodeActivated() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	_provider->setChildren(QVariant(), { item });

	SystemRouterTreeWidget widget(_service.get());
	int activated = 0;
	TreeNodePtr activatedNode;
	connect(&widget, &LazyTreeWidget::nodeActivated, this,
		[&activated, &activatedNode](const TreeNodePtr& node) {
			activated++;
			activatedNode = node;
		});

	auto* model = qobject_cast<QStandardItemModel*>(widget.treeView()->model());
	QVERIFY(model);
	QVERIFY(model->rowCount() > 0);
	const QModelIndex index = model->index(0, 0);

	// QTreeView::activated — путь двойного щелчка/Enter.
	const bool invoked = QMetaObject::invokeMethod(widget.treeView(), "activated",
		Qt::DirectConnection, Q_ARG(QModelIndex, index));
	QVERIFY(invoked);
	QCOMPARE(activated, 1);
	QVERIFY(activatedNode == item);
}

void TestSystemRouter::doubleClickWithoutParametersOpensView() {
	auto root = _service->createItem(QVariant(), QStringLiteral("Root"));
	QVERIFY(root);
	auto child = _service->createItem(root->id(), QStringLiteral("Child"));
	QVERIFY(child);

	// Узел должен быть ленивым, чтобы у него был дочерний элемент.
	root->setChildren(TreeNodeList());
	_provider->setChildren(root->id(), { child });
	_provider->setChildren(QVariant(), { root });

	// Оболочка нужна документу: он создаёт просмотр через MainWindow.
	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	SystemRouterTreeDocument document(_service.get());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-empty-view-test")));

	auto* view = document.tree()->treeView();
	auto* model = qobject_cast<QStandardItemModel*>(view->model());
	QVERIFY(model);
	const QModelIndex index = model->index(0, 0);
	QVERIFY(index.isValid());

	QVERIFY(!view->isExpanded(index));
	QVERIFY(QMetaObject::invokeMethod(view, "activated", Qt::DirectConnection,
		Q_ARG(QModelIndex, index)));

	// Просмотр открывается даже у узла без параметров: только заголовок.
	const auto documentId = QStringLiteral("system-router-node-view-%1")
		.arg(root->id().toString());
	auto* viewDocument = qobject_cast<SystemRouterNodeViewDocument*>(window.document(documentId));
	QVERIFY(viewDocument);
	QCOMPARE(viewDocument->nodeId(), root->id());
	QVERIFY(viewDocument->view());
	QVERIFY(viewDocument->view()->propertyNames().isEmpty());
	// Дерево при этом не разворачивается.
	QVERIFY(!view->isExpanded(index));
}

void TestSystemRouter::doubleClickWithParametersOpensView() {
	auto root = _service->createItem(QVariant(), QStringLiteral("Root"));
	QVERIFY(root);
	QVERIFY(root->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(root->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(root));
	_provider->setChildren(QVariant(), { root });

	// Оболочка нужна документу: он создаёт просмотр через MainWindow.
	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	SystemRouterTreeDocument document(_service.get());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-view-test")));

	auto* view = document.tree()->treeView();
	auto* model = qobject_cast<QStandardItemModel*>(view->model());
	QVERIFY(model);
	const QModelIndex index = model->index(0, 0);
	QVERIFY(index.isValid());

	QVERIFY(QMetaObject::invokeMethod(view, "activated", Qt::DirectConnection,
		Q_ARG(QModelIndex, index)));

	const auto documentId = QStringLiteral("system-router-node-view-%1")
		.arg(root->id().toString());
	auto* viewDocument = qobject_cast<SystemRouterNodeViewDocument*>(window.document(documentId));
	QVERIFY(viewDocument);
	QCOMPARE(viewDocument->nodeId(), root->id());
	QVERIFY(viewDocument->view());
	QCOMPARE(viewDocument->view()->propertyNames(),
		QStringList({ QStringLiteral("title") }));
	QCOMPARE(viewDocument->title(), QStringLiteral("Root"));
}

void TestSystemRouter::doubleClickWithCommandOpensView() {
	auto root = _service->createItem(QVariant(), QStringLiteral("Root"));
	QVERIFY(root);
	QVERIFY(root->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(root->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));
	QVERIFY(_service->updateItem(root));
	_provider->setChildren(QVariant(), { root });

	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	SystemRouterTreeDocument document(_service.get());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-command-view-test")));

	auto* view = document.tree()->treeView();
	auto* model = qobject_cast<QStandardItemModel*>(view->model());
	QVERIFY(model);
	const QModelIndex index = model->index(0, 0);
	QVERIFY(index.isValid());

	// Диалог запуска по двойному щелчку больше не показывается: узел просто
	// открывается в просмотрщике.
	QVERIFY(QMetaObject::invokeMethod(view, "activated", Qt::DirectConnection,
		Q_ARG(QModelIndex, index)));

	const auto documentId = QStringLiteral("system-router-node-view-%1")
		.arg(root->id().toString());
	auto* viewDocument = qobject_cast<SystemRouterNodeViewDocument*>(window.document(documentId));
	QVERIFY(viewDocument);
	QCOMPARE(viewDocument->view()->propertyNames(),
		QStringList({ QStringLiteral("script") }));
}

void TestSystemRouter::treeOpensViewerInEditMode() {
	auto root = _service->createItem(QVariant(), QStringLiteral("Root"));
	QVERIFY(root);
	QVERIFY(root->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(root->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(root));
	root->setChildren(TreeNodeList());
	_provider->setChildren(QVariant(), { root });

	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	SystemRouterTreeDocument document(_service.get());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-edit-view-test")));

	// Пункт «Свойства» открывает тот же документ сразу в режиме правки.
	document.openNodeProperties(root);
	const auto documentId = QStringLiteral("system-router-node-view-%1")
		.arg(root->id().toString());
	auto* viewDocument = qobject_cast<SystemRouterNodeViewDocument*>(
		window.document(documentId));
	QVERIFY(viewDocument);
	QVERIFY(viewDocument->isEditMode());
	QVERIFY(viewDocument->view()->isEditMode());
	// Заголовок вкладки — имя узла без префикса режима редактирования.
	QCOMPARE(viewDocument->title(), QStringLiteral("Root"));

	// «Просмотр» переключает открытый документ обратно, не создавая второй.
	document.openNodeView(root);
	QCOMPARE(window.document(documentId), viewDocument);
	QVERIFY(!viewDocument->isEditMode());
	QVERIFY(!viewDocument->view()->isEditMode());
	QCOMPARE(viewDocument->title(), QStringLiteral("Root"));
}

void TestSystemRouter::treeContextMenuOffersCommandRun() {	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));
	QVERIFY(_service->updateItem(item));
	_provider->setChildren(QVariant(), { item });

	SystemRouterTreeWidget widget(_service.get());
	widget.resize(600, 400);
	widget.show();
	QApplication::processEvents();

	auto* view = widget.treeView();
	auto* model = qobject_cast<QStandardItemModel*>(view->model());
	QVERIFY(model);
	const QModelIndex index = model->index(0, 0);
	QVERIFY(index.isValid());

	int runs = 0;
	TreeNodePtr runNode;
	connect(&widget, &SystemRouterTreeWidget::runRequested, &widget,
		[&runs, &runNode](const TreeNodePtr& node) {
			runs++;
			runNode = node;
		});

	bool menuFound = false;
	bool actionFound = false;
	QTimer::singleShot(0, &widget, [&] {
		auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
		if (!menu) {
			return;
		}

		menuFound = true;
		for (auto* action : menu->actions()) {
			if (!action->text().startsWith(QStringLiteral("Запустить"))) {
				continue;
			}

			actionFound = true;
			action->trigger();
			break;
		}
		menu->close();
	});

	QVERIFY(QMetaObject::invokeMethod(&widget, "onContextMenu", Qt::DirectConnection,
		Q_ARG(QPoint, view->visualRect(index).center())));
	QVERIFY2(menuFound, "контекстное меню не появилось");
	QVERIFY2(actionFound, "в контекстном меню нет пункта запуска");
	QCOMPARE(runs, 1);
	QVERIFY(runNode == item);
}

void TestSystemRouter::doubleClickWithHiddenParametersOpensView() {
	auto root = _service->createItem(QVariant(), QStringLiteral("Root"));
	QVERIFY(root);
	QVERIFY(root->setProperty(QStringLiteral("internal"), QStringLiteral("служебное")));
	QVERIFY(root->setPropertyMimeTypes(QStringLiteral("internal"),
		{ QString::fromLatin1(SystemRouterMime::kHidden), QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(root));

	auto child = _service->createItem(root->id(), QStringLiteral("Child"));
	QVERIFY(child);

	// Узел ленивый: у него есть дочерний элемент.
	root->setChildren(TreeNodeList());
	_provider->setChildren(QVariant(), { root });
	_provider->setChildren(root->id(), { child });

	TestCommandController controller;
	MainWindow window(controller.globalContext(), nullptr, false);

	SystemRouterTreeDocument document(_service.get());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-hidden-view-test")));

	auto* view = document.tree()->treeView();
	auto* model = qobject_cast<QStandardItemModel*>(view->model());
	QVERIFY(model);
	const QModelIndex index = model->index(0, 0);
	QVERIFY(index.isValid());

	QVERIFY(!view->isExpanded(index));
	QVERIFY(QMetaObject::invokeMethod(view, "activated", Qt::DirectConnection,
		Q_ARG(QModelIndex, index)));

	// Скрытые параметры не показываются, но просмотр всё равно открывается.
	const auto documentId = QStringLiteral("system-router-node-view-%1")
		.arg(root->id().toString());
	auto* viewDocument = qobject_cast<SystemRouterNodeViewDocument*>(window.document(documentId));
	QVERIFY(viewDocument);
	QVERIFY(viewDocument->view());
	QVERIFY(viewDocument->view()->propertyNames().isEmpty());
	QVERIFY(!view->isExpanded(index));
}

void TestSystemRouter::nodeViewDocumentShowsSortedParameters() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("count"), 3));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("count"),
		{ QStringLiteral("application/x-integer") }));
	QVERIFY(item->setProperty(QStringLiteral("token"), QStringLiteral("секрет")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("token"),
		{ QString::fromLatin1(SystemRouterMime::kSecret), QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("internal"), QStringLiteral("служебное")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("internal"),
		{ QString::fromLatin1(SystemRouterMime::kHidden), QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(TreeNodeGlyph::propertyName(), QStringLiteral("⚙")));
	QVERIFY(item->setPropertyMimeTypes(TreeNodeGlyph::propertyName(),
		{ QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	QCOMPARE(view->propertyNames(), QStringList({ QStringLiteral("count"),
		QStringLiteral("script"), QStringLiteral("title"), QStringLiteral("token") }));
	QCOMPARE(document.title(), QStringLiteral("Узел"));

	// Информация об узле: глиф, название и идентификатор — отдельными метками.
	auto* glyphLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewGlyph"));
	QVERIFY(glyphLabel);
	QCOMPARE(glyphLabel->text(), QStringLiteral("⚙"));

	auto* nameLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewNodeName"));
	QVERIFY(nameLabel);
	QCOMPARE(nameLabel->text(), QStringLiteral("Узел"));

	auto* idLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewNodeId"));
	QVERIFY(idLabel);
	QVERIFY(idLabel->text().contains(item->id().toString()));

	// Число показывается редактором значения.
	auto* countEditor = findEditorByProperty<QLineEdit>(view, QStringLiteral("count"));
	QVERIFY(countEditor);
	QCOMPARE(countEditor->text(), QStringLiteral("3"));

	// Значение свойства-команды — сам текст скрипта.
	auto* commandEditor = findEditorByProperty<QPlainTextEdit>(view, QStringLiteral("script"));
	QVERIFY(commandEditor);
	QCOMPARE(commandEditor->toPlainText(), kScript);
	QVERIFY(commandEditor->toolTip().contains(QStringLiteral("Скрипт узла")));

	// Секретный параметр виден, но значение скрыто.
	auto* secretLabel = findEditorByProperty<QLabel>(view, QStringLiteral("token"));
	QVERIFY(secretLabel);
	QVERIFY(secretLabel->text().contains(QStringLiteral("скрыто")));

	// Скрытый параметр и глиф в просмотр не попадают.
	QVERIFY(findEditorByProperty<QWidget>(view, QStringLiteral("internal")) == nullptr);
	QVERIFY(findEditorByProperty<QWidget>(view, TreeNodeGlyph::propertyName()) == nullptr);
}

void TestSystemRouter::nodeViewHeaderShowsIdOnNameLine() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	document.resize(900, 500);
	document.show();
	QApplication::processEvents();
	QApplication::processEvents();

	auto* view = document.view();
	QVERIFY(view);
	auto* nameLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewNodeName"));
	auto* idLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewNodeId"));
	QVERIFY(nameLabel);
	QVERIFY(idLabel);
	QCOMPARE(idLabel->parentWidget(), nameLabel->parentWidget());

	const auto nameGeometry = nameLabel->geometry();
	const auto idGeometry = idLabel->geometry();
	QVERIFY2(idGeometry.left() >= nameGeometry.right(),
		"идентификатор узла не стоит справа от названия");
	QVERIFY2(idGeometry.top() < nameGeometry.bottom()
			&& idGeometry.bottom() > nameGeometry.top(),
		"идентификатор узла не находится в одной строке с названием");

	// У узла без команд кнопки запуска в заголовке нет.
	auto* headerRun = view->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewRunCommands"));
	QVERIFY(headerRun);
	QVERIFY(!headerRun->isVisible());
}

void TestSystemRouter::nodeViewButtonsAlignRightAndCollapse() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	document.resize(900, 500);
	document.show();
	QApplication::processEvents();
	QApplication::processEvents();

	auto* view = document.view();
	QVERIFY(view);
	auto* nameLabel = view->findChild<QLabel*>(QStringLiteral("SystemRouterNodeViewParameterName"));
	QVERIFY(nameLabel);
	auto* block = nameLabel->parentWidget();
	QVERIFY(block);

	const auto button = [block](const QString& objectName) -> QToolButton* {
		for (auto* candidate : block->findChildren<QToolButton*>(objectName)) {
			if (candidate->property("propertyId").toString() == QStringLiteral("title")) {
				return candidate;
			}
		}
		return nullptr;
	};

	auto* copyName = button(QStringLiteral("SystemRouterNodeViewCopyName"));
	auto* copyValue = button(QStringLiteral("SystemRouterNodeViewCopyValue"));
	auto* collapse = button(QStringLiteral("SystemRouterNodeViewCollapse"));
	QVERIFY(copyName);
	QVERIFY(copyValue);
	QVERIFY(collapse);

	// Название остаётся слева, все кнопки — справа.
	QVERIFY(nameLabel->x() < copyName->x());
	QVERIFY(copyName->x() < copyValue->x());
	QVERIFY(copyValue->x() < collapse->x());
	QVERIFY2(block->width() - collapse->geometry().right() <= 4,
		"кнопка сворачивания не прижата к правому краю блока");

	// Кнопки редактирования в просмотре скрыты и стоят левее копирования
	// значения — при включении режима они не сдвигают правые кнопки.
	auto* editGroup = block->findChild<QWidget*>(
		QStringLiteral("SystemRouterNodeViewEditButtons"));
	QVERIFY(editGroup);
	QVERIFY(editGroup->isHidden());
	QVERIFY(editGroup->x() < copyValue->x());

	auto* editor = findEditorByProperty<QLineEdit>(view, QStringLiteral("title"));
	QVERIFY(editor);
	QVERIFY(editor->isVisible());

	collapse->click();
	QVERIFY(!editor->isVisible());
	QCOMPARE(collapse->property("expanded").toBool(), false);

	collapse->click();
	QVERIFY(editor->isVisible());
	QCOMPARE(collapse->property("expanded").toBool(), true);
}

void TestSystemRouter::nodeViewHonoursCollapsedAndExpanded() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);

	// `collapsed` — свёрнут, `expanded` — развёрнут явно, без пометок —
	// развёрнут по умолчанию.
	QVERIFY(item->setProperty(QStringLiteral("collapsed"), QStringLiteral("свёрнут")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("collapsed"),
		{ QString::fromLatin1(SystemRouterMime::kCollapsed), QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("expanded"), QStringLiteral("развёрнут")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("expanded"),
		{ QString::fromLatin1(SystemRouterMime::kExpanded), QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("plain"), QStringLiteral("по умолчанию")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("plain"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	document.resize(900, 500);
	document.show();
	QApplication::processEvents();
	QApplication::processEvents();

	auto* view = document.view();
	QVERIFY(view);

	const auto collapseButton = [view](const QString& propertyName) -> QToolButton* {
		for (auto* button : view->findChildren<QToolButton*>(
			QStringLiteral("SystemRouterNodeViewCollapse"))) {
			if (button->property("propertyId").toString() == propertyName) {
				return button;
			}
		}
		return nullptr;
	};

	// Виджет значения — первый с этим objectName внутри блока параметра.
	const auto valueEditor = [](QToolButton* button) -> QWidget* {
		auto* block = button ? button->parentWidget() : nullptr;
		return block
			? block->findChild<QWidget*>(QStringLiteral("SystemRouterNodeViewValue"))
			: nullptr;
	};

	auto* collapsed = collapseButton(QStringLiteral("collapsed"));
	QVERIFY(collapsed);
	QCOMPARE(collapsed->property("expanded").toBool(), false);
	QCOMPARE(collapsed->text(), QString::fromUtf8("▸"));
	auto* collapsedEditor = valueEditor(collapsed);
	QVERIFY(collapsedEditor);
	QVERIFY(!collapsedEditor->isVisible());

	auto* expanded = collapseButton(QStringLiteral("expanded"));
	QVERIFY(expanded);
	QCOMPARE(expanded->property("expanded").toBool(), true);
	QCOMPARE(expanded->text(), QString::fromUtf8("▾"));
	auto* expandedEditor = valueEditor(expanded);
	QVERIFY(expandedEditor);
	QVERIFY(expandedEditor->isVisible());

	auto* plain = collapseButton(QStringLiteral("plain"));
	QVERIFY(plain);
	QCOMPARE(plain->property("expanded").toBool(), true);
	auto* plainEditor = valueEditor(plain);
	QVERIFY(plainEditor);
	QVERIFY(plainEditor->isVisible());

	// Кнопка разворачивает свёрнутый параметр, как и раньше.
	collapsed->click();
	QCOMPARE(collapsed->property("expanded").toBool(), true);
	QVERIFY(collapsedEditor->isVisible());
}

void TestSystemRouter::nodeViewRunButtons() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewWidget widget(_service.get());
	widget.setNodeId(item->id());
	widget.resize(900, 500);
	widget.show();
	QApplication::processEvents();
	QApplication::processEvents();

	auto* headerRun = widget.findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewRunCommands"));
	QVERIFY(headerRun);
	QVERIFY(headerRun->isVisible());

	int headerRuns = 0;
	TreeNodePtr headerNode;
	connect(&widget, &SystemRouterNodeViewWidget::runCommandsRequested, &widget,
		[&headerRuns, &headerNode](const TreeNodePtr& node) {
			headerRuns++;
			headerNode = node;
		});
	headerRun->click();
	QCOMPARE(headerRuns, 1);
	QVERIFY(headerNode == item);

	const auto findRunButton = [&widget](const QString& propertyName) -> QToolButton* {
		for (auto* button : widget.findChildren<QToolButton*>(
			QStringLiteral("SystemRouterNodeViewRunCommand"))) {
			if (button->property("propertyId").toString() == propertyName) {
				return button;
			}
		}
		return nullptr;
	};

	auto* scriptRun = findRunButton(QStringLiteral("script"));
	QVERIFY(scriptRun);
	QVERIFY(scriptRun->isVisible());
	QVERIFY(findRunButton(QStringLiteral("title")) == nullptr);

	int commandRuns = 0;
	QString commandName;
	connect(&widget, &SystemRouterNodeViewWidget::runCommandRequested, &widget,
		[&commandRuns, &commandName](const TreeNodePtr&, const QString& propertyName) {
			commandRuns++;
			commandName = propertyName;
		});
	scriptRun->click();
	QCOMPARE(commandRuns, 1);
	QCOMPARE(commandName, QStringLiteral("script"));

	// Кнопка запуска команды стоит перед именем параметра — левее остальных
	// кнопок строки: командные параметры отличаются уже расположением.
	auto* block = scriptRun->parentWidget();
	QVERIFY(block);
	auto* nameLabel = block->findChild<QLabel*>(
		QStringLiteral("SystemRouterNodeViewParameterName"));
	auto* copyName = block->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewCopyName"));
	auto* copyValue = block->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewCopyValue"));
	auto* collapse = block->findChild<QToolButton*>(
		QStringLiteral("SystemRouterNodeViewCollapse"));
	QVERIFY(nameLabel);
	QVERIFY(copyName);
	QVERIFY(copyValue);
	QVERIFY(collapse);
	QCOMPARE(collapse->property("propertyId").toString(), QStringLiteral("script"));

	QVERIFY(scriptRun->x() < nameLabel->x());
	// Копирование имени — сразу за именем.
	QVERIFY(nameLabel->x() < copyName->x());
	QVERIFY(copyName->x() < copyValue->x());
	QVERIFY(copyValue->x() < collapse->x());
	QVERIFY2(block->width() - collapse->geometry().right() <= 4,
		"кнопка сворачивания не прижата к правому краю блока");
}

void TestSystemRouter::nodeViewValueBlocksGrowAndUseHighlightedEditor() {
	TestLanguageDatabase languageDatabase;
	QVERIFY2(languageDatabase.isValid(), qPrintable(languageDatabase.error()));
	LanguageService* languages = languageDatabase.service();

	QStringList lines;
	for (int i = 0; i < 30; i++) {
		lines.append(QStringLiteral("line %1").arg(i));
	}
	const auto longLine = QString(400, QLatin1Char('x'));

	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("script"), lines.join(QLatin1Char('\n'))));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QStringLiteral("text/x-multiline") }));
	QVERIFY(item->setProperty(QStringLiteral("long"), longLine));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("long"),
		{ QStringLiteral("text/x-multiline") }));
	QVERIFY(item->setProperty(QStringLiteral("json"),
		QStringLiteral("{\"key\": \"value\", \"count\": 1}")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("json"),
		{ QStringLiteral("application/json") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	view->setLanguageService(languages);
	document.resize(900, 400);
	document.show();
	QApplication::processEvents();
	QApplication::processEvents();

	auto* script = findEditorByProperty<QPlainTextEdit>(view, QStringLiteral("script"));
	QVERIFY(script);
	QVERIFY(script->isReadOnly());
	// В просмотре текст всегда переносится по ширине блока: горизонтальной
	// прокрутки нет, высота растёт вместе с числом экранных строк.
	QCOMPARE(script->lineWrapMode(), QPlainTextEdit::WidgetWidth);
	QCOMPARE(script->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
	QCOMPARE(script->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
	QCOMPARE(script->verticalScrollBar()->maximum(), 0);
	QVERIFY(script->height() > 300);

	// Ширина табуляции — из системного параметра documents.text.tab.spaces
	// (по умолчанию 2), как у PagedTextDocument.
	const qreal tabStop = QFontMetricsF(script->font()).horizontalAdvance(QLatin1Char('M'))
		* SystemOptions::kDocumentsTextTabSpacesDefault;
	QVERIFY2(qAbs(script->tabStopDistance() - tabStop) < 0.5,
		"ширина табуляции не из системного параметра");

	// Длинная строка переносится, а не прокручивается по горизонтали.
	auto* longEditor = findEditorByProperty<QPlainTextEdit>(view, QStringLiteral("long"));
	QVERIFY(longEditor);
	QCOMPARE(longEditor->lineWrapMode(), QPlainTextEdit::WidgetWidth);
	QCOMPARE(longEditor->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
	QVERIFY2(longEditor->height() > longEditor->fontMetrics().lineSpacing() * 2,
		"длинная строка не переносится по ширине блока");

	auto* jsonEditor = findEditorByProperty<QPlainTextEdit>(view, QStringLiteral("json"));
	QVERIFY(jsonEditor);
	QVERIFY(jsonEditor->isReadOnly());
	// Подсветка — Highlighter документа: язык выбран по mime-типу значения,
	// поэтому для json он есть, а для текста без правил — нет.
	auto* highlighter = jsonEditor->document()->findChild<Highlighter*>();
	QVERIFY(highlighter);
	QVERIFY(highlighter->language());
	QCOMPARE(highlighter->language()->id(), QStringLiteral("json"));
	QCOMPARE(jsonEditor->verticalScrollBar()->maximum(), 0);
	QVERIFY(jsonEditor->height() > 30);
}

void TestSystemRouter::nodeViewTextEditorsUseTabSpacesOption() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("script"),
		QStringLiteral("\tindent\n\tindent")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QStringLiteral("text/x-multiline") }));
	QVERIFY(_service->updateItem(item));

	// Given: без контекста действует значение по умолчанию.
	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	QCOMPARE(view->tabSpaces(), SystemOptions::kDocumentsTextTabSpacesDefault);

	// When: документу назначается контекст, который видит системный параметр
	// ширины табуляции (Lazy читает переменную глобального контекста).
	TestCommandController controller;
	QVERIFY(controller.globalContext()->setVariable(
		QString::fromLatin1(SystemOptions::kDocumentsTextTabSpaces), 6));
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-tab-spaces-test")));

	// Then: значение применено и к виджету, и к уже созданному text-editor.
	QCOMPARE(view->tabSpaces(), 6);
	auto* editor = findEditorByProperty<QPlainTextEdit>(view, QStringLiteral("script"));
	QVERIFY(editor);
	QCOMPARE(editor->lineWrapMode(), QPlainTextEdit::WidgetWidth);
	const qreal expected = QFontMetricsF(editor->font())
		.horizontalAdvance(QLatin1Char('M')) * 6;
	QVERIFY2(qAbs(editor->tabStopDistance() - expected) < 0.5,
		"ширина табуляции не из системного параметра documents.text.tab.spaces");
}

void TestSystemRouter::mimeTypesDialogFiltersAndSorts() {
	PropertyDescriptorDialog dialog;
	dialog.setMimeTypes({ QStringLiteral("text/plain"),
		QStringLiteral("application/x-mp-secret") });
	dialog.setAdditionalMimeTypes({ QStringLiteral("application/x-zeta"),
		QStringLiteral("application/x-alpha") });

	auto* list = dialog.findChild<QListWidget*>(
		QStringLiteral("PropertyDescriptorMimeList"));
	QVERIFY(list);
	auto* search = dialog.findChild<QLineEdit*>(
		QStringLiteral("PropertyDescriptorMimeSearch"));
	QVERIFY(search);

	const auto rows = [list]() {
		QStringList result;
		for (int row = 0; row < list->count(); row++) {
			result.append(list->item(row)->text());
		}
		return result;
	};
	const auto checkedRows = [list]() {
		QStringList result;
		for (int row = 0; row < list->count(); row++) {
			if (list->item(row)->checkState() == Qt::Checked) {
				result.append(list->item(row)->text());
			}
		}
		return result;
	};

	// Then: отмеченные типы — сверху, внутри групп — по имени.
	QCOMPARE(checkedRows(), QStringList({ QStringLiteral("application/x-mp-secret"),
		QStringLiteral("text/plain") }));
	const auto visibleRows = rows();
	QVERIFY(visibleRows.size() > 2);
	for (int row = 0; row < visibleRows.size(); row++) {
		QVERIFY2((list->item(row)->checkState() == Qt::Checked) == (row < 2),
			"отмеченные типы не стоят в начале списка");
	}
	QStringList sortedRows = visibleRows.mid(2);
	std::sort(sortedRows.begin(), sortedRows.end(),
		[](const QString& left, const QString& right) {
			return QString::compare(left, right, Qt::CaseInsensitive) < 0;
		});
	QCOMPARE(visibleRows.mid(2), sortedRows);

	// Поиск фильтрует по подстроке без учёта регистра; отмеченные типы
	// остаются видимыми и отмеченными.
	search->setText(QStringLiteral("ALPHA"));
	QVERIFY(rows().contains(QStringLiteral("application/x-alpha")));
	QVERIFY(!rows().contains(QStringLiteral("application/x-zeta")));
	QCOMPARE(checkedRows(), QStringList({ QStringLiteral("application/x-mp-secret"),
		QStringLiteral("text/plain") }));

	// Отметка, поставленная при активном фильтре, не сбрасывается.
	QListWidgetItem* alpha = nullptr;
	for (int row = 0; row < list->count(); row++) {
		if (list->item(row)->text() == QStringLiteral("application/x-alpha")) {
			alpha = list->item(row);
		}
	}
	QVERIFY(alpha);
	alpha->setCheckState(Qt::Checked);
	search->clear();

	QTRY_COMPARE(checkedRows(), QStringList({ QStringLiteral("application/x-alpha"),
		QStringLiteral("application/x-mp-secret"), QStringLiteral("text/plain") }));
	// Порядок вывода — порядок набора: первый mime-тип остаётся основным,
	// несмотря на алфавитную сортировку строк списка.
	QCOMPARE(dialog.mimeTypes(), QStringList({ QStringLiteral("text/plain"),
		QStringLiteral("application/x-mp-secret"),
		QStringLiteral("application/x-alpha") }));
}

void TestSystemRouter::nodeViewCopyButtonsCopyNameAndValue() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("token"), QStringLiteral("секрет")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("token"),
		{ QString::fromLatin1(SystemRouterMime::kSecret), QStringLiteral("text/plain") }));
	QVERIFY(item->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);

	// Сигнал виджета — контракт копирования: системный буфер обмена может быть
	// недоступен в среде тестов, а подготовленный текст — всегда.
	QSignalSpy spy(view, &SystemRouterNodeViewWidget::copied);

	const auto findCopyButton = [view](const QString& objectName, const QString& name) -> QToolButton* {
		for (auto* button : view->findChildren<QToolButton*>(objectName)) {
			if (button->property("propertyId").toString() == name) {
				return button;
			}
		}
		return nullptr;
	};

	auto* copyName = findCopyButton(QStringLiteral("SystemRouterNodeViewCopyName"),
		QStringLiteral("title"));
	QVERIFY(copyName);
	QVERIFY(copyName->isEnabled());
	copyName->click();
	QCOMPARE(spy.count(), 1);
	QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("title"));

	auto* copyValue = findCopyButton(QStringLiteral("SystemRouterNodeViewCopyValue"),
		QStringLiteral("title"));
	QVERIFY(copyValue);
	QVERIFY(copyValue->isEnabled());
	copyValue->click();
	QCOMPARE(spy.count(), 2);
	QCOMPARE(spy.at(1).at(0).toString(), QStringLiteral("Текст"));

	// Значение секретного параметра скопировать нельзя.
	auto* secretCopy = findCopyButton(QStringLiteral("SystemRouterNodeViewCopyValue"),
		QStringLiteral("token"));
	QVERIFY(secretCopy);
	QVERIFY(!secretCopy->isEnabled());
	secretCopy->click();
	QCOMPARE(spy.count(), 2);

	// Для параметра-команды копируется текст скрипта.
	auto* scriptCopy = findCopyButton(QStringLiteral("SystemRouterNodeViewCopyValue"),
		QStringLiteral("script"));
	QVERIFY(scriptCopy);
	QVERIFY(scriptCopy->isEnabled());
	scriptCopy->click();
	QCOMPARE(spy.count(), 3);
	QCOMPARE(spy.at(2).at(0).toString(), kScript);
}

void TestSystemRouter::nodeViewKeepsRowsAtTopAndScrolls() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	for (int i = 0; i < 40; i++) {
		const auto name = QStringLiteral("param%1").arg(i, 2, 10, QLatin1Char('0'));
		QVERIFY(item->setProperty(name, i));
		QVERIFY(item->setPropertyMimeTypes(name,
			{ QStringLiteral("application/x-integer") }));
	}
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	// Широкий документ: колонка чтения должна быть ограничена по ширине и
	// центрирована, а прокрутка — остаться у правого края.
	document.resize(1200, 400);
	document.show();
	QApplication::processEvents();
	// Блоки значений растягиваются по содержимому, поэтому после первого
	// прохода раскладки нужен ещё один: размеры блоков меняют отступы колонки.
	QApplication::processEvents();

	auto* content = document.findChild<QWidget*>(
		QStringLiteral("SystemRouterNodeViewContent"));
	QVERIFY(content);
	auto* contentLayout = qobject_cast<QVBoxLayout*>(content->layout());
	QVERIFY(contentLayout);

	// Свободное место по вертикали забирает распорка в конце списка:
	// блоки параметров остаются компактными у верхнего края.
	const auto lastItem = contentLayout->itemAt(contentLayout->count() - 1);
	QVERIFY(lastItem);
	QVERIFY(lastItem->spacerItem() != nullptr);

	auto* scroll = document.findChild<QScrollArea*>(
		QStringLiteral("SystemRouterNodeViewScroll"));
	QVERIFY(scroll);
	QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
	QCOMPARE(scroll->verticalScrollBar()->value(), 0);

	auto* view = document.view();
	QVERIFY(view);
	auto* viewLayout = view->layout();
	QVERIFY(viewLayout);
	// Корневая раскладка без полей: прокрутка стоит у края документа.
	QCOMPARE(viewLayout->contentsMargins(), QMargins());
	QCOMPARE(scroll->mapTo(view, QPoint(scroll->width() - 1, 0)).x(), view->width() - 1);

	// Колонка чтения ограничена по ширине и центрирована: отступы раскладки
	// увеличены на половину свободного места слева и справа.
	const auto insets = ReadingLayoutTheme::defaultContentMargins();
	const auto layoutMargins = contentLayout->contentsMargins();
	const int leftSide = layoutMargins.left() - insets.left();
	const int rightSide = layoutMargins.right() - insets.right();
	QVERIFY2(leftSide > 0, "колонка не центрирована в широком документе");
	QVERIFY2(qAbs(leftSide - rightSide) <= 1, "центрирование неравномерно");
	const int columnWidth = content->width() - layoutMargins.left() - layoutMargins.right();
	const int expectedWidth = ReadingLayoutTheme::defaultContentMaxWidth()
		- insets.left() - insets.right();
	QCOMPARE(columnWidth, expectedWidth);

	QLabel* firstName = nullptr;
	for (auto* label : content->findChildren<QLabel*>(
		QStringLiteral("SystemRouterNodeViewParameterName"))) {
		if (label->property("propertyName").toString() == QStringLiteral("param00")) {
			firstName = label;
			break;
		}
	}
	QVERIFY(firstName);
	const auto topLeft = firstName->mapTo(scroll->viewport(), QPoint(0, 0));
	QCOMPARE(topLeft.x(), layoutMargins.left());
	QVERIFY2(topLeft.y() >= layoutMargins.top(),
		qPrintable(QStringLiteral("первый параметр выше отступа области чтения: y=%1")
			.arg(topLeft.y())));
	// Заголовок узла прокручивается вместе с параметрами и стоит выше первого
	// блока; параметры не центрируются по высоте области просмотра.
	QVERIFY2(topLeft.y() < scroll->viewport()->height() / 2,
		qPrintable(QStringLiteral("первый параметр слишком далеко от верхнего края: y=%1")
			.arg(topLeft.y())));
}

void TestSystemRouter::nodeViewReadingInsetsComeFromTheme() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	// Given: тема задаёт отступы и ширину колонки в reading.yaml.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto themePath = dir.filePath(ReadingLayoutTheme::fileName());
	const QByteArray themeText =
		"content:\n  maxWidth: 640\n  top: 10\n  right: 30\n  bottom: 8\n  left: 34\n";
	QFile themeFile(themePath);
	QVERIFY(themeFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
	QVERIFY(themeFile.write(themeText) == themeText.size());
	themeFile.close();

	Resources resources;
	resources.Directories.set(QStringLiteral("path.theme"), QDir(dir.path()));
	TestCommandController controller(&resources);

	// When: документу назначается контекст с доступом к теме.
	SystemRouterNodeViewDocument document(_service.get(), item->id());
	document.setContext(controller.globalContext()->createScopedContext(
		QStringLiteral("system-router-node-view-theme")));

	// Then: отступы и ширина берутся из темы и применяются к колонке чтения,
	// а не к корневой раскладке (прокрутка остаётся у края документа).
	auto* view = document.view();
	QVERIFY(view);
	QCOMPARE(view->contentMargins(), QMargins(34, 10, 30, 8));
	QCOMPARE(view->contentMaxWidth(), 640);
	auto* viewLayout = view->layout();
	QVERIFY(viewLayout);
	QCOMPARE(viewLayout->contentsMargins(), QMargins());

	auto* content = document.findChild<QWidget*>(
		QStringLiteral("SystemRouterNodeViewContent"));
	QVERIFY(content);
	auto* contentLayout = qobject_cast<QVBoxLayout*>(content->layout());
	QVERIFY(contentLayout);
	QCOMPARE(contentLayout->contentsMargins(), QMargins(34, 10, 30, 8));
}

void TestSystemRouter::nodeViewRefreshesOnNodeChange() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("title"), QStringLiteral("Текст")));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("title"),
		{ QStringLiteral("text/plain") }));
	QVERIFY(_service->updateItem(item));

	SystemRouterNodeViewDocument document(_service.get(), item->id());
	auto* view = document.view();
	QVERIFY(view);
	QCOMPARE(view->propertyNames(), QStringList({ QStringLiteral("title") }));

	QVERIFY(_service->renameItem(item->id(), QStringLiteral("Новое имя")));
	QTRY_COMPARE(document.title(), QStringLiteral("Новое имя"));

	// В редактировании заголовок — то же имя узла без префиксов: он
	// обновляется при переименовании и не зависит от переключения режима.
	document.setEditMode(true);
	QCOMPARE(document.title(), QStringLiteral("Новое имя"));
	QVERIFY(_service->renameItem(item->id(), QStringLiteral("Ещё имя")));
	QTRY_COMPARE(document.title(), QStringLiteral("Ещё имя"));
	document.setEditMode(false);
	QCOMPARE(document.title(), QStringLiteral("Ещё имя"));

	QVERIFY(item->setProperty(QStringLiteral("count"), 5));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("count"),
		{ QStringLiteral("application/x-integer") }));
	QVERIFY(_service->updateItem(item));
	QTRY_COMPARE(view->propertyNames(), QStringList({ QStringLiteral("count"),
		QStringLiteral("title") }));
}

void TestSystemRouter::scriptDialogOffersView() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	QVERIFY(item->setProperty(QStringLiteral("script"), kScript));
	QVERIFY(item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) }));

	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);

	SystemRouterScriptDialog dialog(previews);

	auto* startButton = dialog.findChild<QPushButton*>(
		QStringLiteral("SystemRouterScriptStartButton"));
	QVERIFY(startButton);
	QVERIFY(startButton->isEnabled());
	QVERIFY(startButton->isDefault());

	auto* viewButton = dialog.findChild<QPushButton*>(
		QStringLiteral("SystemRouterScriptViewButton"));
	QVERIFY(viewButton);
	QVERIFY(viewButton->isEnabled());

	auto* cancelButton = dialog.findChild<QPushButton*>(
		QStringLiteral("SystemRouterScriptCancelButton"));
	QVERIFY(cancelButton);

	dialog.show();
	QApplication::processEvents();

	// «Запуск» и «Просмотр» — слева, «Отмена» — у правого края.
	QVERIFY(startButton->x() < viewButton->x());
	QVERIFY(viewButton->x() < cancelButton->x());
	QCOMPARE(startButton->y(), viewButton->y());
	QCOMPARE(viewButton->y(), cancelButton->y());
	QVERIFY(startButton->x() < dialog.width() / 2);
	QVERIFY(cancelButton->geometry().right() > dialog.width() * 3 / 4);

	viewButton->click();
	QCOMPARE(dialog.result(), SystemRouterScriptDialog::ViewResult);
}

void TestSystemRouter::previewsKeepScriptText() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);

	item->setProperty(QStringLiteral("first-url"), QStringLiteral("https://www.google.com"));
	item->setPropertyMimeTypes(QStringLiteral("first-url"),
		{ QString::fromLatin1(SystemRouterMime::kCommandParameter), QStringLiteral("text/plain") });
	item->setProperty(QStringLiteral("script"), QStringLiteral(
		"authorize url={{first-url}}, missing={{missing}}"));
	item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	// Preview хранит текст скрипта как он сохранён в узле: подстановку
	// выполняет CommandProcessor при запуске.
	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);

	const auto& preview = previews.first();
	QVERIFY(preview.error.isEmpty());
	QCOMPARE(preview.propertyName, QStringLiteral("script"));
	QCOMPARE(preview.script,
		QStringLiteral("authorize url={{first-url}}, missing={{missing}}"));
}

void TestSystemRouter::previewsForNodeUsesPropertyValues() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("first"), QStringLiteral("first script"));
	item->setPropertyMimeTypes(QStringLiteral("first"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });
	item->setProperty(QStringLiteral("second"), QStringLiteral("second script"));
	item->setPropertyMimeTypes(QStringLiteral("second"),
		{ QStringLiteral("text/plain"), QString::fromLatin1(SystemRouterMime::kCommand) });

	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 2);
	QCOMPARE(previews.at(0).propertyName, QStringLiteral("first"));
	QCOMPARE(previews.at(0).script, QStringLiteral("first script"));
	QVERIFY(previews.at(0).error.isEmpty());
	QCOMPARE(previews.at(1).propertyName, QStringLiteral("second"));
	QCOMPARE(previews.at(1).script, QStringLiteral("second script"));
	QVERIFY(previews.at(1).error.isEmpty());
}

void TestSystemRouter::scriptExecuteSubstitutesNodeParameters() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("url"), QStringLiteral("https://www.google.com"));
	item->setPropertyMimeTypes(QStringLiteral("url"),
		{ QString::fromLatin1(SystemRouterMime::kCommandParameter), QStringLiteral("text/plain") });
	item->setProperty(QStringLiteral("token"), QStringLiteral("secret"));
	item->setPropertyMimeTypes(QStringLiteral("token"),
		{ QString::fromLatin1(SystemRouterMime::kContextVariable) });
	item->setProperty(QStringLiteral("script"),
		QStringLiteral("probe url={{url}}, action=create"));
	item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	ProbeCommandController controller;
	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);
	QVERIFY2(SystemRouterScript::execute(item, previews.first(),
		controller.globalContext(), &controller), "скрипт не выполнен");

	// Параметр подставлен из свойства узла, команда получила его значение.
	QVERIFY(controller.spy()->executed);
	QCOMPARE(controller.spy()->received->variable(QStringLiteral("url")).toString(),
		QStringLiteral("https://www.google.com"));
	QCOMPARE(controller.spy()->received->variable(QStringLiteral("action")).toString(),
		QStringLiteral("create"));
	// Контекстная переменная узла доступна команде.
	QCOMPARE(controller.spy()->received->variable(QStringLiteral("token")).toString(),
		QStringLiteral("secret"));
}

void TestSystemRouter::scriptExecuteUsesGlobalContext() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("script"),
		QStringLiteral("probe action=create"));
	item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	ProbeCommandController controller;
	// Узел открыт из документа: команда не должна наследовать его контекст,
	// иначе созданный ею документ попадёт в `.documents.{просмотр}.documents.*`.
	auto documents = controller.globalContext()->createScopedContext(
		QStringLiteral("documents"));
	auto documentContext = documents->createScopedContext(QStringLiteral("view"));
	QVERIFY(documentContext->isDocumentContext());

	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);
	QVERIFY2(SystemRouterScript::execute(item, previews.first(),
		documentContext, &controller), "скрипт не выполнен");

	QVERIFY(controller.spy()->executed);
	// Контекст команды — потомок глобального: у него нет документа-владельца,
	// поэтому `documents action=create` создаст документ от глобального
	// контекста (`.documents.{id}`).
	QVERIFY(!controller.spy()->received->owningDocumentContext());
	QCOMPARE(controller.spy()->received->parentContext()->parentContext(),
		controller.globalContext());
}

void TestSystemRouter::scriptExecuteResolvesContextVariableSource() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("restore-context"),
		QStringLiteral("probe context={{destination-context-name}}"));
	item->setPropertyMimeTypes(QStringLiteral("restore-context"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });
	item->setProperty(QStringLiteral("destination-context-name"),
		QStringLiteral("documents.active.context"));
	item->setPropertyMimeTypes(QStringLiteral("destination-context-name"),
		{ QString::fromLatin1(SystemRouterMime::kContextVariableSource) });

	ProbeCommandController controller;
	controller.globalContext()->setVariable(QStringLiteral("documents.active.context"),
		QStringLiteral(".documents.notes"));

	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);
	QVERIFY2(SystemRouterScript::execute(item, previews.first(),
		controller.globalContext(), &controller), "скрипт не выполнен");

	// Свойство-источник подставило значение переменной контекста, а не имя.
	QCOMPARE(controller.spy()->received->variable(QStringLiteral("context")).toString(),
		QStringLiteral(".documents.notes"));
}

void TestSystemRouter::scriptExecuteFailsWithoutContextVariable() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("destination-context-name"),
		QStringLiteral("documents.active.context"));
	item->setPropertyMimeTypes(QStringLiteral("destination-context-name"),
		{ QString::fromLatin1(SystemRouterMime::kContextVariableSource) });
	item->setProperty(QStringLiteral("script"),
		QStringLiteral("probe context={{destination-context-name}}"));
	item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	ProbeCommandController controller;
	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);

	// Переменной-источника нет — скрипт не выполняется.
	QVERIFY(!SystemRouterScript::execute(item, previews.first(),
		controller.globalContext(), &controller));
	QVERIFY(!controller.spy()->executed);
}

void TestSystemRouter::scriptDialogShowsPreview() {
	auto item = _service->createItem(QVariant(), QStringLiteral("Узел"));
	QVERIFY(item);
	item->setProperty(QStringLiteral("script"), QStringLiteral("run {{missing}}"));
	item->setPropertyMimeTypes(QStringLiteral("script"),
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	const auto previews = SystemRouterScript::forNode(item);
	QCOMPARE(previews.size(), 1);

	SystemRouterScriptDialog dialog(previews);
	auto* list = dialog.findChild<QListWidget*>(QStringLiteral("SystemRouterScriptList"));
	QVERIFY(list);
	QCOMPARE(list->count(), 1);
	QCOMPARE(list->item(0)->text(), QStringLiteral("script"));

	auto* code = dialog.findChild<QPlainTextEdit*>(QStringLiteral("SystemRouterScriptCode"));
	QVERIFY(code);
	QCOMPARE(code->toPlainText(), QStringLiteral("run {{missing}}"));
	QVERIFY(dialog.selectedPreview().error.isEmpty());
}

void TestSystemRouter::saveNodeDialogStoresVariablesAndCommand() {
	// Given: узел и контекст документа с собственными переменными; значение
	// `inherited` приходит из глобального контекста.
	auto node = _service->createItem(QVariant(), QStringLiteral("Сохранённое состояние"));
	QVERIFY(node);

	TestCommandController controller;
	auto documentContext = controller.globalContext()->createScopedContext(
		QStringLiteral("document"));
	documentContext->setVariable(QStringLiteral("path"),
		QStringLiteral("C:/notes.txt"));
	documentContext->setVariableMimeType(QStringLiteral("path"),
		QStringLiteral("text/x-file-path"));
	documentContext->setVariable(QStringLiteral("count"), 3);
	documentContext->setVariable(QStringLiteral("body"),
		QStringLiteral("{\n\t\"test\": 1,\n\t\"test2\": 2\n}"));
	documentContext->setVariable(QStringLiteral("class.name"),
		QStringLiteral("TestDocument"));
	documentContext->setVariable(QStringLiteral("glyph"), QStringLiteral("🧭"));
	controller.globalContext()->setVariable(QStringLiteral("inherited"),
		QStringLiteral("global"));

	// Метаданные типа документа задают параметры восстановления: у тестового
	// документа это только `path`, поэтому `count` по умолчанию не отмечен.
	controller.widgets()->registerDocumentMetadata(QStringLiteral("TestDocument"),
		std::make_unique<RestoreTestMetadata>());

	SystemRouterSaveNodeDialog dialog(_service.get(), documentContext);
	dialog.setConfirmOverwrite(false);

	auto* variables = dialog.findChild<QTreeWidget*>(
		QStringLiteral("SystemRouterSaveNodeVariables"));
	QVERIFY(variables);
	// Высота строк не зависит от длины значения: текст обрезается, полный
	// вариант показывается стандартной подсказкой Qt.
	QVERIFY(!variables->wordWrap());
	QVERIFY(variables->uniformRowHeights());
	const auto findItem = [variables](const QString& name) -> QTreeWidgetItem* {
		for (int i = 0; i < variables->topLevelItemCount(); i++) {
			if (variables->topLevelItem(i)->text(0) == name) {
				return variables->topLevelItem(i);
			}
		}
		return nullptr;
	};
	const auto checkState = [&findItem](const QString& name) {
		const auto* item = findItem(name);
		return item ? item->checkState(0) : Qt::Unchecked;
	};

	// По умолчанию отмечены только параметры восстановления из метаданных
	// типа; остальные собственные переменные — нет. Глиф настраивается
	// отдельным полем и в списке переменных не участвует.
	QCOMPARE(checkState(QStringLiteral("path")), Qt::Checked);
	QCOMPARE(checkState(QStringLiteral("count")), Qt::Unchecked);
	QCOMPARE(checkState(QStringLiteral("inherited")), Qt::Unchecked);
	QVERIFY(!findItem(QStringLiteral("glyph")));
	QCOMPARE(findItem(QStringLiteral("path"))->text(4), QStringLiteral("✓"));
	QVERIFY(findItem(QStringLiteral("count"))->text(4).isEmpty());
	// Многострочное значение (body) показывается одной строкой; полный текст
	// с переносами остаётся в подсказке.
	auto* bodyItem = findItem(QStringLiteral("body"));
	QVERIFY(bodyItem);
	QVERIFY(!bodyItem->text(1).contains(QLatin1Char('\n')));
	QVERIFY(bodyItem->toolTip(1).contains(QLatin1Char('\n')));

	// Остальную переменную можно отметить вручную: она сохранится, но без
	// признака восстановления.
	findItem(QStringLiteral("count"))->setCheckState(0, Qt::Checked);

	auto* tree = dialog.findChild<SystemRouterTreeWidget*>(
		QStringLiteral("SystemRouterSaveNodeTree"));
	QVERIFY(tree);
	tree->treeView()->expandAndSelectNode(node->id());
	QCoreApplication::processEvents();

	// Пустому узлу предлагается значок документа; его можно заменить.
	auto* glyphEdit = dialog.findChild<QLineEdit*>(
		QStringLiteral("SystemRouterSaveNodeGlyphEdit"));
	QVERIFY(glyphEdit);
	QVERIFY(glyphEdit->isEnabled());
	QCOMPARE(glyphEdit->text(), QStringLiteral("🧭"));
	glyphEdit->setText(QStringLiteral("⚙"));

	auto* glyphPreview = dialog.findChild<QLabel*>(
		QStringLiteral("SystemRouterSaveNodeGlyphPreview"));
	QVERIFY(glyphPreview);
	QCOMPARE(glyphPreview->text(), QStringLiteral("⚙"));

	// When
	QVERIFY(dialog.save());

	// Then: параметры узла заменены отмеченными переменными, глифом и
	// командой создания виджета того же класса.
	const auto saved = _service->item(node->id());
	QVERIFY(saved);
	QCOMPARE(saved->properties().value(QStringLiteral("path")).toString(),
		QStringLiteral("C:/notes.txt"));
	const auto pathMime = saved->propertyMimeTypes(QStringLiteral("path"));
	QVERIFY(pathMime.contains(QStringLiteral("text/x-file-path")));
	QVERIFY(pathMime.contains(QStringLiteral("application/x-mp-context-variable")));
	QCOMPARE(saved->properties().value(QStringLiteral("count")).toInt(), 3);
	const auto countMime = saved->propertyMimeTypes(QStringLiteral("count"));
	QVERIFY(countMime.contains(QStringLiteral("application/x-integer")));
	QVERIFY(!countMime.contains(QStringLiteral("application/x-mp-context-variable")));
	QVERIFY(!saved->properties().contains(QStringLiteral("inherited")));
	QCOMPARE(TreeNodeGlyph::assigned(saved), QStringLiteral("⚙"));
	const auto glyphMime = saved->propertyMimeTypes(TreeNodeGlyph::propertyName());
	QVERIFY(glyphMime.contains(QStringLiteral("text/plain")));
	QVERIFY(glyphMime.contains(QStringLiteral("application/x-mp-context-variable")));
	QCOMPARE(saved->properties().value(QStringLiteral("command")).toString(),
		QStringLiteral("documents action=create, target=TestDocument"));
	QCOMPARE(saved->propertyMimeTypes(QStringLiteral("command")),
		QStringList({ QStringLiteral("application/x-mp-command") }));
	QCOMPARE(dialog.savedNodeId(), node->id());
}

QTEST_MAIN(TestSystemRouter)
#include "test_system_router.moc"
