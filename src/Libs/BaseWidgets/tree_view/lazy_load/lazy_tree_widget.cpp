#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_widget.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/i_lazy_tree_data_provider.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/i_lazy_tree_node.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_highlight_delegate.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_role.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QSet>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardItem>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

class LazyTreeWidget::Private {
public:
	explicit Private(LazyTreeWidget* parent)
		: q(parent) {
	}

	LazyTreeWidget* q;
	ILazyNodesDataProvider* provider = nullptr;

	QLineEdit* searchLineEdit = nullptr;
	QTimer* searchTimer = nullptr;

	QToolButton* btnAdd = nullptr;
	QToolButton* btnDelete = nullptr;
	QToolButton* btnEdit = nullptr;
	QToolButton* btnRefresh = nullptr;
	QToolButton* btnBack = nullptr;

	QStackedWidget* stackedViews = nullptr;
	LazyTreeView* normalTreeView = nullptr;
	LazyTreeView* searchTreeView = nullptr;

	HighlightDelegate* normalDelegate = nullptr;
	HighlightDelegate* searchDelegate = nullptr;

	bool isSearchMode = false;
	bool confirmDelete = true;
	bool confirmOverwrite = true;

	void setupUi();
	void setupConnections();
	void loadTreeData();
	void loadSearchResults(const QString& searchText);
	void updateActions();
	LazyTreeView* activeView() const;

	/// Перенести параметры узла в копию. Идентификаторы блоков значений не
	/// переносятся: при сохранении копия создаёт собственные блоки.
	void copyProperties(const LazyTreeNodePtr& source, const LazyTreeNodePtr& target) const;

	/// Добавить (или обновить) параметры узла из JSON буфера обмена.
	void mergeProperties(const LazyTreeNodePtr& node,
		const QMap<QString, LazyTreeNodeClipboard::Property>& properties) const;

	/// Имя, которого нет среди соседей: к исходному имени добавляется «копия».
	QString uniqueName(const QVariant& parentId, const QString& name) const;

	/// Глубокая копия узла (и, при withChildren, всего поддерева) в базе.
	/// Возвращает корень копии с уже присоединёнными потомками.
	LazyTreeNodePtr duplicateSubtree(const LazyTreeNodePtr& source, const QVariant& parentId,
		const QString& name, bool withChildren);

	/// Подготовить узел-родитель к вставке: он должен быть в дереве, а его
	/// дети — загружены (иначе рядом с новым узлом останется заглушка).
	bool preparePasteParent(const QVariant& parentId);

	/// Показать созданный узел в дереве под его родителем (закрытым).
	/// Дети родителя к этому моменту уже загружены preparePasteParent().
	bool insertCreatedNode(const LazyTreeNodePtr& node);

	/// Параметры из буфера обмена: свойства узла-источника и JSON.
	QMap<QString, LazyTreeNodeClipboard::Property> clipboardProperties(
		const LazyTreeNodeClipboard::Item& item) const;
};

LazyTreeWidget::LazyTreeWidget(ILazyNodesDataProvider* provider, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->provider = provider;
	setObjectName(QStringLiteral("LazyTreeWidget"));

	d->normalDelegate = new HighlightDelegate(QString(), this);
	d->searchDelegate = new HighlightDelegate(QString(), this);

	d->setupUi();
	d->setupConnections();
	d->loadTreeData();
	d->updateActions();
}

LazyTreeWidget::~LazyTreeWidget() = default;

ILazyNodesDataProvider* LazyTreeWidget::provider() const {
	return d->provider;
}

void LazyTreeWidget::setProvider(ILazyNodesDataProvider* provider) {
	if (d->provider == provider) {
		return;
	}

	if (d->isSearchMode) {
		d->searchTreeView->setNodes(LazyTreeNodeList());
		onBackToNormalView();
	}

	d->provider = provider;
	d->normalTreeView->setProvider(provider);
	d->searchTreeView->setProvider(provider);
	d->loadTreeData();
	d->updateActions();
}

LazyTreeView* LazyTreeWidget::treeView() const {
	return d->normalTreeView;
}

LazyTreeView* LazyTreeWidget::searchView() const {
	return d->searchTreeView;
}

QLineEdit* LazyTreeWidget::searchLineEdit() const {
	return d->searchLineEdit;
}

bool LazyTreeWidget::isSearchMode() const {
	return d->isSearchMode;
}

