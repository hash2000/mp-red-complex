#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"
#include "Libs/BaseWidgets/tree_view/tree_node_role.h"

#include <QDateTime>
#include <QLocale>
#include <QStandardItem>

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
	const DrillDownColumn& column) {
	if (!node) {
		return {};
	}

	if (column.property.isEmpty()) {
		return node->name();
	}

	const auto value = node->properties().value(column.property);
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

void DrillDownTreeModel::setNodes(const TreeNodeList& nodes) {
	clear();

	QStringList titles;
	for (const auto& column : _columns) {
		titles.append(column.title);
	}
	setHorizontalHeaderLabels(titles);
	setColumnCount(qMax(1, _columns.size()));

	for (const auto& node : nodes) {
		if (!node) {
			continue;
		}

		const int rowNumber = rowCount() + 1;
		QList<QStandardItem*> row;
		row.reserve(_columns.size());
		for (int column = 0; column < _columns.size(); column++) {
			const auto& definition = _columns.at(column);
			const auto text = definition.property == DrillDownNodeProperty::index()
				? QString::number(rowNumber)
				: displayText(node, definition);
			auto* item = new QStandardItem(text);
			item->setEditable(false);
			item->setTextAlignment(definition.alignment);
			item->setToolTip(node->id().toString());
			if (column == 0) {
				TreeNodeRole::updateNodeRaw(item, node);
			}
			row.append(item);
		}

		appendRow(row);
	}
}

TreeNodePtr DrillDownTreeModel::nodeAt(int row) const {
	if (row < 0 || row >= rowCount()) {
		return {};
	}

	auto* item = this->item(row, 0);
	return TreeNodeRole::nodeByItem(item);
}

int DrillDownTreeModel::rowForNodeId(const QVariant& id) const {
	for (int row = 0; row < rowCount(); row++) {
		const auto node = nodeAt(row);
		if (node && node->id() == id) {
			return row;
		}
	}

	return -1;
}
