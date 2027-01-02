#include "Content/SystemRouter/widgets/system_router_save_node_dialog.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_node_view_widget.h"
#include "Content/SystemRouter/widgets/system_router_tree_widget.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVariantMap>

namespace {

/// Имя параметра узла с командой восстановления виджета.
const QString kCommandProperty = QStringLiteral("command");

/// Имена, занятые параметрами команды `documents action=create`: сохранять
/// их как переменные документа нельзя — они подменят саму команду. `glyph`
/// настраивается отдельным полем («Глиф узла»), поэтому в списке переменных
/// его нет; `title` остаётся обычной переменной и приходит в документ из узла.
bool isReservedName(const QString& name) {
	static const QSet<QString> reserved = {
		QStringLiteral("action"), QStringLiteral("target"), QStringLiteral("id"),
		QStringLiteral("name"), QStringLiteral("tooltip"),
		QStringLiteral("glyph")
	};
	return reserved.contains(name);
}

/// Текстовое представление значения переменной для списка.
/// Значение в списке всегда одной строкой: переносы строк из текста (например,
/// JSON в body) иначе растягивают строку и через uniformRowHeights делают
/// высокими все строки таблицы. Полный текст остаётся в подсказке.
QString singleLineText(QString text) {
	text.replace(QLatin1Char('\r'), QLatin1Char(' '));
	text.replace(QLatin1Char('\n'), QLatin1Char(' '));
	return text;
}

QString variableText(const QVariant& value) {
	if (!value.isValid()) {
		return QStringLiteral("—");
	}

	const auto type = value.metaType().id();
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		return QString::fromUtf8(QJsonDocument::fromVariant(value)
			.toJson(QJsonDocument::Compact));
	}

	if (type == QMetaType::QStringList) {
		return value.toStringList().join(QStringLiteral(", "));
	}

	const auto text = value.toString();
	if (!text.isEmpty()) {
		return singleLineText(text);
	}

	const auto* typeName = value.typeName();
	return typeName && *typeName
		? QStringLiteral("(%1)").arg(QString::fromLatin1(typeName))
		: QString();
}

/// Mime-типы параметра узла: значение должно храниться текстом, поэтому
/// структуры получают application/json. Признак переменной контекста
/// добавляется только параметрам восстановления (их объявляет метаданные
/// типа документа): по нему `SystemRouterScript` передаёт параметр в контекст
/// выполнения. Остальные сохранённые значения остаются обычными параметрами.
QStringList nodeMimeTypes(const QVariant& value, const QStringList& contextMimeTypes,
	bool restore) {
	QStringList result = PropertyMime::valueMimeTypes(contextMimeTypes, {
		QString::fromLatin1(PropertyMimeType::kCommand),
		QString::fromLatin1(PropertyMimeType::kCommandParameter),
		QString::fromLatin1(PropertyMimeType::kContextVariableSource)
	});
	if (result.isEmpty()) {
		result = LazyTreeNodeClipboard::inferredMimeTypes(value);
	}

	const auto type = value.metaType().id();
	const bool structured = type == QMetaType::QVariantMap
		|| type == QMetaType::QVariantList
		|| type == QMetaType::QJsonDocument
		|| type == QMetaType::QJsonObject
		|| type == QMetaType::QJsonArray;
	const QString json = QString::fromLatin1(PropertyMimeType::kJson);
	if (structured && !result.contains(json, Qt::CaseInsensitive)) {
		result.prepend(json);
	}

	const QString contextVariable =
		QString::fromLatin1(PropertyMimeType::kContextVariable);
	if (restore && !result.contains(contextVariable, Qt::CaseInsensitive)) {
		result.append(contextVariable);
	}

	return result;
}

} // namespace

class SystemRouterSaveNodeDialog::Private {
public:
	explicit Private(SystemRouterSaveNodeDialog* parent)
		: q(parent) {
	}

	SystemRouterSaveNodeDialog* q;
	SystemRouterService* service = nullptr;
	std::shared_ptr<CommandContext> documentContext;

	QComboBox* databaseCombo = nullptr;
	SystemRouterTreeWidget* tree = nullptr;
	QLineEdit* glyphEdit = nullptr;
	QLabel* glyphPreview = nullptr;
	QLabel* variablesHint = nullptr;
	QTreeWidget* variables = nullptr;
	SystemRouterNodeViewWidget* nodeView = nullptr;
	QLabel* status = nullptr;
	QPushButton* saveButton = nullptr;