void LazyTreeWidget::setConfirmDelete(bool confirm) {
	d->confirmDelete = confirm;
}

bool LazyTreeWidget::confirmDelete() const {
	return d->confirmDelete;
}

void LazyTreeWidget::setConfirmOverwrite(bool confirm) {
	d->confirmOverwrite = confirm;
}

bool LazyTreeWidget::confirmOverwrite() const {
	return d->confirmOverwrite;
}

void LazyTreeWidget::Private::setupUi() {
	auto* mainLayout = new QVBoxLayout(q);
	mainLayout->setContentsMargins(2, 2, 2, 2);
	mainLayout->setSpacing(2);

	searchLineEdit = new QLineEdit(q);
	searchLineEdit->setObjectName(QStringLiteral("LazyTreeSearchEdit"));
	searchLineEdit->setPlaceholderText(LazyTreeWidget::tr("Поиск узлов…"));
	searchLineEdit->setClearButtonEnabled(true);
	mainLayout->addWidget(searchLineEdit);

	auto* toolbarLayout = new QHBoxLayout();
	toolbarLayout->setSpacing(4);

	const auto createButton = [this, toolbarLayout](const QString& objectName, const QString& text,
		const QString& tooltip) {
		auto* button = new QToolButton(q);
		button->setObjectName(objectName);
		button->setText(text);
		button->setToolTip(tooltip);
		button->setToolButtonStyle(Qt::ToolButtonTextOnly);
		toolbarLayout->addWidget(button);
		return button;
	};

	btnAdd = createButton(QStringLiteral("LazyTreeAddButton"), QStringLiteral("+"),
		LazyTreeWidget::tr("Добавить"));
	btnDelete = createButton(QStringLiteral("LazyTreeDeleteButton"), QStringLiteral("⌫"),
		LazyTreeWidget::tr("Удалить"));
	btnEdit = createButton(QStringLiteral("LazyTreeEditButton"), QStringLiteral("✎"),
		LazyTreeWidget::tr("Переименовать"));
	btnRefresh = createButton(QStringLiteral("LazyTreeRefreshButton"), QStringLiteral("🗘"),
		LazyTreeWidget::tr("Обновить"));
	btnBack = createButton(QStringLiteral("LazyTreeBackButton"), QStringLiteral("🔙"),
		LazyTreeWidget::tr("Вернуться к обычному виду"));
	btnBack->hide();

	toolbarLayout->addStretch();
	mainLayout->addLayout(toolbarLayout);

	stackedViews = new QStackedWidget(q);
	normalTreeView = new LazyTreeView(provider, q);
	normalTreeView->setObjectName(QStringLiteral("LazyTreeView"));
	normalTreeView->setItemDelegate(normalDelegate);
	normalTreeView->setHeaderHidden(true);
	normalTreeView->setContextMenuPolicy(Qt::CustomContextMenu);

	searchTreeView = new LazyTreeView(provider, q);
	searchTreeView->setObjectName(QStringLiteral("LazyTreeSearchView"));
	searchTreeView->setItemDelegate(searchDelegate);
	searchTreeView->setHeaderHidden(true);

	stackedViews->addWidget(normalTreeView);
	stackedViews->addWidget(searchTreeView);
	mainLayout->addWidget(stackedViews);

	searchTimer = new QTimer(q);
	searchTimer->setSingleShot(true);
	searchTimer->setInterval(300);
}

