#include "Libs/Collab/catalog/catalog_messages.h"

#include <QJsonDocument>
#include <QJsonValue>

namespace {

constexpr int kProtocolVersion = 1;

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool checkEnvelope(const QJsonObject& body, const QString& expectedType,
	QString* error) {
	if (body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия сообщения каталога.");
		}
		return false;
	}
	const QString type = body.value(QStringLiteral("type")).toString();
	if (type != expectedType) {
		if (error) {
			*error = QStringLiteral("Ожидалось сообщение каталога %1, пришло %2.")
				.arg(expectedType, type);
		}
		return false;
	}
	return true;
}

} // namespace

QByteArray CatalogMessages::encodeCatalogRequest(quint64 knownRevision) {
	QJsonObject body;
	body.insert(QStringLiteral("knownRevision"),
		QJsonValue(static_cast<qint64>(knownRevision)));
	return encodeObject(QStringLiteral("catalog-request"), body);
}

QByteArray CatalogMessages::encodeCatalogResponse(const ServiceCatalog& catalog) {
	return encodeObject(QStringLiteral("catalog-response"), catalog.toJson());
}

QByteArray CatalogMessages::encodeCatalogChanged(const ServiceCatalogChange& change) {
	return encodeObject(QStringLiteral("catalog-changed"), change.toJson());
}

std::optional<CatalogMessages::CatalogRequest> CatalogMessages::decodeCatalogRequest(
	const QJsonObject& body, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("catalog-request"), error)) {
		return std::nullopt;
	}

	CatalogRequest request;
	const qint64 knownRevision = body.value(QStringLiteral("knownRevision")).toInteger(0);
	if (knownRevision < 0) {
		if (error) {
			*error = QStringLiteral("Ревизия каталога не может быть отрицательной.");
		}
		return std::nullopt;
	}
	request.knownRevision = static_cast<quint64>(knownRevision);
	return request;
}

std::optional<ServiceCatalog> CatalogMessages::decodeCatalogResponse(
	const QJsonObject& body, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("catalog-response"), error)) {
		return std::nullopt;
	}
	return ServiceCatalog::fromJson(body, error);
}

std::optional<ServiceCatalogChange> CatalogMessages::decodeCatalogChanged(
	const QJsonObject& body, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("catalog-changed"), error)) {
		return std::nullopt;
	}
	return ServiceCatalogChange::fromJson(body, error);
}
