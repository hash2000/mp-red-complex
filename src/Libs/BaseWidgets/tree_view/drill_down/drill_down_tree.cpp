#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/BaseWidgets/tree_view/tree_node_role.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFont>
#include <QHash>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QStandardItem>

#include <algorithm>

namespace {

/// Иконка из текстового глифа (как в LazyTreeView): символ вписывается
/// в квадрат с учётом плотности пикселей.
QIcon makeGlyphIcon(const QString& glyph, const QSize& size, qreal devicePixelRatio,
	const QFont& font, const QColor& color) {
	QSize target = size;
	if (!target.isValid() || target.isEmpty()) {
		target = QSize(16, 16);
	}

	const qreal ratio = devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
	QPixmap pixmap(QSize(qRound(target.width() * ratio), qRound(target.height() * ratio)));
	if (pixmap.isNull()) {
		return {};
	}

	pixmap.setDevicePixelRatio(ratio);
	pixmap.fill(Qt::transparent);

	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	painter.setRenderHint(QPainter::Antialiasing, true);

	QFont glyphFont(font);
	glyphFont.setPixelSize(qMax(1, qRound(target.height() * 0.85)));
	painter.setFont(glyphFont);
	painter.setPen(color);
	painter.drawText(QRect(QPoint(0, 0), target), Qt::AlignCenter, glyph);

	return QIcon(pixmap);
}

bool isDirectoryNode(const TreeNodePtr& node) {
	return node && node->properties().value(DrillDownNodeProperty::isDirectory()).toBool();
}

QVariant sortValue(const TreeNodePtr& node, int column,
	const QList<DrillDownColumn>& columns) {
	if (!node || column < 0 || column >= columns.size()) {
		return {};
	}

	QString property = columns.at(column).property;
	if (property.isEmpty()) {
		return node->name();
	}

	// В колонках показываются уже готовые строки; для сортировки берём
	// исходные значения того же свойства.
	if (property == DrillDownNodeProperty::sizeText()) {
		property = QStringLiteral("size");
	}
	else if (property == DrillDownNodeProperty::modifiedText()) {
		property = QStringLiteral("modified");
	}

	return node->properties().value(property);
}

int compareValues(const QVariant& left, const QVariant& right) {
	const bool leftEmpty = !left.isValid() || left.isNull()
		|| (left.metaType().id() == QMetaType::QString && left.toString().isEmpty());
	const bool rightEmpty = !right.isValid() || right.isNull()
		|| (right.metaType().id() == QMetaType::QString && right.toString().isEmpty());
	if (leftEmpty != rightEmpty) {
		// Пустые значения всегда ниже заполненных.
		return leftEmpty ? 1 : -1;
	}
	if (leftEmpty) {
		return 0;
	}

	const auto leftType = left.metaType().id();
	const auto rightType = right.metaType().id();
	const auto isNumber = [](int type) {
		return type == QMetaType::LongLong || type == QMetaType::Int
			|| type == QMetaType::UInt || type == QMetaType::ULongLong
			|| type == QMetaType::Double;
	};

	if (isNumber(leftType) && isNumber(rightType)) {
		const auto a = left.toDouble();
		const auto b = right.toDouble();
		return a < b ? -1 : (a > b ? 1 : 0);
	}

	if (leftType == QMetaType::QDateTime && rightType == QMetaType::QDateTime) {
		const auto a = left.toDateTime();
		const auto b = right.toDateTime();
		return a < b ? -1 : (a > b ? 1 : 0);
	}

	return QString::localeAwareCompare(left.toString(), right.toString());
}

bool nodeLess(const TreeNodePtr& left, const TreeNodePtr& right, int column,
	Qt::SortOrder order, const QList<DrillDownColumn>& columns) {
	const bool leftDirectory = isDirectoryNode(left);
	const bool rightDirectory = isDirectoryNode(right);
	if (leftDirectory != rightDirectory) {
		// Каталоги всегда выше файлов, независимо от направления сортировки.
		return leftDirectory;
	}

	int result = compareValues(sortValue(left, column, columns),
		sortValue(right, column, columns));
	if (result == 0) {
		result = QString::localeAwareCompare(left ? left->name() : QString(),
			right ? right->name() : QString());
	}

	return order == Qt::AscendingOrder ? result < 0 : result > 0;
}

} // namespace