void LazyTreeWidget::Private::setupConnections() {
	const auto connectView = [this](LazyTreeView* view) {
		QObject::connect(view, &LazyTreeView::nodeMoved, q, &LazyTreeWidget::nodeMoved);
		QObject::connect(view, &LazyTreeView::nodeRenamed, q, &LazyTreeWidget::nodeRenamed);
		QObject::connect(view, &LazyTreeView::nodeRemoved, q, &LazyTreeWidget::nodeRemoved);
		QObject::connect(view, &LazyTreeView::nodeAdded, q, &LazyTreeWidget::nodeAdded);
		QObject::connect(view, &LazyTreeView::emptyAreaClicked, q, &LazyTreeWidget::emptyAreaClicked);
		QObject::connect(view, &LazyTreeView::nodeActivated, q, &LazyTreeWidget::nodeActivated);
		QObject::connect(view, &LazyTreeView::currentNodeChanged, q, &LazyTreeWidget::selectionChanged);
		QObject::connect(view, &LazyTreeView::currentNodeChanged, q, &LazyTreeWidget::onCurrentNodeChanged);
		QObject::connect(view, &LazyTreeView::errorOccurred, q, &LazyTreeWidget::errorOccurred);
	};

	connectView(normalTreeView);
	connectView(searchTreeView);

	QObject::connect(searchLineEdit, &QLineEdit::textChanged, q, &LazyTreeWidget::onSearchTextChanged);
	QObject::connect(searchLineEdit, &QLineEdit::returnPressed, q, &LazyTreeWidget::onSearchPerform);
	QObject::connect(searchTimer, &QTimer::timeout, q, &LazyTreeWidget::onSearchPerform);
	QObject::connect(btnAdd, &QToolButton::clicked, q, &LazyTreeWidget::onAddNode);
	QObject::connect(btnDelete, &QToolButton::clicked, q, &LazyTreeWidget::onDeleteNode);
	QObject::connect(btnEdit, &QToolButton::clicked, q, &LazyTreeWidget::onEditNode);
	QObject::connect(btnRefresh, &QToolButton::clicked, q, &LazyTreeWidget::onRefreshNode);
	QObject::connect(btnBack, &QToolButton::clicked, q, &LazyTreeWidget::onBackToNormalView);
	QObject::connect(normalTreeView, &QWidget::customContextMenuRequested, q, &LazyTreeWidget::onContextMenu);
}

LazyTreeView* LazyTreeWidget::Private::activeView() const {
	return isSearchMode ? searchTreeView : normalTreeView;
}

void LazyTreeWidget::Private::updateActions() {
	LazyTreeView* view = activeView();
	const bool hasProvider = provider != nullptr;
	const bool hasNode = view && view->selectedNode() != nullptr;

	btnAdd->setEnabled(!isSearchMode && hasProvider);
	btnDelete->setEnabled(hasNode && hasProvider);
	btnEdit->setEnabled(hasNode && hasProvider);
	btnRefresh->setEnabled(hasProvider);
}

void LazyTreeWidget::onSearchTextChanged(const QString& text) {
	if (text.trimmed().isEmpty()) {
		d->searchTimer->stop();
		if (d->isSearchMode) {
			onBackToNormalView();
		}
		return;
	}

	d->searchTimer->start();
}

void LazyTreeWidget::onSearchPerform() {
	d->searchTimer->stop();

	if (!d->provider) {
		return;
	}

	const QString text = d->searchLineEdit->text().trimmed();
	if (text.isEmpty()) {
		onBackToNormalView();
		return;
	}

	d->isSearchMode = true;
	d->loadSearchResults(text);
	d->searchDelegate->setHighlightText(text);
	d->normalDelegate->setHighlightText(text);
	d->btnBack->show();
	d->stackedViews->setCurrentWidget(d->searchTreeView);
	d->updateActions();
}

void LazyTreeWidget::Private::loadSearchResults(const QString& searchText) {
	const auto results = provider->search(searchText);
	searchTreeView->setNodes(results);

	const auto error = provider->lastError();
	if (!error.isEmpty()) {
		emit q->errorOccurred(error);
	}
}

void LazyTreeWidget::onAddNode() {
	if (!d->provider) {
		return;
	}

	if (d->isSearchMode) {
		onBackToNormalView();
	}

	auto* item = d->normalTreeView->itemFromIndex(d->normalTreeView->currentIndex());
	if (d->normalTreeView->isDummyItem(item) || d->normalTreeView->isTemporaryItem(item)) {
		item = nullptr;
	}

	const auto newNode = d->provider->createTreeNode();
	if (!newNode) {
		return;
	}

	d->normalTreeView->addNodeAndStartEdit(item, newNode);
}

void LazyTreeWidget::onDeleteNode() {
	LazyTreeView* view = d->activeView();
	if (!view) {
		return;
	}

	const auto node = view->selectedNode();
	if (!node) {
		return;
	}

	if (d->confirmDelete) {
		const auto answer = QMessageBox::question(this, tr("Удаление"),
			tr("Удалить узел «%1»?").arg(node->name()));
		if (answer != QMessageBox::Yes) {
			return;
		}
	}

	view->removeSelectedNode();

	if (d->isSearchMode) {
		onSearchPerform();
	}

	d->updateActions();
}

void LazyTreeWidget::onEditNode() {
	LazyTreeView* view = d->activeView();
	if (view) {
		view->startEdit(view->currentIndex());
	}
}

