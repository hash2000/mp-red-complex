#include "Content/SystemRouter/documents/system_router_tree_document.h"
#include "Content/SystemRouter/documents/system_router_databases_document.h"
#include "Content/SystemRouter/documents/system_router_node_properties_document.h"
#include "Content/SystemRouter/documents/system_router_node_view_document.h"
#include "Content/DatabaseModule/models/database_info.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/models/system_router_script.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_script_dialog.h"
#include "Content/SystemRouter/widgets/system_router_tree_widget.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_glyph.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/ui/main_window.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QStandardItem>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantMap>

namespace {
const QString kSelectedNodeVariable = QStringLiteral("selectedNodeId");
const QString kDatabaseVariable = QStringLiteral("database");
const QString kDatabasesDocumentId = QStringLiteral("system-router-databases");
const QString kDatabasesDocumentType = QStringLiteral("system-router-databases");

bool hasMime(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}
}

struct SystemRouterTreeDocument::Private {
	SystemRouterService* service = nullptr;

	SystemRouterTreeWidget* tree = nullptr;
	QComboBox* databaseCombo = nullptr;
	QToolButton* manageDatabasesButton = nullptr;
	bool updatingVariable = false;
	bool updatingDatabase = false;

	void reloadDatabases();
	void selectComboDatabase(const QString& name);
};

void SystemRouterTreeDocument::Private::reloadDatabases() {
	if (!databaseCombo) {
		return;
	}

	const QSignalBlocker blocker(databaseCombo);
	databaseCombo->clear();

	if (!service || !service->databasesService()) {
		databaseCombo->setEnabled(false);
		return;
	}

	const auto databases = service->availableDatabases();
	databaseCombo->setEnabled(!databases.isEmpty());
	for (const auto& info : databases) {
		const auto title = info.isDefault
			? SystemRouterTreeDocument::tr("%1 (по умолчанию)").arg(info.name)
			: info.name;
		databaseCombo->addItem(title, info.name);
		databaseCombo->setItemData(databaseCombo->count() - 1, info.resolvedPath,
			Qt::ToolTipRole);
	}

	selectComboDatabase(service->database());
}

void SystemRouterTreeDocument::Private::selectComboDatabase(const QString& name) {
	if (!databaseCombo) {
		return;
	}

	const QSignalBlocker blocker(databaseCombo);
	updatingDatabase = true;
	const int index = databaseCombo->findData(name);
	if (index >= 0) {
		databaseCombo->setCurrentIndex(index);
	}
	updatingDatabase = false;
}