class DrillDownTree::Private {
public:
	explicit Private(DrillDownTree* parent)
		: q(parent) {
	}

	DrillDownTree* q;
	DrillDownTreeModel* model = nullptr;
	IDrillDownTreeDataProvider* provider = nullptr;
	QPersistentModelIndex currentIndex;
	QVariant levelId;
	TreeNodePtr levelNode;
	QHash<QString, QIcon> glyphIcons;
	/// id узлов, которые подсвечиваются (найденные элементы);
	/// подсветка переприменяется после перестройки списка.
	QSet<QString> highlightedIds;
	TreeNodeList nodes;
	int sortColumn = -1;
	Qt::SortOrder sortOrder = Qt::AscendingOrder;
	int configuredColumnCount = -1;
	QList<int> columnWidths;
	bool applyingWidths = false;

	bool loadLevel(const QVariant& id, bool preserveSelection);
	bool sortNodes();
	bool sortAndRebuild(bool preserveSelection);
	void setNodes(const TreeNodeList& nodes);
	void applyIcons();
	void applyHighlight();
	void applyHeaderModes();
	void applyDefaultColumnWidths();
	void captureColumnWidths();
	void applySortIndicator();
	QIcon glyphIcon(const QString& glyph);

private:
	void restoreSelection(const QList<QVariant>& ids);
};

bool DrillDownTree::Private::loadLevel(const QVariant& id, bool preserveSelection) {
	if (!provider) {
		emit q->errorOccurred(DrillDownTree::tr("Источник данных не назначен"));
		return false;
	}

	const auto level = provider->level(id);
	if (!level) {
		const auto error = provider->lastError();
		emit q->errorOccurred(error.isEmpty()
			? DrillDownTree::tr("Не удалось перейти к уровню: %1").arg(id.toString())
			: error);
		return false;
	}

	QList<QVariant> selectedIds;
	if (preserveSelection) {
		for (const auto& node : q->selectedNodes()) {
			selectedIds.append(node->id());
		}
	}

	const auto nodes = provider->children(id);
	const auto error = provider->lastError();
	if (!error.isEmpty()) {
		emit q->errorOccurred(error);
		return false;
	}

	levelId = id;
	levelNode = level;
	if (!preserveSelection) {
		currentIndex = QPersistentModelIndex();
	}
	this->nodes = nodes;
	if (sortColumn >= 0) {
		sortNodes();
	}
	setNodes(this->nodes);
	applyIcons();
	applyHeaderModes();
	applySortIndicator();

	if (preserveSelection) {
		restoreSelection(selectedIds);
	}

	if (!currentIndex.isValid() && model->rowCount() > 0) {
		q->setCurrentIndex(model->index(0, 0));
	}
	else if (model->rowCount() == 0) {
		q->clearSelection();
		q->setCurrentIndex(QModelIndex());
	}

	q->scrollToTop();
	emit q->levelChanged(level);
	emit q->currentNodeChanged(q->currentNode());
	return true;
}

bool DrillDownTree::Private::sortNodes() {
	if (sortColumn < 0 || sortColumn >= model->columns().size()) {
		return false;
	}

	// «#» — номер строки, а не значение узла: не переставляем строки,
	// только пересчитываем номера после текущей сортировки.
	if (model->columns().at(sortColumn).property == DrillDownNodeProperty::index()) {
		return true;
	}

	std::stable_sort(nodes.begin(), nodes.end(),
		[this](const TreeNodePtr& left, const TreeNodePtr& right) {
			return nodeLess(left, right, sortColumn, sortOrder, model->columns());
		});
	return true;
}

bool DrillDownTree::Private::sortAndRebuild(bool preserveSelection) {
	if (!model || !sortNodes()) {
		return false;
	}

	QList<QVariant> selectedIds;
	if (preserveSelection) {
		for (const auto& node : q->selectedNodes()) {
			selectedIds.append(node->id());
		}
	}

	QVariant currentId;
	if (const auto current = q->currentNode()) {
		currentId = current->id();
	}

	setNodes(nodes);
	applyIcons();
	applyHeaderModes();
	applySortIndicator();

	if (preserveSelection) {
		restoreSelection(selectedIds);
	}

	if (!q->currentIndex().isValid()) {
		if (!currentId.isValid() || !q->selectNode(currentId)) {
			if (model->rowCount() > 0) {
				q->setCurrentIndex(model->index(0, 0));
			}
		}
	}

	emit q->currentNodeChanged(q->currentNode());
	return true;
}

