#pragma once
#include "Content/DatabaseModule/data_providers/lazy_nodes_data_provider_db.h"

#include <QString>

/// Поставщик узлов системного маршрутизатора.
///
/// Создаёт `SystemRouterDataNode`. Таблица nodes имеет типовую структуру
/// id/parent_id/name/expanded, свойства узлов лежат в nodes_properties и
/// nodes_properties_mime_types. Имя базы задаёт документ/сервис: баз типа
/// `system_router` может быть несколько.
class SystemRouterDataProviderDb final : public LazyNodesDataProviderDb {
public:
	explicit SystemRouterDataProviderDb(DatabasesService* databasesService,
		const QString& databaseName = QString());
	~SystemRouterDataProviderDb() override;

	LazyTreeNodePtr createTreeNode() override;
	LazyTreeNodePtr createRootNode() override;
};