SystemRouterTreeDocument::SystemRouterTreeDocument(SystemRouterService* service,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;

	d->tree = new SystemRouterTreeWidget(service, this);

	auto* databaseRow = new QWidget(this);
	databaseRow->setObjectName(QStringLiteral("SystemRouterDatabaseRow"));
	auto* databaseLayout = new QHBoxLayout(databaseRow);
	databaseLayout->setContentsMargins(2, 2, 2, 2);
	databaseLayout->setSpacing(4);

	d->databaseCombo = new QComboBox(databaseRow);
	d->databaseCombo->setObjectName(QStringLiteral("SystemRouterDatabaseCombo"));
	d->databaseCombo->setToolTip(tr("База данных системного маршрутизатора"));
	databaseLayout->addWidget(d->databaseCombo, 1);

	d->manageDatabasesButton = new QToolButton(databaseRow);
	d->manageDatabasesButton->setObjectName(QStringLiteral("SystemRouterManageDatabases"));
	d->manageDatabasesButton->setText(QStringLiteral("🗄"));
	d->manageDatabasesButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	d->manageDatabasesButton->setToolTip(tr("Управление базами маршрутизации"));
	databaseLayout->addWidget(d->manageDatabasesButton);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(databaseRow);
	layout->addWidget(d->tree);

	setGlyph(QStringLiteral("🧭"));
	setTitle(tr("Системный маршрутизатор"));

	connect(d->tree, &LazyTreeWidget::nodeActivated, this, &SystemRouterTreeDocument::nodeActivated);
	connect(d->tree, &LazyTreeWidget::nodeActivated, this, &SystemRouterTreeDocument::onNodeActivated);
	connect(d->tree, &LazyTreeWidget::errorOccurred, this, [this](const QString& message) {
		if (auto* controller = context() ? context()->commandController() : nullptr) {
			controller->printError(message);
		}
		emit errorOccurred(message);
	});
	connect(d->tree, &SystemRouterTreeWidget::propertiesRequested, this,
		&SystemRouterTreeDocument::openNodeProperties);
	connect(d->tree, &SystemRouterTreeWidget::viewRequested, this,
		&SystemRouterTreeDocument::openNodeView);
	connect(d->tree, &LazyTreeWidget::selectionChanged, this,
		[this](const LazyTreeNodePtr& node) {
			d->updatingVariable = true;
			setVariable(kSelectedNodeVariable, node ? node->id() : QVariant());
			d->updatingVariable = false;
			emit propertiesChanged();
		});

	connect(d->databaseCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
		[this](int index) {
			if (d->updatingDatabase || !d->service || !d->databaseCombo) {
				return;
			}

			const auto name = d->databaseCombo->itemData(index).toString();
			if (name.isEmpty() || name == d->service->database()) {
				return;
			}
			if (!d->service->setDatabase(name)) {
				if (auto* controller = context() ? context()->commandController() : nullptr) {
					controller->printError(d->service->lastError());
				}
				d->reloadDatabases();
			}
		});
	connect(d->manageDatabasesButton, &QToolButton::clicked, this,
		&SystemRouterTreeDocument::openDatabasesManager);
	connect(d->service, &SystemRouterService::databaseChanged, this,
		[this](const QString&) {
			d->reloadDatabases();
			d->updatingVariable = true;
			setVariable(kSelectedNodeVariable, QVariant());
			d->updatingVariable = false;
			// Виджет дерева хранит поставщика данных: при смене базы его
			// нужно заменить, иначе запросы уйдут в прежнюю базу.
			d->tree->clearSearch();
			d->tree->setProvider(d->service->dataProvider());
			if (auto* controller = context() ? context()->commandController() : nullptr) {
				setVariable(kDatabaseVariable, d->service->database());
			}
			emit propertiesChanged();
		});
	connect(d->service, &SystemRouterService::errorOccurred, this,
		[this](const QString& message) {
			if (auto* controller = context() ? context()->commandController() : nullptr) {
				controller->printError(message);
			}
		});
	if (auto* databases = d->service->databasesService()) {
		connect(databases, &DatabasesService::databasesChanged, this, [this] {
			const auto active = d->service->database();
			if (active.isEmpty() || !d->service->databasesService()->database(active)) {
				// Активную базу удалили: переключаемся на первую доступную
				// (база по умолчанию всегда есть).
				const auto available = d->service->availableDatabases();
				if (!available.isEmpty()) {
					d->service->setDatabase(available.first().name);
				}
			}
			d->reloadDatabases();
		});
	}

	d->reloadDatabases();
}

SystemRouterTreeDocument::~SystemRouterTreeDocument() = default;

LazyTreeWidget* SystemRouterTreeDocument::tree() const {
	return d->tree;
}

void SystemRouterTreeDocument::openNodeProperties(const LazyTreeNodePtr& node) {
	if (!d->service || !node) {
		return;
	}

	const auto nodeId = node->id();
	if (!nodeId.isValid() || nodeId.isNull()) {
		return;
	}

	auto* service = d->service;

	openNodeDocument(node,
		QStringLiteral("system-router-node-%1").arg(nodeId.toString()),
		tr("Параметры: %1").arg(node->name()),
		QStringLiteral("🛠"),
		QStringLiteral("system-router-node-properties"),
		[service, nodeId]() {
			return new SystemRouterNodePropertiesDocument(service, nodeId);
		});
}

void SystemRouterTreeDocument::openNodeView(const LazyTreeNodePtr& node) {
	if (!d->service || !node) {
		return;
	}

	const auto nodeId = node->id();
	if (!nodeId.isValid() || nodeId.isNull()) {
		return;
	}

	auto* service = d->service;

	openNodeDocument(node,
		QStringLiteral("system-router-node-view-%1").arg(nodeId.toString()),
		tr("Просмотр: %1").arg(node->name()),
		QStringLiteral("🔍"),
		QStringLiteral("system-router-node-view"),
		[service, nodeId]() {
			return new SystemRouterNodeViewDocument(service, nodeId);
		});
}

