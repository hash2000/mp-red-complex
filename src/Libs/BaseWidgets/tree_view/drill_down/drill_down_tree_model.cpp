#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"
#include "Libs/BaseWidgets/tree_view/tree_node_role.h"

#include <QDateTime>
#include <QLocale>
#include <QSignalBlocker>
#include <QStandardItem>

namespace {

constexpr int kHighlightAlpha = 90;

} // namespace

DrillDownTreeModel::DrillDownTreeModel(QObject* parent)
	: QStandardItemModel(parent) {
}

DrillDownTreeModel::~DrillDownTreeModel() = default;

void DrillDownTreeModel::setColumns(const QList<DrillDownColumn>& columns) {
	_columns = columns;
}

const QList<DrillDownColumn>& DrillDownTreeModel::columns() const {
	return _columns;
}

QString DrillDownTreeModel::displayText(const TreeNodePtr& node,
	const QVariantMap& properties, const DrillDownColumn& column) {
	if (!node) {
		return {};
	}

	if (column.property.isEmpty()) {
		return node->name();
	}

	const auto value = properties.value(column.property);
	if (!value.isValid() || value.isNull()) {
		return {};
	}

	switch (value.metaType().id()) {
	case QMetaType::QDateTime: {
		const auto dateTime = value.toDateTime();
		return dateTime.isValid() ? dateTime.toString(QStringLiteral("dd.MM.yyyy HH:mm"))
			: QString();
	}
	case QMetaType::LongLong:
	case QMetaType::Int:
	case QMetaType::UInt:
	case QMetaType::ULongLong:
		return QLocale().toString(value.toLongLong());
	case QMetaType::Bool:
		return value.toBool() ? QStringLiteral("да") : QStringLiteral("нет");
	default:
		break;
	}

	return value.toString();
}

QIcon DrillDownTreeModel::rowIcon(const TreeNodePtr& node) const {
	if (!_iconProvider || !node) {
		return {};
	}

	return _iconProvider(node);
}

void DrillDownTreeModel::decorate(QStandardItem* item, bool highlighted) const {
	if (!item) {
		return;
	}

	if (!highlighted) {
		return;
	}

	QColor tone = _highlightColor;
	tone.setAlpha(kHighlightAlpha);
	item->setData(QBrush(tone), Qt::BackgroundRole);
	auto font = item->font();
	font.setBold(true);
	item->setFont(font);
}

void DrillDownTreeModel::setNodes(const TreeNodeList& nodes) {
	// Элементы собираются до прикрепления к модели: неподключённый
	// QStandardItem не уведомляет представление, поэтому оформление строки
	// (глиф, подсветка) не стоит ни одного лишнего сигнала. Представление
	// узнаёт только о вставке строк.
	_rowNodes.clear();
	_rowById.clear();
	_rowNodes.reserve(static_cast<int>(nodes.size()));

	QStringList titles;
	titles.reserve(_columns.size());
	for (const auto& column : _columns) {
		titles.append(column.title);
	}

	const int columnCount = qMax(1, _columns.size());
	QList<QList<QStandardItem*>> rows;
	rows.reserve(static_cast<int>(nodes.size()));

	for (const auto& node : nodes) {
		if (!node) {
			continue;
		}

		const int rowNumber = static_cast<int>(rows.size()) + 1;
		const auto id = node->id();
		const auto idText = id.toString();
		const auto properties = node->properties();
		const bool highlighted = _highlightedIds.contains(idText);

		QList<QStandardItem*> row;
		row.reserve(_columns.size());
		for (int column = 0; column < _columns.size(); column++) {
			const auto& definition = _columns.at(column);
			const auto text = definition.property == DrillDownNodeProperty::index()
				? QString::number(rowNumber)
				: displayText(node, properties, definition);
			auto* item = new QStandardItem(text);
			item->setEditable(false);
			item->setTextAlignment(definition.alignment);
			item->setToolTip(idText);
			if (column == 0) {
				item->setIcon(rowIcon(node));
				TreeNodeRole::updateNodeRaw(item, node);
			}
			decorate(item, highlighted);
			row.append(item);
		}

		_rowById.insert(idText, static_cast<int>(rows.size()));
		_rowNodes.append(node);
		rows.append(row);
	}

	// Список уровня — единый reset: представление перестраивается один раз,
	// а не на каждую вставленную строку. Внутренние сигналы вставки гасятся,
	// чтобы к ним не добавился ещё и сброс от clear().
	beginResetModel();
	{
		const QSignalBlocker blocker(this);
		clear();
		setHorizontalHeaderLabels(titles);
		setColumnCount(columnCount);
		for (const auto& row : rows) {
			appendRow(row);
		}
	}
	endResetModel();
}

TreeNodePtr DrillDownTreeModel::nodeAt(int row) const {
	if (row < 0 || row >= _rowNodes.size()) {
		return {};
	}

	return _rowNodes.at(row);
}

int DrillDownTreeModel::rowForNodeId(const QVariant& id) const {
	const auto found = _rowById.constFind(id.toString());
	return found == _rowById.constEnd() ? -1 : found.value();
}

void DrillDownTreeModel::setRowIconProvider(
	std::function<QIcon(const TreeNodePtr&)> provider) {
	_iconProvider = std::move(provider);
	refreshDecorations();
}

void DrillDownTreeModel::setHighlightState(const QSet<QString>& ids,
	const QColor& color) {
	_highlightedIds = ids;
	_highlightColor = color;
}

void DrillDownTreeModel::setHighlightedIds(const QSet<QString>& ids,
	const QColor& color) {
	_highlightedIds = ids;
	_highlightColor = color;
	refreshDecorations();
}

void DrillDownTreeModel::refreshDecorations() {
	if (_rowNodes.isEmpty()) {
		return;
	}

	const int columns = columnCount();
	QVector<int> changedRows;
	changedRows.reserve(_rowNodes.size());
	{
		const QSignalBlocker blocker(this);
		for (int row = 0; row < _rowNodes.size(); row++) {
			const auto& node = _rowNodes.at(row);
			if (!node) {
				continue;
			}

			auto* item = this->item(row, 0);
			if (!item) {
				continue;
			}

			item->setIcon(rowIcon(node));
			const bool highlighted = _highlightedIds.contains(node->id().toString());
			for (int column = 0; column < columns; column++) {
				auto* cell = this->item(row, column);
				if (!cell) {
					continue;
				}

				if (highlighted) {
					QColor tone = _highlightColor;
					tone.setAlpha(kHighlightAlpha);
					cell->setData(QBrush(tone), Qt::BackgroundRole);
					auto font = cell->font();
					font.setBold(true);
					cell->setFont(font);
				}
				else {
					cell->setData(QVariant(), Qt::BackgroundRole);
					auto font = cell->font();
					font.setBold(false);
					cell->setFont(font);
				}
			}
			changedRows.append(row);
		}
	}

	// Одно уведомление на всю модель вместо сигнала на каждую ячейку.
	if (!changedRows.isEmpty()) {
		emit dataChanged(index(changedRows.first(), 0),
			index(changedRows.last(), qMax(0, columns - 1)));
	}
}
