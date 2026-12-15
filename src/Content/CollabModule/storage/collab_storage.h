#pragma once
#include "Content/CollabModule/storage/i_collab_storage.h"

#include <QString>

class DatabasesService;
class SQLiteConnection;

/// Сервисы узла в базе по умолчанию типа `collab` (data/collab.db).
class CollabStorage final : public ICollabStorage {
public:
	explicit CollabStorage(DatabasesService* databases);

	bool loadServices(QVector<ServiceDescriptor>* services,
		QString* error = nullptr) const override;
	bool saveService(const ServiceDescriptor& descriptor,
		QString* error = nullptr) override;
	bool removeService(const QString& id, QString* error = nullptr) override;
	bool loadAccessPolicy(const QString& serviceId, AccessPolicy* policy,
		QString* error = nullptr) const override;
	bool saveAccessPolicy(const QString& serviceId, const AccessPolicy& policy,
		QString* error = nullptr) override;
	bool loadAliases(QHash<QString, QString>* aliases,
		QString* error = nullptr) const override;
	bool saveAlias(const QString& subject, const QString& alias,
		QString* error = nullptr) override;
	bool removeAlias(const QString& subject, QString* error = nullptr) override;

private:
	SQLiteConnection* connection(QString* error) const;
	void assignError(QString* error, const QString& message) const;

	DatabasesService* databases = nullptr;
	mutable QString errorText;
};