void SystemRouterTreeDocument::openDatabasesManager() {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	auto* window = controller ? controller->mainWindow() : nullptr;
	if (!window) {
		const auto message = tr("Не удалось открыть управление базами: окно приложения недоступно");
		if (controller) {
			controller->printError(message);
		}
		emit errorOccurred(message);
		return;
	}

	auto* databases = d->service ? d->service->databasesService() : nullptr;
	if (!databases) {
		const auto message = tr("Не удалось открыть управление базами: сервис баз данных недоступен");
		if (controller) {
			controller->printError(message);
		}
		emit errorOccurred(message);
		return;
	}

	auto* document = window->createWidget(kDatabasesDocumentId, MainWindow::WidgetKind::Document,
		tr("Управление базами маршрутизации"), QStringLiteral("🗄"),
		[databases]() { return new SystemRouterDatabasesDocument(databases); },
		tr("Создание, копирование и удаление баз типа system_router"),
		kDatabasesDocumentType, context);

	if (!document) {
		const auto message = tr("Не удалось открыть документ управления базами маршрутизации");
		if (controller) {
			controller->printError(message);
		}
		emit errorOccurred(message);
	}
}

void SystemRouterTreeDocument::openNodeDocument(const LazyTreeNodePtr& node,
	const QString& documentId, const QString& title, const QString& glyph,
	const QString& type, const std::function<QWidget*()>& factory) {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	auto* window = controller ? controller->mainWindow() : nullptr;
	if (!window) {
		const auto message = tr("Не удалось открыть документ узла «%1»: окно приложения недоступно")
			.arg(node->name());
		if (controller) {
			controller->printError(message);
		}
		emit errorOccurred(message);
		return;
	}

	const QVariantMap variables = {
		{ QStringLiteral("nodeId"), node->id() },
		{ QStringLiteral("nodeName"), node->name() }
	};

	auto* document = window->createWidget(documentId, MainWindow::WidgetKind::Document,
		title, glyph, factory, tr("Узел системного маршрутизатора"), type, context,
		variables);

	if (!document) {
		const auto message = tr("Не удалось открыть документ узла «%1»").arg(node->name());
		if (controller) {
			controller->printError(message);
		}
		emit errorOccurred(message);
	}
}

bool SystemRouterTreeDocument::hasDisplayedParameters(const LazyTreeNodePtr& node) const {
	if (!node) {
		return false;
	}

	const auto names = node->properties().keys();
	for (const auto& name : names) {
		// Глиф — оформление узла, а не его параметр.
		if (LazyTreeNodeGlyph::isProperty(name)) {
			continue;
		}

		if (PropertyMime::isHidden(node->propertyMimeTypes(name))) {
			continue;
		}

		return true;
	}

	return false;
}

void SystemRouterTreeDocument::onNodeActivated(const LazyTreeNodePtr& node) {
	if (!node) {
		return;
	}

	// Привязанные команды: диалог предлагает запустить скрипт или посмотреть
	// параметры узла. Диалог показывается и для одной команды.
	// Контекст нужен для переменных-источников (application/x-mp-context-variable-source):
	// например, имя контекста активного документа подставляется при выполнении.
	const auto previews = SystemRouterScript::forNode(node, context());
	if (!previews.isEmpty()) {
		SystemRouterScriptDialog dialog(previews, this);
		const int result = dialog.exec();
		if (result == SystemRouterScriptDialog::ViewResult) {
			openNodeView(node);
			return;
		}
		if (result == QDialog::Accepted) {
			executePreview(node, dialog.selectedPreview());
		}
		return;
	}

	// Узел с параметрами: активация открывает документ просмотра.
	if (hasDisplayedParameters(node)) {
		openNodeView(node);
		return;
	}

	// Без команд и параметров узел ведёт себя как обычный элемент дерева:
	// двойной щелчок разворачивает/сворачивает его.
	toggleNodeExpansion(node);
}

void SystemRouterTreeDocument::toggleNodeExpansion(const LazyTreeNodePtr& node) {
	if (!d->tree || !node) {
		return;
	}

	auto* view = d->tree->treeView();
	if (!view) {
		return;
	}

	auto* item = view->findNode(node->id());
	if (!item || item->rowCount() == 0) {
		return;
	}

	const QModelIndex index = item->index();
	view->setExpanded(index, !view->isExpanded(index));
}

