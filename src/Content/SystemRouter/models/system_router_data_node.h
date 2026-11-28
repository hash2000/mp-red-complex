#pragma once
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_data_node.h"

/// Узел SystemRouter.
///
/// Отличается от базового только тем, что объявлен отдельным типом: свойства
/// узла, включая ссылку на команду, хранятся в таблицах свойств без блоков.
class SystemRouterDataNode final : public LazyTreeDataNode {
public:
	SystemRouterDataNode() = default;
	~SystemRouterDataNode() override = default;
};