void LazyTreeWidget::onBackToNormalView() {
	QVariant selected;
	if (d->isSearchMode) {
		selected = d->searchTreeView->selectedNodeId();
	}

	d->isSearchMode = false;
	d->searchTimer->stop();
	d->btnBack->hide();
	d->stackedViews->setCurrentWidget(d->normalTreeView);
	d->searchDelegate->setHighlightText(QString());
	d->normalDelegate->setHighlightText(QString());

	if (selected.isValid()) {
		d->normalTreeView->expandAndSelectNode(selected);
	}

	d->updateActions();
}

void LazyTreeWidget::onRefreshNode() {
	if (!d->provider) {
		return;
	}

	if (d->isSearchMode) {
		onSearchPerform();
		return;
	}

	const QVariant nodeId = d->normalTreeView->selectedNodeId();
	if (!nodeId.isValid()) {
		refreshAll();
		return;
	}

	const auto children = d->provider->get(nodeId);
	d->normalTreeView->setChildren(nodeId, children);

	const auto error = d->provider->lastError();
	if (!error.isEmpty()) {
		emit errorOccurred(error);
	}
}

void LazyTreeWidget::onContextMenu(const QPoint& pos) {
	auto* item = d->normalTreeView->itemFromIndex(d->normalTreeView->indexAt(pos));
	LazyTreeNodePtr node;
	if (item && !d->normalTreeView->isDummyItem(item)
		&& !d->normalTreeView->isTemporaryItem(item)) {
		d->normalTreeView->setCurrentIndex(item->index());
		node = LazyTreeNodeRole::nodeByItem(item);
	}

	QMenu menu(this);

	QAction* addAction = menu.addAction(tr("+ Добавить"), this, &LazyTreeWidget::onAddNode);
	QAction* deleteAction = menu.addAction(tr("⌫ Удалить"), this, &LazyTreeWidget::onDeleteNode);
	QAction* editAction = menu.addAction(tr("✎ Переименовать"), this, &LazyTreeWidget::onEditNode);

	// Копирование и вставка узлов. Вставка идёт в выбранный узел: для пустой
	// области дерева это корень.
	const QVariant nodeId = node ? node->id() : QVariant();
	menu.addSeparator();
	QAction* copyAction = menu.addAction(tr("⧉ Копировать"), this, [this, nodeId] {
		copyNodeToClipboard(nodeId);
	});
	QAction* pasteAction = menu.addAction(tr("📄 Вставить узел"), this, [this, nodeId] {
		pasteNodeFromClipboard(nodeId, /*withChildren*/ false);
	});
	QAction* pasteTreeAction = menu.addAction(tr("🗂 Вставить с потомками"), this,
		[this, nodeId] {
			pasteNodeFromClipboard(nodeId, /*withChildren*/ true);
		});
	QAction* pasteIntoAction = menu.addAction(tr("📥 Вставить в текущий узел"), this,
		[this, nodeId] {
			pasteIntoNode(nodeId);
		});

	menu.addSeparator();
	menu.addAction(tr("🗘 Обновить"), this, &LazyTreeWidget::onRefreshNode);

	const bool hasNode = node != nullptr;
	const bool hasProvider = d->provider != nullptr;
	const bool canPaste = hasProvider && canPasteNode();
	deleteAction->setEnabled(hasNode && hasProvider);
	editAction->setEnabled(hasNode && hasProvider);
	addAction->setEnabled(hasProvider);
	copyAction->setEnabled(hasNode && hasProvider);
	pasteAction->setEnabled(canPaste);
	pasteTreeAction->setEnabled(canPaste);
	pasteIntoAction->setEnabled(hasNode && canPaste);

	extendContextMenu(menu, node);
	menu.exec(d->normalTreeView->viewport()->mapToGlobal(pos));
}

void LazyTreeWidget::extendContextMenu(QMenu& menu, const LazyTreeNodePtr& node) {
	Q_UNUSED(menu);
	Q_UNUSED(node);
}

void LazyTreeWidget::onCurrentNodeChanged(const LazyTreeNodePtr& node) {
	Q_UNUSED(node);
	d->updateActions();
}

void LazyTreeWidget::refreshAll() {
	if (!d->provider) {
		return;
	}

	if (d->isSearchMode) {
		d->searchTreeView->setNodes(LazyTreeNodeList());
		onBackToNormalView();
	}

	d->loadTreeData();
	d->updateActions();
}

