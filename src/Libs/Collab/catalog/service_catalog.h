#pragma once
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVector>

#include <optional>

/// Изменение каталога: какие сервисы добавлены, убраны или обновлены.
struct ServiceCatalogChange {
	quint64 previousRevision = 0;
	quint64 revision = 0;
	QStringList added;
	QStringList removed;
	QStringList updated;

	bool isEmpty() const;
	QJsonObject toJson() const;
	static std::optional<ServiceCatalogChange> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

/// Каталог сервисов узла: ревизия и описания. Хранит сервисы по id.
class ServiceCatalog {
public:
	quint64 revision() const;
	QVector<ServiceDescriptor> services() const;
	std::optional<ServiceDescriptor> service(const QString& id) const;

	/// Добавить или обновить сервис; ревизия растёт только при изменении.
	bool addOrUpdate(const ServiceDescriptor& descriptor,
		ServiceCatalogChange* change = nullptr, QString* error = nullptr);
	bool remove(const QString& id, ServiceCatalogChange* change = nullptr);
	/// Заменить каталог целиком описанием из catalog-response.
	void replaceFrom(const ServiceCatalog& incoming);
	void clear();
	void setRevision(quint64 revision);

	QJsonObject toJson() const;
	static std::optional<ServiceCatalog> fromJson(const QJsonObject& object,
		QString* error = nullptr);

private:
	QMap<QString, ServiceDescriptor> entries;
	quint64 catalogRevision = 0;
};