	/// Переменные, которые метаданные типа документа объявили параметрами
	/// восстановления: в списке отмечены по умолчанию и получают признак
	/// контекстной переменной.
	QStringList restoreVariables;

	bool confirmOverwrite = true;
	bool updatingDatabase = false;
	QVariant savedNodeId;
	QString savedNodeName;

	void setupUi();
	void reloadDatabases();
	void buildVariables();
	void updateSelection(const TreeNodePtr& node);
	void updateSaveState();
	void updateGlyphEdit();
	void updateGlyphPreview();
	void setStatus(const QString& message, bool error);
	QString targetClass() const;
	/// Вид дерева, в котором сейчас работает пользователь (обычный или поиск).
	LazyTreeView* activeView() const;
};

void SystemRouterSaveNodeDialog::Private::setupUi() {
	auto* layout = new QVBoxLayout(q);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	auto* splitter = new QSplitter(Qt::Horizontal, q);
	splitter->setObjectName(QStringLiteral("SystemRouterSaveNodeSplitter"));

	// Слева: база и дерево узлов.
	auto* treePanel = new QWidget(splitter);
	auto* treeLayout = new QVBoxLayout(treePanel);
	treeLayout->setContentsMargins(0, 0, 0, 0);
	treeLayout->setSpacing(4);

	databaseCombo = new QComboBox(treePanel);
	databaseCombo->setObjectName(QStringLiteral("SystemRouterSaveNodeDatabaseCombo"));
	databaseCombo->setToolTip(SystemRouterSaveNodeDialog::tr(
		"База данных системного маршрутизатора"));
	treeLayout->addWidget(databaseCombo);

	tree = new SystemRouterTreeWidget(service, treePanel);
	tree->setObjectName(QStringLiteral("SystemRouterSaveNodeTree"));
	treeLayout->addWidget(tree, 1);

	// Справа сверху — глиф узла, ниже — параметры для сохранения и текущие
	// параметры выбранного узла.
	auto* rightPanel = new QWidget(splitter);
	auto* rightLayout = new QVBoxLayout(rightPanel);
	rightLayout->setContentsMargins(0, 0, 0, 0);
	rightLayout->setSpacing(6);

	auto* glyphGroup = new QGroupBox(SystemRouterSaveNodeDialog::tr("Глиф узла"),
		rightPanel);
	auto* glyphLayout = new QVBoxLayout(glyphGroup);
	glyphLayout->setContentsMargins(6, 4, 6, 4);
	glyphLayout->setSpacing(2);

	auto* glyphRow = new QHBoxLayout;
	glyphEdit = new QLineEdit(glyphGroup);
	glyphEdit->setObjectName(QStringLiteral("SystemRouterSaveNodeGlyphEdit"));
	glyphEdit->setMaxLength(8);
	glyphEdit->setPlaceholderText(SystemRouterSaveNodeDialog::tr("по умолчанию: %1")
		.arg(TreeNodeGlyph::defaultGlyph()));
	glyphEdit->setToolTip(SystemRouterSaveNodeDialog::tr(
		"Символ перед именем узла в дереве. Он же восстанавливается как значок "
		"документа; пустое поле — глиф по умолчанию."));
	glyphPreview = new QLabel(glyphGroup);
	glyphPreview->setObjectName(QStringLiteral("SystemRouterSaveNodeGlyphPreview"));
	glyphPreview->setAlignment(Qt::AlignCenter);
	glyphPreview->setMinimumWidth(32);
	glyphPreview->setTextInteractionFlags(Qt::TextSelectableByMouse);
	QFont previewFont = glyphPreview->font();
	previewFont.setPointSize(previewFont.pointSize() + 4);
	glyphPreview->setFont(previewFont);
	glyphRow->addWidget(glyphEdit, 1);
	glyphRow->addWidget(glyphPreview);
	glyphLayout->addLayout(glyphRow);

	auto* glyphHint = new QLabel(SystemRouterSaveNodeDialog::tr(
		"Пустое поле — значок по умолчанию."), glyphGroup);
	glyphHint->setWordWrap(true);
	glyphLayout->addWidget(glyphHint);
	rightLayout->addWidget(glyphGroup);

	auto* variablesGroup = new QGroupBox(SystemRouterSaveNodeDialog::tr(
		"Параметры для сохранения"), rightPanel);
	auto* variablesLayout = new QVBoxLayout(variablesGroup);
	variablesLayout->setContentsMargins(6, 4, 6, 4);
	variablesLayout->setSpacing(4);

	variablesHint = new QLabel(SystemRouterSaveNodeDialog::tr(
		"Отмечены параметры, нужные для восстановления документа; остальные "
		"можно сохранить вручную."), variablesGroup);
	variablesHint->setObjectName(QStringLiteral("SystemRouterSaveNodeVariablesHint"));
	variablesHint->setWordWrap(true);
	variablesLayout->addWidget(variablesHint);

	variables = new QTreeWidget(variablesGroup);
	variables->setObjectName(QStringLiteral("SystemRouterSaveNodeVariables"));
	variables->setColumnCount(5);
	variables->setHeaderLabels({
		SystemRouterSaveNodeDialog::tr("переменная"),
		SystemRouterSaveNodeDialog::tr("значение"),
		SystemRouterSaveNodeDialog::tr("mime"),
		SystemRouterSaveNodeDialog::tr("происхождение"),
		SystemRouterSaveNodeDialog::tr("восстановление")
	});
	variables->setRootIsDecorated(false);
	variables->setAlternatingRowColors(true);
	// Строка списка всегда одной высоты: длинные значения не переносятся,
	// обрезаются по ширине колонки, полный текст виден в стандартной
	// подсказке Qt для обрезанного текста.
	variables->setWordWrap(false);
	variables->setTextElideMode(Qt::ElideRight);
	variables->setUniformRowHeights(true);
	variables->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	variables->header()->setSectionResizeMode(1, QHeaderView::Stretch);
	variables->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	variables->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	variables->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
	variablesLayout->addWidget(variables, 1);
	rightLayout->addWidget(variablesGroup, 2);

	auto* nodeGroup = new QGroupBox(SystemRouterSaveNodeDialog::tr(
		"Параметры выбранного узла"), rightPanel);
	auto* nodeLayout = new QVBoxLayout(nodeGroup);
	nodeLayout->setContentsMargins(4, 4, 4, 4);
	nodeView = new SystemRouterNodeViewWidget(service, nodeGroup);
	nodeView->setObjectName(QStringLiteral("SystemRouterSaveNodeParameters"));
	nodeLayout->addWidget(nodeView, 1);
	rightLayout->addWidget(nodeGroup, 1);

	splitter->addWidget(treePanel);
	splitter->addWidget(rightPanel);
	splitter->setStretchFactor(0, 3);
	splitter->setStretchFactor(1, 2);
	layout->addWidget(splitter, 1);

	status = new QLabel(q);
	status->setObjectName(QStringLiteral("SystemRouterSaveNodeStatus"));
	status->setWordWrap(true);
	layout->addWidget(status);

	auto* buttons = new QDialogButtonBox(q);
	saveButton = buttons->addButton(SystemRouterSaveNodeDialog::tr("Сохранить"),
		QDialogButtonBox::AcceptRole);
	saveButton->setObjectName(QStringLiteral("SystemRouterSaveNodeSave"));
	buttons->addButton(SystemRouterSaveNodeDialog::tr("Отмена"),
		QDialogButtonBox::RejectRole);
	layout->addWidget(buttons);

	QObject::connect(saveButton, &QPushButton::clicked, q, [this] {
		q->save();
	});
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);

	q->setWindowTitle(SystemRouterSaveNodeDialog::tr(
		"Сохранить состояние документа в узел"));
	q->resize(940, 680);

	QObject::connect(tree, &LazyTreeWidget::selectionChanged, q,
		[this](const TreeNodePtr& node) {
			updateSelection(node);
		});
	// Новый узел сохраняется в базу после ввода имени: до этого он временный
	// и глиф/сохранение для него недоступны.
	QObject::connect(tree, &LazyTreeWidget::nodeAdded, q,
		[this](const TreeNodePtr&) {
			updateGlyphEdit();
			updateSaveState();
		});
	QObject::connect(glyphEdit, &QLineEdit::textChanged, q,
		[this](const QString&) {
			updateGlyphPreview();
		});
	QObject::connect(tree, &LazyTreeWidget::errorOccurred, q,
		[this](const QString& message) {
			setStatus(message, true);
		});
	QObject::connect(databaseCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
		q, [this](int index) {
			if (updatingDatabase || !service || !databaseCombo) {
				return;
			}

			const auto name = databaseCombo->itemData(index).toString();
			if (name.isEmpty() || name == service->database()) {
				return;
			}
			if (!service->setDatabase(name)) {
				setStatus(service->lastError(), true);
				reloadDatabases();
			}
		});

	if (service) {
		QObject::connect(service, &SystemRouterService::databaseChanged, q,
			[this](const QString&) {
				// Виджет дерева хранит поставщика данных: при смене базы его
				// нужно заменить, иначе запросы уйдут в прежнюю базу.
				tree->clearSearch();
				tree->setProvider(service->dataProvider());
				nodeView->setNodeId(QVariant());
				updateGlyphEdit();
				updateSaveState();
				reloadDatabases();
			});
		QObject::connect(service, &SystemRouterService::errorOccurred, q,
			[this](const QString& message) {
				setStatus(message, true);
			});
	}

	reloadDatabases();

	// Параметры восстановления объявляет метаданные типа документа: у
	// fetch-api это только параметры запроса, у редактора — путь/данные.
	if (documentContext) {
		const auto* controller = DocumentsUiController::from(documentContext);
		const auto* registry = controller ? controller->widgets() : nullptr;
		const auto* metadata = registry
			? registry->documentMetadata(targetClass())
			: nullptr;
		if (metadata) {
			restoreVariables = metadata->restoreVariables();
		}
	}

	if (variablesHint) {
		variablesHint->setText(restoreVariables.isEmpty()
			? SystemRouterSaveNodeDialog::tr(
				"Для этого типа не объявлены параметры восстановления: отметьте "
				"нужные вручную.")
			: SystemRouterSaveNodeDialog::tr(
				"Отмечены параметры, нужные для восстановления документа; "
				"остальные можно сохранить вручную."));
	}

	buildVariables();
	updateGlyphEdit();
	updateSaveState();
	setStatus(SystemRouterSaveNodeDialog::tr(
		"Выберите узел в дереве или создайте новый кнопкой «+», укажите глиф, "
		"отметьте переменные и нажмите «Сохранить»."), false);
}