void LazyTreeWidget::Private::loadTreeData() {
	if (!provider) {
		return;
	}

	const auto roots = provider->get(QVariant());
	normalTreeView->setNodes(roots);

	const auto error = provider->lastError();
	if (!error.isEmpty()) {
		emit q->errorOccurred(error);
	}
}

void LazyTreeWidget::clearSearch() {
	QSignalBlocker blocker(d->searchLineEdit);
	d->searchLineEdit->clear();
	d->searchTimer->stop();
	onBackToNormalView();
}

bool LazyTreeWidget::updateNode(const QVariant& nodeId, const LazyTreeNodePtr& nodeData) {
	if (!d->provider || !nodeData) {
		return false;
	}

	if (!d->provider->update(nodeData)) {
		const auto error = d->provider->lastError();
		if (!error.isEmpty()) {
			emit errorOccurred(error);
		}
		return false;
	}

	QStandardItem* item = d->normalTreeView->findNode(nodeId);
	if (!item) {
		item = d->searchTreeView->findNode(nodeId);
	}

	if (item) {
		item->setText(nodeData->name());
		LazyTreeNodeRole::updateNodeRaw(item, nodeData);
		// Вместе с именем обновляем глиф: узел мог получить новый значок.
		d->normalTreeView->updateItemGlyph(item);
	}

	return true;
}

// ---------------------------------------------- копирование и вставка узлов
void LazyTreeWidget::Private::copyProperties(const LazyTreeNodePtr& source,
	const LazyTreeNodePtr& target) const {
	if (!source || !target) {
		return;
	}

	const auto values = source->properties();
	for (auto it = values.cbegin(); it != values.cend(); it++) {
		target->setProperty(it.key(), it.value());
		target->setPropertyMimeTypes(it.key(), source->propertyMimeTypes(it.key()));
		// Идентификатор блока значения намеренно не переносится: при
		// сохранении узел создаёт собственный блок, и копия не разделяет
		// крупное значение с оригиналом.
	}
}

void LazyTreeWidget::Private::mergeProperties(const LazyTreeNodePtr& node,
	const QMap<QString, LazyTreeNodeClipboard::Property>& properties) const {
	if (!node) {
		return;
	}

	for (auto it = properties.cbegin(); it != properties.cend(); it++) {
		const auto& property = it.value();
		node->setProperty(it.key(), property.value);
		if (!property.mimeTypes.isEmpty()) {
			node->setPropertyMimeTypes(it.key(), property.mimeTypes);
		}
	}
}

QString LazyTreeWidget::Private::uniqueName(const QVariant& parentId, const QString& name) const {
	const auto base = name.trimmed().isEmpty() ? LazyTreeWidget::tr("Узел") : name.trimmed();
	if (!provider) {
		return base;
	}

	QSet<QString> used;
	const auto siblings = provider->get(parentId);
	for (const auto& sibling : siblings) {
		if (!sibling || sibling->name().trimmed().isEmpty()) {
			continue;
		}

		used.insert(sibling->name().trimmed().toCaseFolded());
	}

	if (!used.contains(base.toCaseFolded())) {
		return base;
	}

	for (int index = 1; ; index++) {
		const auto candidate = index == 1
			? LazyTreeWidget::tr("%1 (копия)").arg(base)
			: LazyTreeWidget::tr("%1 (копия %2)").arg(base).arg(index);
		if (!used.contains(candidate.toCaseFolded())) {
			return candidate;
		}
	}
}

LazyTreeNodePtr LazyTreeWidget::Private::duplicateSubtree(const LazyTreeNodePtr& source,
	const QVariant& parentId, const QString& name, bool withChildren) {
	if (!provider || !source) {
		return {};
	}

	auto copy = provider->createTreeNode();
	if (!copy) {
		emit q->errorOccurred(LazyTreeWidget::tr("Не удалось создать узел"));
		return {};
	}

	copy->setParentId(parentId);
	copy->setName(name.trimmed().isEmpty() ? source->name() : name.trimmed());
	copyProperties(source, copy);

	if (!provider->add(copy)) {
		const auto error = provider->lastError();
		emit q->errorOccurred(error.isEmpty()
			? LazyTreeWidget::tr("Не удалось сохранить узел «%1»").arg(copy->name())
			: error);
		return {};
	}

	if (!withChildren) {
		return copy;
	}

	// Дети запрашиваются у поставщика: в узле, полученном из базы, могут быть
	// только уже загруженные ветки, а копия должна повторить всю иерархию.
	const auto children = provider->get(source->id());
	for (const auto& child : children) {
		if (!child) {
			continue;
		}

		auto childCopy = duplicateSubtree(child, copy->id(), child->name(), true);
		if (!childCopy) {
			// Часть ветки уже сохранена: показываем то, что удалось скопировать.
			break;
		}

		copy->appendChild(childCopy);
	}

	return copy;
}