void DrillDownTree::Private::applySortIndicator() {
	auto* viewHeader = q->header();
	if (!viewHeader) {
		return;
	}

	if (sortColumn < 0) {
		viewHeader->setSortIndicatorShown(false);
		return;
	}

	viewHeader->setSortIndicatorShown(true);
	viewHeader->setSortIndicator(sortColumn, sortOrder);
}

void DrillDownTree::Private::restoreSelection(const QList<QVariant>& ids) {
	if (!model || ids.isEmpty()) {
		return;
	}

	QItemSelection selection;
	for (const auto& id : ids) {
		const int row = model->rowForNodeId(id);
		if (row < 0) {
			continue;
		}

		const auto index = model->index(row, 0);
		selection.select(index, index);
	}

	if (selection.isEmpty()) {
		return;
	}

	q->selectionModel()->select(selection,
		QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	const int row = model->rowForNodeId(ids.first());
	if (row >= 0) {
		q->setCurrentIndex(model->index(row, 0));
	}
}

QIcon DrillDownTree::Private::glyphIcon(const QString& glyph) {
	const auto text = glyph.trimmed().isEmpty() ? TreeNodeGlyph::defaultGlyph()
		: glyph.trimmed();

	const auto cached = glyphIcons.constFind(text);
	if (cached != glyphIcons.constEnd()) {
		return cached.value();
	}

	QSize size = q->iconSize();
	if (!size.isValid() || size.isEmpty()) {
		size = QSize(16, 16);
	}

	const auto icon = makeGlyphIcon(text, size, q->devicePixelRatioF(), q->font(),
		q->palette().color(QPalette::Text));
	glyphIcons.insert(text, icon);
	return icon;
}

void DrillDownTree::Private::applyHeaderModes() {
	if (!model) {
		return;
	}

	auto* viewHeader = q->header();
	if (!viewHeader) {
		return;
	}

	viewHeader->setStretchLastSection(false);
	viewHeader->setMinimumSectionSize(32);
	const int count = qMin(model->columns().size(), model->columnCount());
	for (int column = 0; column < count; column++) {
		viewHeader->setSectionResizeMode(column, QHeaderView::Interactive);
	}

	if (count > 0 && configuredColumnCount != count) {
		configuredColumnCount = count;
		columnWidths.clear();
		applyingWidths = true;
		applyDefaultColumnWidths();
		applyingWidths = false;
		captureColumnWidths();
	}
	else if (count > 0 && columnWidths.size() == count) {
		// Перезаполнение модели сбрасывает секции заголовка к размерам
		// по умолчанию. Возвращаем размеры, выставленные пользователем.
		applyingWidths = true;
		for (int column = 0; column < count; column++) {
			viewHeader->resizeSection(column, columnWidths.at(column));
		}
		applyingWidths = false;
	}
}

void DrillDownTree::Private::captureColumnWidths() {
	columnWidths.clear();
	auto* viewHeader = q->header();
	if (!viewHeader) {
		return;
	}

	const int count = qMin(model->columns().size(), model->columnCount());
	for (int column = 0; column < count; column++) {
		columnWidths.append(viewHeader->sectionSize(column));
	}
}

void DrillDownTree::Private::setNodes(const TreeNodeList& nodes) {
	applyingWidths = true;
	model->setNodes(nodes);
	applyingWidths = false;
	applyHighlight();
}

void DrillDownTree::Private::applyHighlight() {
	if (!model) {
		return;
	}

	const QColor background = q->palette().color(QPalette::Highlight);
	for (int row = 0; row < model->rowCount(); row++) {
		const auto node = model->nodeAt(row);
		if (!node) {
			continue;
		}

		const bool highlighted = highlightedIds.contains(node->id().toString());
		for (int column = 0; column < model->columnCount(); column++) {
			auto* item = model->item(row, column);
			if (!item) {
				continue;
			}

			if (highlighted) {
				QColor tone = background;
				tone.setAlpha(90);
				item->setData(QBrush(tone), Qt::BackgroundRole);
				auto font = item->font();
				font.setBold(true);
				item->setFont(font);
			}
			else {
				item->setData(QVariant(), Qt::BackgroundRole);
				auto font = item->font();
				font.setBold(false);
				item->setFont(font);
			}
		}
	}
}

void DrillDownTree::setHighlightedIds(const QSet<QString>& ids) {
	d->highlightedIds = ids;
	d->applyHighlight();
}

QSet<QString> DrillDownTree::highlightedIds() const {
	return d->highlightedIds;
}

void DrillDownTree::Private::applyDefaultColumnWidths() {
	if (!model || !q->header()) {
		return;
	}

	auto* viewHeader = q->header();
	const int count = qMin(model->columns().size(), model->columnCount());
	for (int column = 0; column < count; column++) {
		const auto alias = model->columns().at(column).alias;
		int width = 120;
		if (alias == QLatin1String("name")) {
			width = 320;
		}
		else if (alias == QLatin1String("index")) {
			width = 48;
		}
		else if (alias == QLatin1String("size")) {
			width = 110;
		}
		else if (alias == QLatin1String("modified")) {
			width = 150;
		}
		else if (alias == QLatin1String("type")) {
			width = 140;
		}
		else if (alias == QLatin1String("attributes")) {
			width = 100;
		}
		viewHeader->resizeSection(column, width);
	}
}

void DrillDownTree::Private::applyIcons() {
	if (!model) {
		return;
	}

	for (int row = 0; row < model->rowCount(); row++) {
		const auto node = model->nodeAt(row);
		if (!node) {
			continue;
		}

		if (auto* item = model->item(row, 0)) {
			item->setIcon(glyphIcon(TreeNodeGlyph::resolved(node)));
		}
	}
}

DrillDownTree::DrillDownTree(QWidget* parent)
	: QTreeView(parent)
	, d(std::make_unique<Private>(this)) {
	d->model = new DrillDownTreeModel(this);
	setModel(d->model);

	setRootIsDecorated(false);
	setItemsExpandable(false);
	setExpandsOnDoubleClick(false);
	setUniformRowHeights(true);
	setAllColumnsShowFocus(true);
	setSelectionBehavior(QAbstractItemView::SelectRows);
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setEditTriggers(QAbstractItemView::NoEditTriggers);
	setSortingEnabled(false);
	setDragEnabled(false);
	setAcceptDrops(false);
	setAlternatingRowColors(false);
	setTextElideMode(Qt::ElideMiddle);
	setObjectName(QStringLiteral("DrillDownTree"));

	// Контекстное меню приходит во viewport QAbstractScrollArea; политику
	// CustomContextMenu нужно ставить именно ему, иначе событие теряется.
	viewport()->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(viewport(), &QWidget::customContextMenuRequested, this,
		[this](const QPoint& position) {
			const auto index = indexAt(position);
			if (!index.isValid()) {
				emit emptyAreaContextMenuRequested(
					viewport()->mapToGlobal(position));
				return;
			}

			setCurrentIndex(index);
			if (auto node = d->model->nodeAt(index.row())) {
				emit nodeContextMenuRequested(node,
					viewport()->mapToGlobal(position));
			}
		});

	setColumns({
		{ tr("Имя"), QString(), Qt::AlignLeft | Qt::AlignVCenter,
			QStringLiteral("name"), true, true },
		{ QStringLiteral("#"), DrillDownNodeProperty::index(),
			Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("index"), true, false },
		{ tr("Размер"), DrillDownNodeProperty::sizeText(),
			Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("size"), true, false },
		{ tr("Изменён"), DrillDownNodeProperty::modifiedText(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("modified"), true, false },
		{ tr("Тип"), DrillDownNodeProperty::type(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("type"), true, false },
		{ tr("Атрибуты"), DrillDownNodeProperty::attributes(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("attributes"), true, false },
	});

	if (auto* viewHeader = header()) {
		viewHeader->setSectionsClickable(true);
		viewHeader->setSortIndicatorShown(false);
		connect(viewHeader, &QHeaderView::sectionClicked,
			this, &DrillDownTree::onHeaderClicked);
		connect(viewHeader, &QHeaderView::sectionResized, this,
			[this](int logical, int, int newSize) {
				if (d->applyingWidths || logical < 0
					|| logical >= d->columnWidths.size()) {
					return;
				}
				d->columnWidths[logical] = newSize;
			});
	}

	if (auto* application = QCoreApplication::instance()) {
		application->installEventFilter(this);
	}

	connect(this, &QTreeView::doubleClicked, this, &DrillDownTree::onDoubleClicked);
	connect(selectionModel(), &QItemSelectionModel::currentChanged,
		this, &DrillDownTree::onCurrentChanged);
}

DrillDownTree::~DrillDownTree() {
	if (auto* application = QCoreApplication::instance()) {
		application->removeEventFilter(this);
	}
}

QString DrillDownTree::directoryPropertyName() {
	return DrillDownNodeProperty::isDirectory();
}

void DrillDownTree::setDataProvider(IDrillDownTreeDataProvider* provider) {
	d->provider = provider;
	if (d->model) {
		d->setNodes({});
	}
	d->nodes.clear();
	d->levelId = QVariant();
	d->levelNode.reset();
}

IDrillDownTreeDataProvider* DrillDownTree::dataProvider() const {
	return d->provider;
}

void DrillDownTree::setColumns(const QList<DrillDownColumn>& columns) {
	d->sortColumn = -1;
	d->sortOrder = Qt::AscendingOrder;
	d->configuredColumnCount = -1;
	d->columnWidths.clear();
	d->model->setColumns(columns);
	if (!d->nodes.empty()) {
		d->setNodes(d->nodes);
		d->applyIcons();
	}
	d->applyHeaderModes();
	d->applySortIndicator();
}

QList<DrillDownColumn> DrillDownTree::columns() const {
	return d->model->columns();
}

int DrillDownTree::columnIndex(const QString& alias) const {
	const auto columns = d->model->columns();
	for (int column = 0; column < columns.size(); column++) {
		if (columns.at(column).alias == alias) {
			return column;
		}
	}

	return -1;
}

void DrillDownTree::sortByColumn(int column, Qt::SortOrder order) {
	if (!d->model || column < 0 || column >= d->model->columns().size()) {
		return;
	}

	d->sortColumn = column;
	d->sortOrder = order;
	d->sortAndRebuild(true);
}

int DrillDownTree::sortColumn() const {
	return d->sortColumn;
}

Qt::SortOrder DrillDownTree::sortOrder() const {
	return d->sortOrder;
}

bool DrillDownTree::navigateTo(const QVariant& levelId) {
	return d->loadLevel(levelId, false);
}

bool DrillDownTree::refresh() {
	if (!d->levelId.isValid()) {
		return false;
	}

	return d->loadLevel(d->levelId, true);
}

bool DrillDownTree::navigateUp() {
	if (!d->levelNode) {
		return false;
	}

	const auto parentId = d->levelNode->parentId();
	if (!parentId.isValid() || parentId.isNull() || parentId.toString().isEmpty()) {
		return false;
	}

	return navigateTo(parentId);
}

QVariant DrillDownTree::currentLevelId() const {
	return d->levelId;
}

TreeNodePtr DrillDownTree::currentLevel() const {
	return d->levelNode;
}

TreeNodePtr DrillDownTree::currentNode() const {
	const auto index = currentIndex();
	if (!index.isValid()) {
		return {};
	}

	return d->model->nodeAt(index.row());
}

QList<TreeNodePtr> DrillDownTree::selectedNodes() const {
	QList<TreeNodePtr> nodes;
	auto* selection = selectionModel();
	if (!selection) {
		return nodes;
	}

	const auto rows = selection->selectedRows(0);
	for (const auto& index : rows) {
		if (auto node = d->model->nodeAt(index.row())) {
			nodes.append(node);
		}
	}

	return nodes;
}

bool DrillDownTree::selectNode(const QVariant& id) {
	const int row = d->model->rowForNodeId(id);
	if (row < 0) {
		return false;
	}

	const auto index = d->model->index(row, 0);
	setCurrentIndex(index);
	scrollTo(index, QAbstractItemView::PositionAtCenter);
	return true;
}

void DrillDownTree::activateCurrent() {
	const auto node = currentNode();
	if (!node) {
		return;
	}

	if (node->properties().value(directoryPropertyName()).toBool()) {
		navigateTo(node->id());
		return;
	}

	emit nodeActivated(node);
}

void DrillDownTree::onDoubleClicked(const QModelIndex& index) {
	if (!index.isValid()) {
		return;
	}

	const auto node = d->model->nodeAt(index.row());
	if (!node) {
		return;
	}

	if (node->properties().value(directoryPropertyName()).toBool()) {
		navigateTo(node->id());
		return;
	}

	emit nodeActivated(node);
}

void DrillDownTree::onCurrentChanged(const QModelIndex& current,
	const QModelIndex& previous) {
	Q_UNUSED(previous);
	if (!current.isValid()) {
		d->currentIndex = QPersistentModelIndex();
		emit currentNodeChanged(TreeNodePtr());
		return;
	}

	d->currentIndex = QPersistentModelIndex(current);
	emit currentNodeChanged(d->model->nodeAt(current.row()));
}

void DrillDownTree::onHeaderClicked(int column) {
	const auto order = d->sortColumn == column && d->sortOrder == Qt::AscendingOrder
		? Qt::DescendingOrder
		: Qt::AscendingOrder;
	sortByColumn(column, order);
}

void DrillDownTree::mouseDoubleClickEvent(QMouseEvent* event) {
	if (event && event->button() == Qt::RightButton) {
		const auto index = indexAt(event->pos());
		if (index.isValid()) {
			setCurrentIndex(index);
			if (auto node = d->model->nodeAt(index.row())) {
				emit nodeContextMenuRequested(node, event->globalPosition().toPoint());
				event->accept();
				return;
			}
		}
	}

	QTreeView::mouseDoubleClickEvent(event);
}

void DrillDownTree::contextMenuEvent(QContextMenuEvent* event) {
	if (!event) {
		return;
	}

	const auto index = indexAt(event->pos());
	if (!index.isValid()) {
		emit emptyAreaContextMenuRequested(event->globalPos());
		event->accept();
		return;
	}

	setCurrentIndex(index);
	if (auto node = d->model->nodeAt(index.row())) {
		emit nodeContextMenuRequested(node, event->globalPos());
		event->accept();
		return;
	}

	QTreeView::contextMenuEvent(event);
}

bool DrillDownTree::eventFilter(QObject* watched, QEvent* event) {
	if (event && event->type() == QEvent::KeyPress) {
		auto* keyEvent = static_cast<QKeyEvent*>(event);
		if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) {
			auto* receiver = qobject_cast<QWidget*>(watched);
			if (receiver && (receiver == this || isAncestorOf(receiver))) {
				emit panelSwitchRequested(keyEvent->key() == Qt::Key_Tab
					&& !(keyEvent->modifiers() & Qt::ShiftModifier));
				return true;
			}
		}
	}

	return QTreeView::eventFilter(watched, event);
}

void DrillDownTree::keyPressEvent(QKeyEvent* event) {
	switch (event->key()) {
	case Qt::Key_Return:
	case Qt::Key_Enter:
		activateCurrent();
		event->accept();
		return;
	case Qt::Key_Backspace:
		if (navigateUp()) {
			event->accept();
			return;
		}
		break;
	case Qt::Key_Tab:
		emit panelSwitchRequested(!(event->modifiers() & Qt::ShiftModifier));
		event->accept();
		return;
	case Qt::Key_Backtab:
		emit panelSwitchRequested(false);
		event->accept();
		return;
	default:
		break;
	}

	QTreeView::keyPressEvent(event);
}

void DrillDownTree::mousePressEvent(QMouseEvent* event) {
	if (event->button() == Qt::LeftButton && !indexAt(event->pos()).isValid()) {
		setFocus(Qt::MouseFocusReason);
		// Щелчок по пустому месту снимает выделение: так же ведут себя
		// проводник Windows и файловые менеджеры. Текущий элемент исчезает
		// вместе с выделением, поэтому операции без выбора сообщают об ошибке.
		setCurrentIndex(QModelIndex());
		clearSelection();
		emit emptyAreaClicked();
		emit currentNodeChanged(TreeNodePtr());
		return;
	}

	QTreeView::mousePressEvent(event);
}

void DrillDownTree::changeEvent(QEvent* event) {
	if (event) {
		switch (event->type()) {
		case QEvent::FontChange:
		case QEvent::PaletteChange:
		case QEvent::StyleChange:
			d->glyphIcons.clear();
			d->applyIcons();
			break;
		default:
			break;
		}
	}

	QTreeView::changeEvent(event);
}
