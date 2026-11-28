#pragma once
#include "Content/DatabaseModule/data_providers/lazy_nodes_data_provider_db.h"

/// Поставщик узлов системного маршрутизатора.
///
/// Создаёт `SystemRouterDataNode`. Таблица nodes имеет типовую структуру
/// id/parent_id/name/expanded, свойства узлов лежат в nodes_properties и
/// nodes_properties_mime_types.
class SystemRouterDataProviderDb final : public LazyNodesDataProviderDb {
public:
	explicit SystemRouterDataProviderDb(DatabasesService* databasesService);
	~SystemRouterDataProviderDb() override;

	LazyTreeNodePtr createTreeNode() override;
	LazyTreeNodePtr createRootNode() override;
};