bool LazyTreeWidget::Private::preparePasteParent(const QVariant& parentId) {
	if (!normalTreeView) {
		return false;
	}

	if (parentId.isValid() && !parentId.isNull() && !normalTreeView->findNode(parentId)) {
		emit q->errorOccurred(LazyTreeWidget::tr("Родительский узел не найден в дереве"));
		return false;
	}

	// Дети родителя загружаются до вставки: иначе заглушка «Загрузка…»
	// останется рядом с новым узлом, а запрос детей вернул бы уже
	// сохранённый узел и он появился бы в дереве дважды.
	if (!normalTreeView->ensureChildrenLoaded(parentId)) {
		const auto error = provider ? provider->lastError() : QString();
		emit q->errorOccurred(error.isEmpty()
			? LazyTreeWidget::tr("Не удалось загрузить дочерние узлы")
			: error);
		return false;
	}

	return true;
}

bool LazyTreeWidget::Private::insertCreatedNode(const LazyTreeNodePtr& node) {
	if (!node || !normalTreeView) {
		return false;
	}

	normalTreeView->appendChildren(node->parentId(), LazyTreeNodeList{ node });
	// Новый узел показывается закрытым: раскрываются только его родители.
	normalTreeView->revealNode(node->id());
	return true;
}

QMap<QString, LazyTreeNodeClipboard::Property> LazyTreeWidget::Private::clipboardProperties(
	const LazyTreeNodeClipboard::Item& item) const {
	QMap<QString, LazyTreeNodeClipboard::Property> result;

	// Сначала данные узла-источника (если он ещё есть в базе), затем —
	// параметры из JSON: они добавляются и обновляют существующие значения.
	if (provider && item.id.isValid() && !item.id.isNull()) {
		if (const auto source = provider->getNode(item.id)) {
			const auto values = source->properties();
			for (auto it = values.cbegin(); it != values.cend(); it++) {
				LazyTreeNodeClipboard::Property property;
				property.value = it.value();
				property.mimeTypes = source->propertyMimeTypes(it.key());
				result.insert(it.key(), property);
			}
		}
	}

	for (auto it = item.properties.cbegin(); it != item.properties.cend(); it++) {
		result.insert(it.key(), it.value());
	}

	return result;
}

bool LazyTreeWidget::copyNodeToClipboard(const QVariant& nodeId) {
	if (!d->provider) {
		return false;
	}

	const auto node = d->provider->getNode(nodeId);
	if (!node) {
		emit errorOccurred(tr("Узел не найден: %1").arg(nodeId.toString()));
		return false;
	}

	LazyTreeNodeClipboard::Item item;
	item.id = node->id();
	item.name = node->name();
	// properties намеренно пуст: при вставке запись базы дублируется по
	// идентификатору, а в JSON добавляют только новые параметры.

	if (!LazyTreeNodeClipboard::copyToClipboard(item)) {
		emit errorOccurred(tr("Не удалось записать узел в буфер обмена"));
		return false;
	}

	emit nodeCopied(node);
	return true;
}

bool LazyTreeWidget::canPasteNode() const {
	LazyTreeNodeClipboard::Item item;
	return LazyTreeNodeClipboard::pasteFromClipboard(&item, nullptr);
}

