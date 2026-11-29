#include "Libs/BaseWidgets/tree_view/tree_node_role.h"

#include <QVariant>

namespace TreeNodeRoleNs {
constexpr int RawData = Qt::UserRole + 1;
constexpr int State = Qt::UserRole + 2;
}

TreeNodePtr TreeNodeRole::nodeByItem(QStandardItem* item) {
	if (!item) {
		return {};
	}

	return item->data(TreeNodeRoleNs::RawData).value<TreeNodePtr>();
}

TreeNodeStatePtr TreeNodeRole::nodeStateByItem(QStandardItem* item) {
	if (!item) {
		return {};
	}

	return item->data(TreeNodeRoleNs::State).value<TreeNodeStatePtr>();
}

void TreeNodeRole::updateNodeRaw(QStandardItem* item, TreeNodePtr node) {
	if (!item) {
		return;
	}

	item->setData(QVariant::fromValue(node), TreeNodeRoleNs::RawData);
}

void TreeNodeRole::updateNodeState(QStandardItem* item, TreeNodeStatePtr nodeState) {
	if (!item) {
		return;
	}

	item->setData(QVariant::fromValue(nodeState), TreeNodeRoleNs::State);
}
