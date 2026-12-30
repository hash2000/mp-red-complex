#pragma once
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/access/audit_entry.h"
#include "Libs/Collab/access/service_role.h"
#include "Libs/Collab/invite/invite_token.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QHash>
#include <QString>
#include <QVector>

struct PeerAccessRecord {
	QString subject;
	QString displayName;
	QString decision;   ///< approved, revoked, banned
	qint64 updatedAt = 0;
};

struct LocalAliasRecord {
	QString subject;
	QString alias;
	qint64 updatedAt = 0;
	QString canonicalName;
	QString kind;
	QString target;
};

struct AuthorityVoteRecord {
	QString serviceId;
	quint64 maxSeenEpoch = 0;
	quint64 lastVotedEpoch = 0;
	QString votedCandidatePeerId;
	QString votedTermNonce;
	qint64 updatedAtMs = 0;
};

struct StandbySnapshotRecord {
	QString serviceId;
	QString mode = QStringLiteral("hot");
	quint64 epoch = 0;
	quint64 revision = 0;
	QJsonObject state;
	qint64 updatedAtMs = 0;
};

/// Хранилище сервисов узла. Реализация по умолчанию — CollabStorage (база
/// типа `collab`); тесты и будущие серверы могут подставить своё.
class ICollabStorage {
public:
	virtual ~ICollabStorage() = default;

	virtual bool loadServices(QVector<ServiceDescriptor>* services,
		QString* error = nullptr) const = 0;
	virtual bool saveService(const ServiceDescriptor& descriptor,
		QString* error = nullptr) = 0;
	virtual bool removeService(const QString& id,
		QString* error = nullptr) = 0;
	virtual bool loadAccessPolicy(const QString& serviceId, AccessPolicy* policy,
		QString* error = nullptr) const = 0;
	virtual bool saveAccessPolicy(const QString& serviceId,
		const AccessPolicy& policy, QString* error = nullptr) = 0;
	virtual bool loadAliases(QHash<QString, QString>* aliases,
		QString* error = nullptr) const = 0;
	virtual bool loadAliasRecords(QVector<LocalAliasRecord>* records,
		QString* error = nullptr) const = 0;
	virtual bool saveAlias(const QString& subject, const QString& alias,
		QString* error = nullptr) = 0;
	virtual bool removeAlias(const QString& subject,
		QString* error = nullptr) = 0;
	/// Цвет участника (номер в палитре темы) по субъекту.
	virtual bool loadParticipantColors(QHash<QString, int>* colors,
		QString* error = nullptr) const = 0;
	virtual bool saveParticipantColor(const QString& subject, int color,
		QString* error = nullptr) = 0;
	virtual bool loadPeerAccess(QHash<QString, PeerAccessRecord>* records,
		QString* error = nullptr) const = 0;
	virtual bool savePeerAccess(const PeerAccessRecord& record,
		QString* error = nullptr) = 0;
	virtual bool removePeerAccess(const QString& subject,
		QString* error = nullptr) = 0;
	virtual bool loadRoles(const QString& serviceId,
		QHash<QString, ServiceRole>* roles, QString* error = nullptr) const = 0;
	virtual bool saveRole(const QString& serviceId, const QString& subject,
		ServiceRole role, QString* error = nullptr) = 0;
	virtual bool removeRole(const QString& serviceId, const QString& subject,
		QString* error = nullptr) = 0;
	virtual bool appendAudit(const AuditEntry& entry,
		QString* error = nullptr) = 0;
	virtual bool loadAudit(const QString& serviceId, int limit,
		QVector<AuditEntry>* entries, QString* error = nullptr) const = 0;
	virtual bool saveInvite(const InviteRecord& invite,
		QString* error = nullptr) = 0;
	virtual bool loadInvites(const QString& serviceId,
		QVector<InviteRecord>* invites, QString* error = nullptr) const = 0;
	virtual bool revokeInvite(const QString& jti,
		QString* error = nullptr) = 0;
	virtual bool consumeInvite(const QString& jti, const QString& subject,
		qint64 nowMs, QString* error = nullptr) = 0;
	virtual bool loadInviteUses(const QString& serviceId,
		QVector<InviteUse>* uses, QString* error = nullptr) const = 0;

	/// Журнал голосования и резервные снимки шага 21: реализации по умолчанию
	/// безопасны для тестовых хранилищ без диска (переопределяются в CollabStorage).
	virtual bool saveAuthorityVote(const AuthorityVoteRecord& vote,
		QString* error = nullptr) {
		Q_UNUSED(vote);
		Q_UNUSED(error);
		return true;
	}
	virtual bool loadAuthorityVote(const QString& serviceId,
		AuthorityVoteRecord* vote, QString* error = nullptr) const {
		Q_UNUSED(serviceId);
		Q_UNUSED(vote);
		Q_UNUSED(error);
		return false;
	}
	virtual bool saveStandbySnapshot(const StandbySnapshotRecord& snapshot,
		QString* error = nullptr) {
		Q_UNUSED(snapshot);
		Q_UNUSED(error);
		return true;
	}
	virtual bool loadStandbySnapshot(const QString& serviceId,
		StandbySnapshotRecord* snapshot, QString* error = nullptr) const {
		Q_UNUSED(serviceId);
		Q_UNUSED(snapshot);
		Q_UNUSED(error);
		return false;
	}
	virtual bool removeStandbySnapshot(const QString& serviceId,
		QString* error = nullptr) {
		Q_UNUSED(serviceId);
		Q_UNUSED(error);
		return true;
	}
};
