#pragma once
#include "Libs/Collab/catalog/service_catalog.h"

#include <QByteArray>
#include <QJsonObject>

#include <optional>

/// Сообщения каталога сервисов (JSON, версия 1). Конверт общий с
/// CollabMessages: { "v": 1, "type": "catalog-…", … }.
namespace CatalogMessages {

struct CatalogRequest {
	quint64 knownRevision = 0;
};

QByteArray encodeCatalogRequest(quint64 knownRevision);
QByteArray encodeCatalogResponse(const ServiceCatalog& catalog);
QByteArray encodeCatalogChanged(const ServiceCatalogChange& change);

std::optional<CatalogRequest> decodeCatalogRequest(const QJsonObject& body,
	QString* error = nullptr);
std::optional<ServiceCatalog> decodeCatalogResponse(const QJsonObject& body,
	QString* error = nullptr);
std::optional<ServiceCatalogChange> decodeCatalogChanged(const QJsonObject& body,
	QString* error = nullptr);

} // namespace CatalogMessages
