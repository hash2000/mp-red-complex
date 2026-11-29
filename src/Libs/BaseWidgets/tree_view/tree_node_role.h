#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/BaseWidgets/tree_view/tree_node_state.h"

#include <QStandardItem>

/// Доступ к данным узла, прикреплённым к элементу QStandardItemModel.
///
/// Все методы допускают nullptr и элементы без прикреплённых данных:
/// так проще обрабатывать заглушки и элементы чужих моделей.
class TreeNodeRole {
public:
	static TreeNodePtr nodeByItem(QStandardItem* item);
	static TreeNodeStatePtr nodeStateByItem(QStandardItem* item);

	static void updateNodeRaw(QStandardItem* item, TreeNodePtr node);
	static void updateNodeState(QStandardItem* item, TreeNodeStatePtr nodeState);
};
