#include "Content/SystemRouter/data_providers/system_router_data_provider_db.h"
#include "Content/SystemRouter/data_providers/system_router_db.h"
#include "Content/SystemRouter/models/system_router_data_node.h"

SystemRouterDataProviderDb::SystemRouterDataProviderDb(DatabasesService* databasesService,
	const QString& databaseName)
	: LazyNodesDataProviderDb(databasesService,
		databaseName.isEmpty() ? QString::fromLatin1(SystemRouterDb::kDatabase) : databaseName,
		SystemRouterDb::kNodesTable) {
}

SystemRouterDataProviderDb::~SystemRouterDataProviderDb() = default;

LazyTreeNodePtr SystemRouterDataProviderDb::createTreeNode() {
	return std::make_shared<SystemRouterDataNode>();
}

LazyTreeNodePtr SystemRouterDataProviderDb::createRootNode() {
	return std::make_shared<SystemRouterDataNode>();
}