bool LazyTreeWidget::pasteNodeFromClipboard(const QVariant& parentId, bool withChildren,
	LazyTreeNodePtr* created) {
	if (!d->provider) {
		return false;
	}

	LazyTreeNodeClipboard::Item item;
	QString error;
	if (!LazyTreeNodeClipboard::pasteFromClipboard(&item, &error)) {
		emit errorOccurred(error);
		return false;
	}

	// Узел с идентификатором: дублирование записи базы со всеми данными.
	if (item.id.isValid() && !item.id.isNull()) {
		const auto source = d->provider->getNode(item.id);
		if (source) {
			if (!d->preparePasteParent(parentId)) {
				return false;
			}

			const auto name = d->uniqueName(parentId,
				item.name.isEmpty() ? source->name() : item.name);

			auto node = d->duplicateSubtree(source, parentId, name, withChildren);
			if (!node) {
				return false;
			}

			// Параметры из JSON дополняют скопированные данные узла.
			d->mergeProperties(node, item.properties);
			if (!item.properties.isEmpty() && !d->provider->update(node)) {
				const auto providerError = d->provider->lastError();
				emit errorOccurred(providerError.isEmpty()
					? tr("Не удалось сохранить параметры узла «%1»").arg(node->name())
					: providerError);
				return false;
			}

			if (!d->insertCreatedNode(node)) {
				return false;
			}

			if (created) {
				*created = node;
			}
			emit nodePasted(node);
			return true;
		}

		// Узел-источник удалён: без имени создавать нечего.
		if (item.name.isEmpty()) {
			emit errorOccurred(tr("Узел-источник не найден: %1").arg(item.id.toString()));
			return false;
		}
	}

	// Узел без идентификатора, но с именем: создаётся по данным JSON.
	if (!item.name.isEmpty()) {
		if (!d->preparePasteParent(parentId)) {
			return false;
		}

		auto node = d->provider->createTreeNode();
		if (!node) {
			emit errorOccurred(tr("Не удалось создать узел"));
			return false;
		}

		node->setParentId(parentId);
		node->setName(d->uniqueName(parentId, item.name));
		d->mergeProperties(node, item.properties);

		if (!d->provider->add(node)) {
			const auto providerError = d->provider->lastError();
			emit errorOccurred(providerError.isEmpty()
				? tr("Не удалось сохранить узел «%1»").arg(node->name())
				: providerError);
			return false;
		}

		if (!d->insertCreatedNode(node)) {
			return false;
		}

		if (created) {
			*created = node;
		}
		emit nodePasted(node);
		return true;
	}

	// Ни идентификатора, ни имени: узел добавляется без имени и не пишется в
	// базу — как при «добавлении» узла. Параметры из JSON остаются в узле:
	// как только пользователь введёт имя, узел сохранится вместе с ними.
	QStandardItem* parentItem = nullptr;
	if (parentId.isValid() && !parentId.isNull()) {
		parentItem = d->normalTreeView->findNode(parentId);
		if (!parentItem) {
			emit errorOccurred(tr("Родительский узел не найден в дереве"));
			return false;
		}
	}

	const auto node = d->provider->createTreeNode();
	if (!node) {
		emit errorOccurred(tr("Не удалось создать узел"));
		return false;
	}

	d->mergeProperties(node, item.properties);

	if (!d->normalTreeView->addNodeAndStartEdit(parentItem, node)) {
		emit errorOccurred(tr("Не удалось добавить узел"));
		return false;
	}

	return true;
}

bool LazyTreeWidget::pasteIntoNode(const QVariant& targetId) {
	if (!d->provider) {
		return false;
	}

	LazyTreeNodeClipboard::Item item;
	QString error;
	if (!LazyTreeNodeClipboard::pasteFromClipboard(&item, &error)) {
		emit errorOccurred(error);
		return false;
	}

	const auto target = d->provider->getNode(targetId);
	if (!target) {
		emit errorOccurred(tr("Узел не найден: %1").arg(targetId.toString()));
		return false;
	}

	const auto properties = d->clipboardProperties(item);
	if (properties.isEmpty() && item.name.isEmpty()) {
		emit errorOccurred(tr("В буфере обмена нет данных узла"));
		return false;
	}

	if (d->confirmOverwrite && !target->properties().isEmpty()) {
		const auto answer = QMessageBox::question(this, tr("Вставка в узел"),
			tr("Параметры узла «%1» будут перезаписаны данными из буфера обмена.\n"
				"Продолжить?").arg(target->name()));
		if (answer != QMessageBox::Yes) {
			return false;
		}
	}

	// Данные узла перезаписываются: прежние параметры заменяются данными
	// буфера обмена, идентификатор и родитель остаются прежними.
	const auto previous = target->properties().keys();
	for (const auto& name : previous) {
		target->removeProperty(name);
	}

	d->mergeProperties(target, properties);
	if (!item.name.isEmpty()) {
		target->setName(item.name);
	}

	if (!updateNode(targetId, target)) {
		return false;
	}

	emit nodePasted(target);
	return true;
}