void SystemRouterSaveNodeDialog::Private::reloadDatabases() {
	if (!databaseCombo) {
		return;
	}

	const QSignalBlocker blocker(databaseCombo);
	updatingDatabase = true;
	databaseCombo->clear();

	if (!service || !service->databasesService()) {
		databaseCombo->setEnabled(false);
		updatingDatabase = false;
		return;
	}

	const auto databases = service->availableDatabases();
	databaseCombo->setEnabled(!databases.isEmpty());
	for (const auto& info : databases) {
		const auto title = info.isDefault
			? SystemRouterSaveNodeDialog::tr("%1 (по умолчанию)").arg(info.name)
			: info.name;
		databaseCombo->addItem(title, info.name);
		databaseCombo->setItemData(databaseCombo->count() - 1, info.resolvedPath,
			Qt::ToolTipRole);
	}

	const int index = databaseCombo->findData(service->database());
	if (index >= 0) {
		databaseCombo->setCurrentIndex(index);
	}
	updatingDatabase = false;
}

void SystemRouterSaveNodeDialog::Private::buildVariables() {
	if (!variables) {
		return;
	}

	variables->clear();
	if (!documentContext) {
		return;
	}

	QSet<QString> seen;
	const auto addVariable = [this, &seen](const QString& name, bool own) {
		if (isReservedName(name) || seen.contains(name)) {
			return;
		}
		seen.insert(name);

		const auto value = documentContext->variable(name);
		const bool restore = restoreVariables.contains(name);
		auto* item = new QTreeWidgetItem(variables);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		// По умолчанию отмечены только параметры восстановления из метаданных
		// типа документа; остальные значения можно сохранить вручную.
		item->setCheckState(0, restore ? Qt::Checked : Qt::Unchecked);
		item->setText(0, name);
		item->setText(1, variableText(value));
		item->setText(2, documentContext->variableMimeType(name));
		item->setText(3, own
			? SystemRouterSaveNodeDialog::tr("собственная")
			: SystemRouterSaveNodeDialog::tr("унаследованная"));
		item->setText(4, restore ? QStringLiteral("✓") : QString());
		if (restore) {
			item->setToolTip(4, SystemRouterSaveNodeDialog::tr(
				"Параметр восстановления: сохраняется с признаком контекстной "
				"переменной, и документ получает его при запуске узла"));
		}
		item->setData(0, Qt::UserRole, name);
		// В подсказке — исходное значение с переносами, в строке — одна строка.
		const auto tooltip = value.toString();
		item->setToolTip(1, tooltip.isEmpty() ? item->text(1) : tooltip);
	};

	// Сначала собственные переменные (отмечены), затем унаследованные.
	const auto own = documentContext->ownVariables();
	for (auto it = own.cbegin(); it != own.cend(); it++) {
		addVariable(it.key(), true);
	}

	const auto visible = documentContext->variables();
	for (auto it = visible.cbegin(); it != visible.cend(); it++) {
		addVariable(it.key(), false);
	}
}