void SystemRouterTreeDocument::executePreview(const LazyTreeNodePtr& node,
	const SystemRouterScriptPreview& preview) {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		emit errorOccurred(tr("Не удалось выполнить скрипт: контроллер команд недоступен"));
		return;
	}

	if (!preview.error.isEmpty()) {
		controller->printError(preview.error);
		return;
	}

	auto* processor = controller->commandProcessor();
	if (!processor) {
		controller->printError(tr("Процессор команд недоступен"));
		return;
	}

	// Параметры с application/x-mp-context-variable передаются в контекст
	// команды как переменные, а не подставляются в текст скрипта.
	auto executionContext = context->createScopedContext(
		QStringLiteral("system-router-command-%1")
			.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
	if (node) {
		const auto properties = node->properties();
		for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
			const auto mimeTypes = node->propertyMimeTypes(it.key());
			if (!hasMime(mimeTypes, SystemRouterMime::kContextVariable)) {
				continue;
			}

			executionContext->setVariable(it.key(), it.value());
			executionContext->setVariableMimeTypes(it.key(), mimeTypes);
		}
	}

	if (!preview.missingParameters.isEmpty()) {
		controller->printWarning(tr("Не найдены параметры: %1")
			.arg(preview.missingParameters.join(QStringLiteral(", "))));
	}

	if (!processor->execute(preview.renderedScript, executionContext)) {
		controller->printError(tr("Не удалось выполнить скрипт «%1»")
			.arg(preview.propertyName));
	}
}

void SystemRouterTreeDocument::refresh() {
	if (d->tree) {
		d->reloadDatabases();
		d->tree->refreshAll();
	}
}

bool SystemRouterTreeDocument::save() {
	// Все операции дерева сохраняются сразу при завершении редактирования.
	return true;
}

QWidget* SystemRouterTreeDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = DocumentWidget::createPropertiesEditor(parent);
	auto* form = qobject_cast<QFormLayout*>(editor->layout());
	if (!form) {
		return editor;
	}

	auto* nodeLabel = new QLabel(this);
	nodeLabel->setObjectName(QStringLiteral("SystemRouterSelectedNode"));
	nodeLabel->setText(hasVariable(kSelectedNodeVariable)
		? variable(kSelectedNodeVariable).toString()
		: tr("не выбран"));

	auto* databaseLabel = new QLabel(this);
	databaseLabel->setObjectName(QStringLiteral("SystemRouterDatabaseValue"));
	databaseLabel->setText(d->service && !d->service->database().isEmpty()
		? d->service->database()
		: tr("не задана"));

	form->addRow(tr("База:"), databaseLabel);
	form->addRow(tr("Узел:"), nodeLabel);
	return editor;
}

void SystemRouterTreeDocument::onContextAttached() {
	if (d->service) {
		d->reloadDatabases();
	}

	if (d->tree && hasVariable(kSelectedNodeVariable)) {
		const auto id = variable(kSelectedNodeVariable);
		if (id.isValid() && !id.isNull()) {
			d->tree->treeView()->expandAndSelectNode(id);
		}
	}

	if (!d->service || !d->databaseCombo) {
		return;
	}

	const auto databaseName = hasVariable(kDatabaseVariable)
		? variable(kDatabaseVariable).toString()
		: QString();
	if (!databaseName.isEmpty() && databaseName != d->service->database()) {
		if (d->service->setDatabase(databaseName)) {
			d->selectComboDatabase(databaseName);
		}
		else {
			d->selectComboDatabase(d->service->database());
		}
	}

	const auto active = d->service->database();
	if (!active.isEmpty()) {
		setVariable(kDatabaseVariable, active);
	}
}

void SystemRouterTreeDocument::onContextVariableChanged(const QString& name, const QVariant& value) {
	if (name == kDatabaseVariable && d->service && d->databaseCombo) {
		const auto databaseName = value.toString();
		if (databaseName.isEmpty() || databaseName == d->service->database()) {
			return;
		}

		if (!d->service->setDatabase(databaseName)) {
			if (auto* controller = context() ? context()->commandController() : nullptr) {
				controller->printError(d->service->lastError());
			}
			d->selectComboDatabase(d->service->database());
		}
		return;
	}

	if (name != kSelectedNodeVariable || !d->tree || d->updatingVariable) {
		return;
	}

	if (value.isValid() && !value.isNull()) {
		d->tree->treeView()->expandAndSelectNode(value);
	}
}
