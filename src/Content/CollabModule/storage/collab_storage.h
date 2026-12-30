#pragma once
#include "Content/CollabModule/storage/i_collab_storage.h"

#include <QString>
#include <QPointer>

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
	bool loadAliasRecords(QVector<LocalAliasRecord>* records,
		QString* error = nullptr) const override;
	bool saveAlias(const QString& subject, const QString& alias,
		QString* error = nullptr) override;
	bool removeAlias(const QString& subject, QString* error = nullptr) override;
	bool loadParticipantColors(QHash<QString, int>* colors,
		QString* error = nullptr) const override;
	bool saveParticipantColor(const QString& subject, int color,
		QString* error = nullptr) override;
	bool loadPeerAccess(QHash<QString, PeerAccessRecord>* records,
		QString* error = nullptr) const override;
	bool savePeerAccess(const PeerAccessRecord& record,
		QString* error = nullptr) override;
	bool removePeerAccess(const QString& subject,
		QString* error = nullptr) override;
	bool loadRoles(const QString& serviceId,
		QHash<QString, ServiceRole>* roles,
		QString* error = nullptr) const override;
	bool saveRole(const QString& serviceId, const QString& subject,
		ServiceRole role, QString* error = nullptr) override;
	bool removeRole(const QString& serviceId, const QString& subject,
		QString* error = nullptr) override;
	bool appendAudit(const AuditEntry& entry, QString* error = nullptr) override;
	bool loadAudit(const QString& serviceId, int limit,
		QVector<AuditEntry>* entries, QString* error = nullptr) const override;
	bool saveInvite(const InviteRecord& invite,
		QString* error = nullptr) override;
	bool loadInvites(const QString& serviceId,
		QVector<InviteRecord>* invites, QString* error = nullptr) const override;
	bool revokeInvite(const QString& jti, QString* error = nullptr) override;
	bool consumeInvite(const QString& jti, const QString& subject, qint64 nowMs,
		QString* error = nullptr) override;
	bool loadInviteUses(const QString& serviceId,
		QVector<InviteUse>* uses, QString* error = nullptr) const override;
	bool saveAuthorityVote(const AuthorityVoteRecord& vote,
		QString* error = nullptr) override;
	bool loadAuthorityVote(const QString& serviceId,
		AuthorityVoteRecord* vote, QString* error = nullptr) const override;
	bool saveStandbySnapshot(const StandbySnapshotRecord& snapshot,
		QString* error = nullptr) override;
	bool loadStandbySnapshot(const QString& serviceId,
		StandbySnapshotRecord* snapshot, QString* error = nullptr) const override;
	bool removeStandbySnapshot(const QString& serviceId,
		QString* error = nullptr) override;

private:
	SQLiteConnection* connection(QString* error) const;
	void assignError(QString* error, const QString& message) const;
	void migrateLegacyPlaintext();

	QPointer<DatabasesService> databases;
	mutable QString errorText;
};