void SystemRouterSaveNodeDialog::Private::updateSelection(const TreeNodePtr& node) {
	if (nodeView) {
		nodeView->setNodeId(node ? node->id() : QVariant());
	}
	updateGlyphEdit();
	updateSaveState();

	if (node) {
		setStatus(SystemRouterSaveNodeDialog::tr("Выбран узел «%1»").arg(node->name()),
			false);
	}
}

void SystemRouterSaveNodeDialog::Private::updateGlyphEdit() {
	if (!glyphEdit) {
		return;
	}

	const QSignalBlocker blocker(glyphEdit);
	const auto* view = activeView();
	const auto node = view ? view->selectedNode() : nullptr;
	// Временный узел (имя ещё редактируется) в базе не существует.
	const bool ready = node && node->id().isValid();
	glyphEdit->setEnabled(ready);
	if (!ready) {
		glyphEdit->clear();
		updateGlyphPreview();
		return;
	}

	auto glyph = TreeNodeGlyph::assigned(node);
	if (glyph.isEmpty() && documentContext) {
		// Новому узлу предлагаем значок документа: он сохранится в узле и
		// восстановится при запуске.
		glyph = documentContext->variable(QStringLiteral("glyph"))
			.toString().trimmed();
	}

	glyphEdit->setText(glyph);
	updateGlyphPreview();
}

void SystemRouterSaveNodeDialog::Private::updateGlyphPreview() {
	if (!glyphPreview) {
		return;
	}

	auto glyph = glyphEdit ? glyphEdit->text().trimmed() : QString();
	if (glyph.isEmpty()) {
		glyph = TreeNodeGlyph::defaultGlyph();
	}

	glyphPreview->setText(glyph);
}

void SystemRouterSaveNodeDialog::Private::updateSaveState() {
	if (!saveButton) {
		return;
	}

	const auto* view = activeView();
	const auto node = view ? view->selectedNode() : nullptr;
	saveButton->setEnabled(node && node->id().isValid());
}

LazyTreeView* SystemRouterSaveNodeDialog::Private::activeView() const {
	if (!tree) {
		return nullptr;
	}

	return tree->isSearchMode() ? tree->searchView() : tree->treeView();
}

void SystemRouterSaveNodeDialog::Private::setStatus(const QString& message, bool error) {
	if (!status) {
		return;
	}

	status->setText(message);
	status->setStyleSheet(error ? QStringLiteral("color: #e06c75;")
		: QString());
}

QString SystemRouterSaveNodeDialog::Private::targetClass() const {
	if (!documentContext) {
		return {};
	}

	// Класс виджета — из состояния вкладки; xtype — запасной вариант.
	QString target = documentContext->variable(QStringLiteral("class.name"))
		.toString().trimmed();
	if (target.isEmpty()) {
		target = documentContext->variable(QStringLiteral("xtype"))
			.toString().trimmed();
	}

	return target;
}

SystemRouterSaveNodeDialog::SystemRouterSaveNodeDialog(SystemRouterService* service,
	const std::shared_ptr<CommandContext>& documentContext, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	d->documentContext = documentContext;
	setModal(true);
	d->setupUi();
}

SystemRouterSaveNodeDialog::~SystemRouterSaveNodeDialog() = default;

void SystemRouterSaveNodeDialog::setConfirmOverwrite(bool confirm) {
	d->confirmOverwrite = confirm;
}

bool SystemRouterSaveNodeDialog::confirmOverwrite() const {
	return d->confirmOverwrite;
}

QVariant SystemRouterSaveNodeDialog::savedNodeId() const {
	return d->savedNodeId;
}

QString SystemRouterSaveNodeDialog::savedNodeName() const {
	return d->savedNodeName;
}

bool SystemRouterSaveNodeDialog::save() {
	if (!d->service || !d->tree || !d->documentContext) {
		d->setStatus(tr("Сохранение недоступно: нет сервиса или контекста документа"),
			true);
		return false;
	}

	auto* view = d->activeView();
	const auto node = view ? view->selectedNode() : nullptr;
	if (!node) {
		d->setStatus(tr("Выберите узел, в который нужно сохранить состояние"), true);
		return false;
	}
	if (!node->id().isValid()) {
		d->setStatus(tr("Сначала завершите создание узла: введите имя и нажмите "
			"Enter"), true);
		return false;
	}

	const QString target = d->targetClass();
	if (target.isEmpty()) {
		d->setStatus(tr("Не удалось определить класс документа: в контексте нет "
			"переменных class.name/xtype"), true);
		return false;
	}

	if (d->confirmOverwrite && !node->properties().isEmpty()) {
		const auto answer = QMessageBox::question(this, tr("Сохранение узла"),
			tr("Узел «%1» уже содержит параметры. Заменить их состоянием документа?")
				.arg(node->name()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		if (answer != QMessageBox::Yes) {
			return false;
		}
	}

	// Параметры узла заменяются целиком: узел описывает состояние виджета.
	const auto existing = node->properties();
	for (auto it = existing.cbegin(); it != existing.cend(); it++) {
		node->removeProperty(it.key());
	}

	int saved = 0;
	for (int i = 0; i < d->variables->topLevelItemCount(); i++) {
		auto* item = d->variables->topLevelItem(i);
		if (item->checkState(0) != Qt::Checked) {
			continue;
		}

		const auto name = item->data(0, Qt::UserRole).toString();
		if (name.isEmpty() || isReservedName(name)) {
			continue;
		}

		const auto value = d->documentContext->variable(name);
		node->setProperty(name, value);
		node->setPropertyMimeTypes(name, nodeMimeTypes(value,
			d->documentContext->variableMimeTypes(name),
			d->restoreVariables.contains(name)));
		saved++;
	}

	// Глиф узла задаётся отдельным полем: он же становится значком документа
	// при запуске узла, поэтому получает признак переменной контекста.
	const auto glyph = d->glyphEdit ? d->glyphEdit->text().trimmed() : QString();
	const auto glyphProperty = TreeNodeGlyph::propertyName();
	if (glyph.isEmpty()) {
		node->removeProperty(glyphProperty);
	}
	else {
		node->setProperty(glyphProperty, glyph);
		node->setPropertyMimeTypes(glyphProperty, {
			QString::fromLatin1(PropertyMimeType::kText),
			QString::fromLatin1(PropertyMimeType::kContextVariable)
		});
	}

	// Команда узла открывает виджет заново с сохранёнными параметрами.
	node->setProperty(kCommandProperty,
		QStringLiteral("documents action=create, target=%1").arg(target));
	node->setPropertyMimeTypes(kCommandProperty,
		{ QString::fromLatin1(SystemRouterMime::kCommand) });

	if (!d->tree->updateNode(node->id(), node)) {
		d->setStatus(tr("Не удалось сохранить узел «%1»").arg(node->name()), true);
		return false;
	}

	if (d->nodeView) {
		d->nodeView->refresh();
	}

	d->savedNodeId = node->id();
	d->savedNodeName = node->name();
	d->setStatus(tr("Сохранено: узел «%1», переменных — %2")
		.arg(node->name()).arg(saved), false);
	accept();
	return true;
}
