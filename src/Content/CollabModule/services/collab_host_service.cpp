#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/board/board_crdt_state.h"
#include "Libs/Collab/chat/chat_journal.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/storage/board_database_storage.h"
#include "Content/CollabModule/storage/collab_replica_storage.h"
#include "Content/CollabModule/storage/collab_media_store.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Collab/access/access_messages.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/access/room_board_rules.h"
#include <QRegularExpression>
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/authority/authority_election.h"
#include "Libs/Collab/authority/authority_messages.h"
#include "Libs/Collab/authority/authority_util.h"
#include "Libs/Collab/authority/authority_voter.h"
#include "Libs/Collab/fanout/fanout_messages.h"
#include "Libs/Collab/fanout/fanout_router.h"
#include "Libs/Collab/board/board_messages.h"
#include "Libs/Collab/board/board_replica.h"
#include "Libs/Collab/invite/invite_messages.h"
#include "Libs/Collab/locks/lock_messages.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/Resources/resources.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/net_types.h"
#include "Libs/Diag/metrics/metrics_service.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPair>
#include <QPointer>

#include <algorithm>

#include <QDateTime>
#include <QElapsedTimer>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QEventLoop>
#include <QSet>
#include <QStandardPaths>
#include <QNetworkInterface>
#include <QTimer>
#include <QUuid>
#include <QRegularExpression>

#include <utility>

namespace {

constexpr ChannelId kControlChannel = 0;
constexpr ChannelId kAssetsChannel = 2;
constexpr qint64 kMediaChunkRawBytes = 32 * 1024;
constexpr qint64 kMediaPushImageMaxBytes = 512 * 1024;
constexpr qint64 kHistoryMediaPushBudget = 8 * 1024 * 1024;
constexpr qint64 kMediaTransferTtlMs = 120000;
constexpr qint64 kMediaRequestThrottleMs = 3000;
constexpr const char* kGuestChatService = "__guest-room__";

bool parseInviteAddress(const QString& text, QHostAddress* host, quint16* port) {
	const QString trimmed = text.trimmed();
	const int separator = trimmed.lastIndexOf(QLatin1Char(':'));
	if (separator <= 0 || separator >= trimmed.size() - 1) {
		return false;
	}
	QString hostPart = trimmed.left(separator).trimmed();
	if (hostPart.startsWith(QLatin1Char('[')) && hostPart.endsWith(QLatin1Char(']'))) {
		hostPart = hostPart.mid(1, hostPart.size() - 2);
	}
	bool ok = false;
	const quint16 parsedPort = trimmed.mid(separator + 1).toUShort(&ok);
	QHostAddress parsedHost;
	if (!ok || parsedPort == 0 || !parsedHost.setAddress(hostPart)) {
		return false;
	}
	*host = parsedHost;
	*port = parsedPort;
	return true;
}

bool sameInviteAddress(const QHostAddress& a, const QHostAddress& b) {
	if (a == b) {
		return true;
	}
	return a.isLoopback() && b.isLoopback();
}

QString cleanMediaMime(const QString& value) {
	if (value.size() < 3 || value.size() > 80) {
		return QStringLiteral("application/octet-stream");
	}
	for (const QChar ch : value) {
		const bool ok = (ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
			|| (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'))
			|| (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
			|| ch == QLatin1Char('/') || ch == QLatin1Char('+')
			|| ch == QLatin1Char('-') || ch == QLatin1Char('.');
		if (!ok) {
			return QStringLiteral("application/octet-stream");
		}
	}
	return value.toLower();
}

bool isStickerOnlyText(const QString& text) {
	static const QRegularExpression pattern(
		QStringLiteral("^:([A-Za-z0-9_./+\\-]{1,120}):$"));
	return pattern.match(text.trimmed()).hasMatch();
}

QString disconnectReasonName(DisconnectReason reason) {
	switch (reason) {
	case DisconnectReason::LocalRequest:
		return QStringLiteral("LocalRequest");
	case DisconnectReason::RemoteRequest:
		return QStringLiteral("RemoteRequest");
	case DisconnectReason::Timeout:
		return QStringLiteral("Timeout");
	case DisconnectReason::HandshakeFailed:
		return QStringLiteral("HandshakeFailed");
	case DisconnectReason::TransportError:
		return QStringLiteral("TransportError");
	case DisconnectReason::ProtocolError:
		return QStringLiteral("ProtocolError");
	}
	return QStringLiteral("Unknown");
}

} // namespace

class CollabHostService::Private {
public:
	struct DocumentRuntime {
		std::unique_ptr<TextReplica> text;
		std::unique_ptr<WhiteboardReplica> board;
		std::unique_ptr<BoardReplica> boardState;

		DocumentRuntime(CollabHostService* q, const QString& serviceId,
			const QString& documentId) {
			const QString replicaId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			text = std::make_unique<TextReplica>(replicaId);
			board = std::make_unique<WhiteboardReplica>(replicaId);
			boardState = std::make_unique<BoardReplica>();
			text->setChangedCallback([q, serviceId, documentId] {
				q->notifyServiceDocumentChanged(serviceId, documentId);
			});
			board->setChangedCallback([q, serviceId, documentId] {
				q->notifyServiceDocumentChanged(serviceId, documentId);
			});
		}
	};

	struct ServiceRuntime {
		QString serviceId;
		bool hosting = false;
		bool isLeader = false;
		PeerId hostPeer;
		QHash<QString, std::shared_ptr<DocumentRuntime>> documents;
		QSet<PeerId> peers;
	};

	struct AuthorityTermState {
		AuthorityVoter voter;
		bool voterLoaded = false;
		QStringList knownMembers;
		QJsonObject memberEndpoints;
		AuthorityElection campaign;
		bool campaignActive = false;
		QString lastSelfVotedNonce;
		qint64 lastClaimSendMs = 0;
		qint64 lastConnectAttemptMs = 0;
		qint64 fastElectionAtMs = 0;
		qint64 nextCycleAllowedMs = 0;
		qint64 failoverStartedMs = 0;
		qint64 lastCheckpointMs = 0;
		QHash<PeerId, QString> standbyPeerModes;
		bool draining = false;
		bool transferActive = false;
		QString transferKind;
		QString transferTargetPeer;
		quint64 transferBaseEpoch = 0;
		qint64 transferStartedMs = 0;
		quint64 pendingPrepareEpoch = 0;
		QString pendingPrepareKind;
		qint64 pendingPrepareReceivedMs = 0;
	};

	struct StandbyOfferState {
		PeerId hostPeer;
		QString mode = QStringLiteral("hot");
		quint64 epoch = 0;
	};

	struct HandbackOfferState {
		PeerId requesterPeer;
		QString ownerUserHash;
		quint64 epoch = 0;
		qint64 receivedMs = 0;
	};

	struct RebindState {
		PeerId targetLeader;
		QString endpoint;
		QString reason;
		QStringList documentIds;
		bool rightsReceived = false;
		bool stateReceived = false;
		qint64 startedMs = 0;
		qint64 lastJoinSentMs = 0;
	};

	struct PresenceEntry {
		CollabPresence presence;
		qint64 receivedAtMs = 0;
	};

	struct IncomingMedia {
		QString mime;
		qint64 totalSize = 0;
		int count = 0;
		QVector<QByteArray> parts;
		QVector<bool> received;
		int receivedCount = 0;
		qint64 receivedBytes = 0;
		qint64 updatedAtMs = 0;
	};

	Private(CollabHostService* q, CollabNetworkService* network, UsersService* users,
		std::unique_ptr<ICollabStorage> storage, CollabNamesService* names,
		DatabasesService* databases)
		: q(q)
		, network(network)
		, users(users)
		, storage(std::move(storage))
		, names(names)
		, databases(databases)
		, mediaRetryTimer(std::make_unique<QTimer>()) {
		mediaRetryTimer->setInterval(3500);
		QObject::connect(mediaRetryTimer.get(), &QTimer::timeout, q,
			[this] { retryMissingMedia(); });
		mediaRetryTimer->start();
		monotonicClock.start();
	}

	CollabHostService* q = nullptr;
	QPointer<CollabNetworkService> network;
	QPointer<UsersService> users;
	std::unique_ptr<ICollabStorage> storage;
	QPointer<CollabNamesService> names;
	DatabasesService* databases = nullptr;
	mutable QHash<QString, std::shared_ptr<ChatJournal>> chatJournals;
	ServiceCatalog localCatalog;
	ServiceCatalog advertisedCatalog;
	QHash<PeerId, ServiceCatalog> remoteCatalogs;
	QHash<QString, std::shared_ptr<ServiceRuntime>> runtimes;
	QHash<QString, AccessPolicy> policies;
	QHash<QString, QHash<QString, ServiceRole>> roles;
	QHash<QString, QHash<PeerId, PendingGuest>> pendingGuests;
	QHash<PeerId, ServerGuest> serverGuestList;
	QSet<PeerId> lobbyApproved;
	QHash<PeerId, QString> peerUsers;
	QHash<QString, PeerAccessRecord> peerAccess;
	/// Цвета участников: номер в палитре темы, закреплённый за субъектом.
	QHash<QString, int> participantColors;
	QHash<QString, EffectiveRights> guestRights;
	QHash<QString, QHash<PeerId, PresenceEntry>> presences;
	QHash<QString, quint64> personalBoardRevisions;
	QHash<QString, quint64> localPresenceSeq;
	LockRegistry lockRegistry;
	CollabMediaStore* mediaStore = nullptr;
	QPointer<StickerPackService> stickerPacks;
	mutable std::unique_ptr<CollabMediaStore> ownedMediaStore;
	QHash<QString, IncomingMedia> incomingMedia;
	QHash<QString, qint64> lastMediaRequests;
	QHash<QString, qint64> lastMediaServes;
	mutable QHash<QString, QString> missingChatMedia;
	mutable QHash<QString, qint64> missingChatMediaSince;
	std::unique_ptr<QTimer> mediaRetryTimer;

	void retryMissingMedia() {
		if (missingChatMedia.isEmpty()) {
			return;
		}
		auto* store = ensureMediaStore();
		if (!store) {
			return;
		}
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const auto pending = missingChatMedia;
		for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
			const QString hash = it.key();
			if (store->has(hash) || now - missingChatMediaSince.value(hash, now)
				> kMediaTransferTtlMs) {
				missingChatMediaSince.remove(hash);
				missingChatMedia.remove(hash);
				continue;
			}
			q->requestMedia(hash, it.value(), nullptr);
		}
	}
	/// Ожидающие скачивания чужие стикеры (sha256 -> вложение сообщения) для
	/// сохранения в пак downloads после прихода медиа-чанков.
	mutable QHash<QString, QJsonObject> pendingDownloadStickers;
	mutable QSet<QString> downloadStickerChecked;
	mutable QPointer<CollabMediaStore> watchedMediaStore;
	QHash<QString, quint64> localLockSeq;
	QHash<QString, AuthorityState> authorityStates;
	QHash<QString, ServiceDescriptor> standbyDescriptors;
	QHash<QString, AccessPolicy> standbyPolicies;
	AuthorityTimings authorityTimings;
	QElapsedTimer monotonicClock;
	QTimer* heartbeatTimerPtr = nullptr;
	QTimer* failureTimerPtr = nullptr;
	QHash<QString, AuthorityTermState> authorityTerms;
	QHash<QString, StandbyOfferState> pendingStandbyOffers;
	QHash<QString, HandbackOfferState> pendingHandbacks;
	QHash<QString, RebindState> rebinds;
	QHash<QString, QSet<QString>> preApprovedMemberSubjects;
	QHash<QString, QStringList> standbyMemberSubjects;
	QHash<QString, QString> acceptedStandbyModes;
	QHash<QString, ServiceDescriptor> lastKnownDescriptors;
	QHash<QString, QVariantMap> publishedAuthorityMaps;
	QHash<PeerId, IdentityCard> sessionCards;
	QHash<PeerId, quint16> peerListenPorts;
	struct ServiceFanoutState {
		FanoutRouter router;
		quint64 epoch = 0;
		quint64 builtEpoch = 0;
		bool builtOnce = false;
		bool localActive = false;
		bool wasTreeActive = false;
		bool dirty = false;
		qint64 lastBuildMs = 0;
		QSet<QString> movedChildren;
		QHash<QString, QString> endpoints;
		QHash<QString, bool> relayConsent;
		QHash<QString, qint64> lastAttachSentMs;
		quint64 rootPresenceCopies = 0;
	};
	QHash<QString, ServiceFanoutState> fanoutStates;
	qint64 lastFanoutTickMs = 0;
	QHash<PeerId, QString> peerUserHashByPeer;
	int lockTick = 0;
	QString lastError;
	bool shuttingDown = false;

	void loadFromStorage() {
		if (!storage) {
			return;
		}
		QVector<ServiceDescriptor> loaded;
		QString error;
		if (!storage->loadServices(&loaded, &error)) {
			lastError = error;
			return;
		}
		for (const auto& descriptor : loaded) {
			localCatalog.addOrUpdate(descriptor);
			QHash<QString, ServiceRole> loadedRoles;
			QString roleError;
			if (storage->loadRoles(descriptor.id, &loadedRoles, &roleError)) {
				roles.insert(descriptor.id, loadedRoles);
			}
		}
		if (!storage->loadPeerAccess(&peerAccess, &error)) {
			qWarning() << "CollabHostService: peer access load failed:" << error;
		}
		if (!storage->loadParticipantColors(&participantColors, &error)) {
			qWarning() << "CollabHostService: participant colors load failed:" << error;
		}
	}

	void metricCounter(const char* name, qint64 delta = 1) {
		if (auto* metrics = MetricsService::active()) {
			metrics->addCounter(QString::fromLatin1(name), delta);
		}
	}

	void recordAudit(const QString& serviceId, const QString& action,
		const QString& target, const QString& details) {
		if (!storage || shuttingDown) {
			return;
		}
		AuditEntry entry;
		entry.serviceId = serviceId;
		entry.actor = localSubject();
		entry.action = action;
		entry.target = target;
		entry.details = details;
		entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
		QString error;
		if (!storage->appendAudit(entry, &error)) {
			qWarning() << "CollabHostService: audit write failed:" << error;
		}
	}

	void metricGauge(const char* name, double value) {
		if (auto* metrics = MetricsService::active()) {
			metrics->setGauge(QString::fromLatin1(name), value);
		}
	}

	void refreshMetricGauges() {
		metricGauge("redcomplex.collab.services", localCatalog.services().size());
		metricGauge("redcomplex.collab.peers",
			network ? network->peers().size() : 0);
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		metricGauge("redcomplex.collab.locks.held", lockRegistry.leases(now).size());
		double policyRevision = 0.0;
		for (const auto& descriptor : localCatalog.services()) {
			policyRevision = qMax(policyRevision,
				static_cast<double>(policies.value(descriptor.id).revision()));
		}
		metricGauge("redcomplex.collab.policy.revision", policyRevision);
		qint64 activeRelays = 0;
		for (auto it = fanoutStates.constBegin(); it != fanoutStates.constEnd(); ++it) {
			if (isLocalActiveLeader(it.key()) && it.value().router.isTreeActive()) {
				activeRelays += it.value().router.relayIds().size();
			}
		}
		metricGauge("redcomplex.collab.fanout.relays", activeRelays);
		metricGauge("redcomplex.collab.net.relayed",
			network ? network->relayedSessionCount() : 0);
		const auto natInfo = network ? network->natMapping() : NatMappingInfo{};
		metricGauge("redcomplex.collab.nat.mapped", natInfo.mapped ? 1.0 : 0.0);
		metricGauge("redcomplex.collab.nat.cgnat", natInfo.cgnatOrDoubleNat ? 1.0 : 0.0);
	}

	quint64 policyRevisionFor(const QString& serviceId) const {
		const auto it = policies.constFind(serviceId);
		return it == policies.constEnd() ? 0 : it->revision();
	}

	QVector<RightDeclaration> declarationsForDescriptor(
		const ServiceDescriptor& descriptor) const {
		QVector<RightDeclaration> result;
		result = DocumentRights::declarationsFor(
			descriptor.document.documentClass);
		if (result.isEmpty()) {
			result = DocumentRights::declarationsFor(QString());
		}
		return result;
	}

	QString chatStorageId(const QString& serviceId) const {
		ServiceDescriptor descriptor;
		const auto local = localCatalog.service(serviceId);
		if (local) {
			descriptor = *local;
		}
		else if (standbyDescriptors.contains(serviceId)) {
			descriptor = standbyDescriptors.value(serviceId);
		}
		else {
			return serviceId;
		}
		if (descriptor.document.documentClass
				== QStringLiteral("Content.Collab.CollabChatDocument")
			&& !descriptor.document.storageRef.isEmpty()) {
			return descriptor.document.storageRef;
		}
		return serviceId;
	}

	const ServiceDocument* findDocument(const ServiceDescriptor& descriptor,
		const QString& documentId) const {
		if (descriptor.document.id.isEmpty()) {
			return nullptr;
		}
		if (documentId.isEmpty() || descriptor.document.id == documentId) {
			return &descriptor.document;
		}
		return nullptr;
	}

	EffectiveRights ownerRights(const ServiceDescriptor& descriptor,
		const AccessPolicy& policy,
		const QVector<RightDeclaration>& declarations) const {
		return RoomBoardRules::ownerRights(descriptor, policy, declarations);

	}

	void loadPolicies() {
		if (!storage) {
			return;
		}
		for (const auto& descriptor : localCatalog.services()) {
			AccessPolicy policy;
			QString error;
			if (!storage->loadAccessPolicy(descriptor.id, &policy, &error)) {
				lastError = error;
				policies.insert(descriptor.id, AccessPolicy{});
				continue;
			}
			if (!policy.validate(declarationsForDescriptor(descriptor), &error)) {
				lastError = error;
				policies.insert(descriptor.id, AccessPolicy{});
				continue;
			}
			policies.insert(descriptor.id, policy);
		}
	}

	std::optional<EffectiveRights> rightsForSubject(const QString& serviceId,
		const QString& subject, const QString& documentId = {},
		const QString& itemId = {}) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return std::nullopt;
		}
		return RoomBoardRules::rightsForSubject(*descriptor, policies.value(serviceId),
			subject, documentId, itemId);

	}

	QString bareSubject(const QString& subject) const {
		return subject.startsWith(QStringLiteral("user:"))
			? subject.mid(5) : subject;
	}

	bool isOwnerSubject(const ServiceDescriptor& descriptor,
		const QString& subject) const {
		return RoomBoardRules::isOwnerSubject(descriptor, subject);

	}

	bool isTrustedSubject(const QString& serviceId, const QString& subject) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		if (isOwnerSubject(*descriptor, subject)) {
			return true;
		}
		if (roles.value(serviceId).contains(subject)) {
			return true;
		}
		return descriptor->authority.successors.contains(subject)
			|| descriptor->authority.successors.contains(bareSubject(subject));
	}

	bool allowedByRights(const EffectiveRights& rights, const QString& key,
		const QString& itemId) const {
		return RoomBoardRules::allowedByRights(rights, key, itemId);

	}

	QString remoteDocumentClass(const QString& serviceId, const QString& documentId) const {
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return {};
		}
		const auto remote = remoteCatalogs.constFind(runtime->hostPeer);
		if (remote == remoteCatalogs.constEnd()) {
			return {};
		}
		const auto descriptor = remote->service(serviceId);
		if (!descriptor) {
			return {};
		}
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		return document ? document->documentClass : QString();
	}

	bool canLocalEdit(const QString& serviceId, const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (descriptor) {
			const QString subject = (users && !users->currentUserHash().isEmpty())
				? users->currentUserHash() : descriptor->owner;
			const ServiceDocument* document = findDocument(*descriptor, documentId);
			const QString key = DocumentRights::editKey(
				document ? document->documentClass : QString());
			const auto rights = rightsForSubject(serviceId, subject, documentId);
			return rights && allowedByRights(*rights, key, QString());
		}
		const auto cached = guestRights.constFind(serviceId);
		if (cached == guestRights.constEnd()) {
			return false;
		}
		const QString key = DocumentRights::editKey(
			remoteDocumentClass(serviceId, documentId));
		return allowedByRights(*cached, key, QString());
	}

	bool canPeerEdit(const PeerId& peer, const QString& serviceId,
		const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		return RoomBoardRules::canEdit(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId);

	}

	bool canPeerView(const PeerId& peer, const QString& serviceId,
		const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		return RoomBoardRules::canView(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId);

	}

	QString editKeyFor(const QString& serviceId, const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return DocumentRights::editKey(remoteDocumentClass(serviceId, documentId));
		}
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		return DocumentRights::editKey(document ? document->documentClass : QString());
	}

	QString viewKeyFor(const QString& serviceId, const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return DocumentRights::viewKey(remoteDocumentClass(serviceId, documentId));
		}
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		return DocumentRights::viewKey(document ? document->documentClass : QString());
	}

	static QString presenceKey(const QString& serviceId, const QString& documentId) {
		return serviceId + QLatin1Char('\n') + documentId;
	}

	static QString presenceService(const QString& key) {
		const int separator = key.indexOf(QLatin1Char('\n'));
		return separator >= 0 ? key.left(separator) : key;
	}

	static QString presenceDocument(const QString& key) {
		const int separator = key.indexOf(QLatin1Char('\n'));
		return separator >= 0 ? key.mid(separator + 1) : QString();
	}

	bool optionBool(const char* name, bool fallback) const {
		if (network) {
			const auto context = network->globalContext();
			if (context) {
				return context->variable(QString::fromLatin1(name), fallback).toBool();
			}
		}
		return fallback;
	}

	bool canLocalView(const QString& serviceId, const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (descriptor) {
			const QString subject = (users && !users->currentUserHash().isEmpty())
				? users->currentUserHash() : descriptor->owner;
			const ServiceDocument* document = findDocument(*descriptor, documentId);
			const QString key = DocumentRights::viewKey(
				document ? document->documentClass : QString());
			const auto rights = rightsForSubject(serviceId, subject, documentId);
			return rights && allowedByRights(*rights, key, QString());
		}
		const auto cached = guestRights.constFind(serviceId);
		if (cached == guestRights.constEnd()) {
			return false;
		}
		const QString key = DocumentRights::viewKey(
			remoteDocumentClass(serviceId, documentId));
		return allowedByRights(*cached, key, QString());
	}

	void relayPresence(const QString& serviceId, const QString& documentId,
		const CollabPresence& presence, const PeerId& sender) {
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime || !runtime->hosting) {
			return;
		}
		if (isLeaderFanoutTreeActive(serviceId)
			&& relayPresenceTree(serviceId, documentId, presence)) {
			return;
		}
		const bool aoi = optionBool(SystemOptions::kCollabPresenceAoi, true);
		const QByteArray payload = CollabMessages::encodePresence(
			presence, serviceId, documentId);
		const QString key = presenceKey(serviceId, documentId);
		const auto entries = presences.constFind(key);
		for (const auto& peer : runtime->peers) {
			if (peer == sender) {
				continue;
			}
			if (!canPeerView(peer, serviceId, documentId)) {
				continue;
			}
			if (aoi && entries != presences.constEnd()) {
				const auto viewer = entries.value().constFind(peer);
				if (viewer != entries.value().constEnd()
					&& !viewer.value().presence.view.isNull()
					&& !viewer.value().presence.view.isEmpty()
					&& !viewer.value().presence.view.contains(presence.boardCursor)) {
					continue;
				}
			}
			sendToChannel(peer, kCollabPresenceChannel, payload);
			if (isLocalActiveLeader(serviceId)) {
				fanoutStates[serviceId].rootPresenceCopies++;
			}
		}
	}

	void handlePresenceMessage(const PeerId& peer, const QByteArray& payload) {
		QString error;
		const auto message = CollabMessages::decode(payload, &error);
		if (!message) {
			return;
		}
		const QString serviceId = message->body.value(QStringLiteral("service")).toString();
		const QString documentId = message->body.value(QStringLiteral("doc")).toString();
		if (serviceId.isEmpty() || documentId.isEmpty()) {
			return;
		}
		ServiceRuntime* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return;
		}

		CollabPresence incoming = CollabPresence::fromJson(message->body);
		const QString key = presenceKey(serviceId, documentId);
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		QHash<PeerId, PresenceEntry>& entries = presences[key];
		if (runtime->hosting) {
			if (!canPeerView(peer, serviceId, documentId)) {
				return;
			}
			const auto existing = entries.constFind(peer);
			if (existing != entries.constEnd() && incoming.seq != 0
				&& incoming.seq <= existing.value().presence.seq) {
				metricCounter("redcomplex.collab.presence.dropped");
				return;
			}
			const PeerId canonicalSender = normalizePeerId(peer);
			incoming.peerId = QString::fromLatin1(canonicalSender);
			incoming.name.clear();
			incoming.color.clear();
			incoming.doc = documentId;
			entries.insert(canonicalSender, PresenceEntry{ incoming, now });
			metricCounter("redcomplex.collab.presence.messages");
			q->notifyPresenceChanged(serviceId, documentId);
			relayPresence(serviceId, documentId, incoming, canonicalSender);
		}
		else {
			// Напрямую от участника принимаем только транспортный peer сессии;
			// поле peer в JSON доверяем только в кадрах, ретранслированных ведущим.
			const PeerId senderPeer = normalizePeerId(peer);
			const PeerId hostPeer = normalizePeerId(runtime->hostPeer);
			PeerId origin = senderPeer;
			if (!hostPeer.isEmpty() && senderPeer == hostPeer) {
				const PeerId confirmed = normalizePeerId(incoming.peerId.toLatin1());
				if (!confirmed.isEmpty()) {
					origin = confirmed;
				}
			}
			const auto existing = entries.constFind(origin);
			if (existing != entries.constEnd() && incoming.seq != 0
				&& incoming.seq <= existing.value().presence.seq) {
				metricCounter("redcomplex.collab.presence.dropped");
				return;
			}
			incoming.peerId = QString::fromLatin1(origin);
			incoming.name.clear();
			incoming.color.clear();
			incoming.doc = documentId;
			entries.insert(origin, PresenceEntry{ incoming, now });
			metricCounter("redcomplex.collab.presence.messages");
			q->notifyPresenceChanged(serviceId, documentId);
		}
	}

	void expirePresence() {
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		QSet<QString> changed;
		int removed = 0;
		for (auto it = presences.begin(); it != presences.end();) {
			for (auto entry = it.value().begin(); entry != it.value().end();) {
				if (now - entry.value().receivedAtMs > 5000) {
					entry = it.value().erase(entry);
					changed.insert(it.key());
					removed++;
				}
				else {
					++entry;
				}
			}
			if (it.value().isEmpty()) {
				it = presences.erase(it);
			}
			else {
				++it;
			}
		}
		for (const auto& key : changed) {
			q->notifyPresenceChanged(presenceService(key), presenceDocument(key));
		}
		if (removed > 0) {
			metricCounter("redcomplex.collab.presence.dropped", removed);
		}
	}

	QSet<QString> clearPresences() {
		QSet<QString> keys;
		for (auto it = presences.constBegin(); it != presences.constEnd(); ++it) {
			keys.insert(it.key());
		}
		presences.clear();
		localPresenceSeq.clear();
		return keys;
	}

	void removePeerPresence(const PeerId& peer) {
		QSet<QString> changed;
		for (auto it = presences.begin(); it != presences.end();) {
			if (it.value().remove(peer) > 0) {
				changed.insert(it.key());
			}
			if (it.value().isEmpty()) {
				it = presences.erase(it);
			}
			else {
				++it;
			}
		}
		for (const auto& key : changed) {
			q->notifyPresenceChanged(presenceService(key), presenceDocument(key));
		}
	}

	void removeServicePresence(const QString& serviceId) {
		QSet<QString> changed;
		for (auto it = presences.begin(); it != presences.end();) {
			if (presenceService(it.key()) == serviceId) {
				changed.insert(it.key());
				it = presences.erase(it);
			}
			else {
				++it;
			}
		}
		for (auto it = localPresenceSeq.begin(); it != localPresenceSeq.end();) {
			if (presenceService(it.key()) == serviceId) {
				it = localPresenceSeq.erase(it);
			}
			else {
				++it;
			}
		}
		for (const auto& key : changed) {
			q->notifyPresenceChanged(presenceService(key), presenceDocument(key));
		}
	}

	static QString lockItemKey(const QString& documentId, const QString& itemId) {
		return documentId + QLatin1Char('\x1f') + itemId;
	}

	static QString lockDocument(const QString& itemKey) {
		const int separator = itemKey.indexOf(QLatin1Char('\x1f'));
		return separator >= 0 ? itemKey.left(separator) : QString();
	}

	static QString lockItem(const QString& itemKey) {
		const int separator = itemKey.indexOf(QLatin1Char('\x1f'));
		return separator >= 0 ? itemKey.mid(separator + 1) : itemKey;
	}

	QString localHolder() const {
		return network
			? QString::fromLatin1(network->localPeerId().toHex()) : QString();
	}

	bool canPeerItemKey(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QString& key,
		const QString& itemId = {}) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		return RoomBoardRules::canItemKey(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, key, itemId);

	}

	bool canPeerCreateKind(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QString& kind) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		return RoomBoardRules::canCreateKind(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, kind);

	}

	static QHash<QString, QJsonObject> boardItemsById(const QJsonObject& state) {
		QHash<QString, QJsonObject> result;
		const QJsonArray items = state.value(QStringLiteral("items")).toArray();
		for (const auto& value : items) {
			const QJsonObject item = value.toObject();
			const QString id = item.value(QStringLiteral("id")).toString();
			if (!id.isEmpty()) {
				result.insert(id, item);
			}
		}
		return result;
	}

	QString primaryDocumentId(const QString& serviceId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (descriptor && !descriptor->document.id.isEmpty()) {
			return descriptor->document.id;
		}
		const ServiceRuntime* runtime = runtimeFor(serviceId);
		if (runtime && !runtime->documents.isEmpty()) {
			return runtime->documents.constBegin().key();
		}
		return {};
	}

	bool canPeerPerformBoardOp(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QString& type,
		const QJsonObject& payload, QString* deniedKey) const {
		const auto descriptor = localCatalog.service(serviceId);
		const ServiceRuntime* runtime = runtimeFor(serviceId);
		if (!descriptor || !runtime) {
			if (deniedKey) {
				*deniedKey = QStringLiteral("board.card.content.edit");
			}
			return false;
		}
		QJsonObject currentBoardState;
		bool legacyShapeExists = false;
		const auto docIt = runtime->documents.constFind(documentId);
		if (docIt != runtime->documents.constEnd() && docIt.value()) {
			if (docIt.value()->boardState) {
				currentBoardState = docIt.value()->boardState->state();
			}
			if (docIt.value()->board) {
				const QString shapeId = payload.value(QStringLiteral("shape"))
					.toObject().value(QStringLiteral("id")).toString();
				for (const auto& shape : docIt.value()->board->shapes()) {
					if (shape.id == shapeId) {
						legacyShapeExists = true;
						break;
					}
				}
			}
		}
		return RoomBoardRules::canPerformBoardOp(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, currentBoardState, legacyShapeExists,
			type, payload, deniedKey);

	}

	bool canPeerModifyBoardItem(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QJsonObject& oldItem,
		const QJsonObject& newItem, QString* deniedKey) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		return RoomBoardRules::canModifyBoardItem(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, oldItem, newItem, deniedKey);

	}

	QJsonObject projectBoardItemForPeer(const PeerId& peer, const QString& serviceId,
		const QString& documentId, QJsonObject item) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return item;
		}
		return RoomBoardRules::projectBoardItem(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, item);

	}

	QJsonObject projectBoardStateForPeer(const PeerId& peer,
		const QString& serviceId, const QString& documentId,
		const QJsonObject& state) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return state;
		}
		return RoomBoardRules::projectBoardState(*descriptor, policies.value(serviceId),
			peerUsers.value(peer), documentId, state);

	}

	ReplicaOp projectReplicaOpForPeer(const PeerId& peer,
		const QString& serviceId, const QString& documentId,
		const ReplicaOp& op) const {
		if (op.type != QLatin1String("add")) {
			return op;
		}
		ReplicaOp projected = op;
		QJsonObject payload = projected.payload;
		QJsonObject item = payload.value(QStringLiteral("item")).toObject();
		if (!item.isEmpty()) {
			item = projectBoardItemForPeer(peer, serviceId, documentId, item);
			payload.insert(QStringLiteral("item"), item);
			projected.payload = payload;
		}
		return projected;
	}

	bool canPeerSteal(const PeerId& peer, const QString& serviceId,
		const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		const QString subject = peerUsers.value(peer);
		const auto rights = rightsForSubject(serviceId,
			subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
		return rights && rights->allowed(QStringLiteral("board.lock.steal"), false);
	}

	void sendLockToPeers(const QString& serviceId, const QByteArray& payload) {
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime || !runtime->hosting) {
			return;
		}
		for (const auto& peer : runtime->peers) {
			sendToChannel(peer, kCollabDocumentChannel, payload);
		}
	}

	void sendLockDenied(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QString& itemId, const QString& holder,
		qint64 remainingMs, const QString& reason) {
		metricCounter("redcomplex.collab.denied");
		sendToChannel(peer, kCollabDocumentChannel, LockMessages::encodeDenied(
			serviceId, documentId, itemId, holder, remainingMs, reason));
	}

	void handleLockMessage(const PeerId& peer, const QString& type,
		const QJsonObject& body) {
		QString error;
		const auto message = LockMessages::fromDecoded(type, body, &error);
		if (!message) {
			return;
		}
		ServiceRuntime* runtime = runtimeFor(message->service);
		if (!runtime) {
			return;
		}
		const QString key = lockItemKey(message->document, message->item);
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const QString sender = QString::fromLatin1(peer.toHex());

		if (runtime->hosting) {
			if (type == QStringLiteral("lock-request")) {
				const QString intentKey = body.value(QStringLiteral("key")).toString();
				const QStringList allowedIntentKeys = {
					QStringLiteral("board.card.move"),
					QStringLiteral("board.card.resize"),
					QStringLiteral("board.card.title.edit"),
					QStringLiteral("board.card.content.edit") };
				bool lockAllowed = false;
				if (allowedIntentKeys.contains(intentKey)) {
					lockAllowed = canPeerItemKey(peer, message->service,
						message->document, intentKey, message->item);
				}
				else {
					const QString editKey = editKeyFor(message->service,
						message->document);
					if (editKey.startsWith(QStringLiteral("board."))) {
						for (const QString& candidate : allowedIntentKeys) {
							if (canPeerItemKey(peer, message->service,
								message->document, candidate, message->item)) {
								lockAllowed = true;
								break;
							}
						}
					}
					else {
						lockAllowed = canPeerItemKey(peer, message->service,
							message->document, editKey, message->item);
					}
				}
				if (!lockAllowed) {
					sendLockDenied(peer, message->service, message->document,
						message->item, QString(), 0,
						QStringLiteral("Нет права на редактирование."));
					return;
				}
				const auto outcome = lockRegistry.acquire(message->service, key,
					sender, message->seq, now);
				if (outcome.status == LockStatus::Granted) {
					sendLockToPeers(message->service, LockMessages::encodeGranted(
						message->service, message->document, message->item, sender,
						outcome.lease.seq, outcome.remainingMs));
					q->notifyLocksChanged(message->service, message->document);
				}
				else {
					sendLockDenied(peer, message->service, message->document,
						message->item, outcome.lease.holder, outcome.remainingMs,
						QStringLiteral("Объект уже редактируется."));
					// Клиент мог считать элемент свободным — сообщаем, что его
					// представление об аренде устарело.
					q->notifyLocksChanged(message->service, message->document);
				}
				return;
			}
			if (type == QStringLiteral("lock-steal")) {
				if (!canPeerSteal(peer, message->service, message->document)) {
					sendLockDenied(peer, message->service, message->document,
						message->item, QString(), 0,
						QStringLiteral("Нет права на отбор блокировки."));
					return;
				}
				const auto outcome = lockRegistry.steal(message->service, key,
					sender, message->seq, now);
				if (!outcome.previousHolder.isEmpty()
					&& outcome.previousHolder != sender) {
					sendLockToPeers(message->service, LockMessages::encodeReleased(
						message->service, message->document, message->item,
						outcome.previousHolder));
				}
				sendLockToPeers(message->service, LockMessages::encodeGranted(
					message->service, message->document, message->item, sender,
					outcome.lease.seq, outcome.remainingMs));
				q->notifyLocksChanged(message->service, message->document);
				return;
			}
			if (type == QStringLiteral("lock-released")) {
				const auto outcome = lockRegistry.release(message->service, key, sender);
				if (outcome.status == LockStatus::Released) {
					sendLockToPeers(message->service, LockMessages::encodeReleased(
						message->service, message->document, message->item, sender));
					q->notifyLocksChanged(message->service, message->document);
				}
				else if (outcome.status == LockStatus::Denied) {
					sendLockDenied(peer, message->service, message->document,
						message->item, outcome.lease.holder, outcome.remainingMs,
						QStringLiteral("Блокировка принадлежит другому."));
					q->notifyLocksChanged(message->service, message->document);
				}
				return;
			}
			if (type == QStringLiteral("lock-heartbeat")) {
				const auto outcome = lockRegistry.renew(message->service, key,
					sender, message->seq, now);
				if (outcome.status == LockStatus::Granted) {
					sendLockToPeers(message->service, LockMessages::encodeHeartbeat(
						message->service, message->document, message->item, sender,
						outcome.remainingMs));
					q->notifyLocksChanged(message->service, message->document);
				}
				else if (outcome.status != LockStatus::NotFound) {
					sendLockDenied(peer, message->service, message->document,
						message->item, outcome.lease.holder, outcome.remainingMs,
						QStringLiteral("Аренда блокировки не подтверждена."));
					q->notifyLocksChanged(message->service, message->document);
				}
				return;
			}
			return;
		}

		if (type == QStringLiteral("lock-granted")) {
			LockLease lease;
			lease.service = message->service;
			lease.item = key;
			lease.holder = message->holder;
			lease.seq = message->seq;
			lease.expiresAtMs = now + (message->remainingMs > 0
				? message->remainingMs : lockRegistry.ttlMs());
			lockRegistry.applyLease(lease);
			q->notifyLocksChanged(message->service, message->document);
		}
		else if (type == QStringLiteral("lock-denied")) {
			q->lockDenied(message->service, message->document, message->item,
				message->holder, message->remainingMs, message->reason);
		}
		else if (type == QStringLiteral("lock-released")) {
			const auto outcome = lockRegistry.release(message->service, key,
				message->holder);
			if (outcome.status == LockStatus::Released
				|| outcome.status == LockStatus::NotFound) {
				q->notifyLocksChanged(message->service, message->document);
			}
		}
		else if (type == QStringLiteral("lock-heartbeat")) {
			const auto existing = lockRegistry.lease(message->service, key, now);
			if (existing && existing->holder == message->holder) {
				LockLease lease = *existing;
				lease.expiresAtMs = now + (message->remainingMs > 0
					? message->remainingMs : lockRegistry.ttlMs());
				lease.seq = qMax(lease.seq, message->seq);
				lockRegistry.applyLease(lease);
				q->notifyLocksChanged(message->service, message->document);
			}
		}
	}

	void tickLocks() {
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const auto expired = lockRegistry.takeExpired(now);
		for (const auto& lease : expired) {
			const QString documentId = lockDocument(lease.item);
			const QString itemId = lockItem(lease.item);
			const auto* runtime = runtimeFor(lease.service);
			if (runtime && runtime->hosting) {
				sendLockToPeers(lease.service, LockMessages::encodeReleased(
					lease.service, documentId, itemId, lease.holder));
			}
			q->notifyLocksChanged(lease.service, documentId);
		}

		if (++lockTick % 2 != 0) {
			return;
		}
		const QString holder = localHolder();
		for (const auto& lease : lockRegistry.leases(now)) {
			if (lease.holder != holder) {
				continue;
			}
			const QString documentId = lockDocument(lease.item);
			const QString itemId = lockItem(lease.item);
			const auto* runtime = runtimeFor(lease.service);
			if (!runtime) {
				continue;
			}
			if (runtime->hosting) {
				const auto outcome = lockRegistry.renew(lease.service, lease.item,
					holder, lease.seq, now);
				if (outcome.status == LockStatus::Granted) {
					sendLockToPeers(lease.service, LockMessages::encodeHeartbeat(
						lease.service, documentId, itemId, holder,
						outcome.remainingMs));
				}
			}
			else if (!runtime->hostPeer.isEmpty()) {
				sendToChannel(runtime->hostPeer, kCollabDocumentChannel,
					LockMessages::encodeHeartbeat(lease.service, documentId, itemId,
						holder, lockRegistry.ttlMs()));
			}
		}
	}

	void removeLocksForHolder(const QString& holder) {
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		const auto leases = lockRegistry.leases(now);
		for (const auto& lease : leases) {
			if (lease.holder != holder) {
				continue;
			}
			const auto outcome = lockRegistry.release(lease.service, lease.item,
				holder);
			if (outcome.status != LockStatus::Released) {
				continue;
			}
			const QString documentId = lockDocument(lease.item);
			const QString itemId = lockItem(lease.item);
			const auto* runtime = runtimeFor(lease.service);
			if (runtime && runtime->hosting) {
				sendLockToPeers(lease.service, LockMessages::encodeReleased(
					lease.service, documentId, itemId, holder));
			}
			q->notifyLocksChanged(lease.service, documentId);
		}
	}

	QString authorityOwner(const ServiceDescriptor& descriptor) const {
		return descriptor.authority.owner.isEmpty()
			? descriptor.owner : descriptor.authority.owner;
	}

	void sendBoardState(const PeerId& peer, const QString& serviceId,
		const QString& documentId) {
		auto* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return;
		}
		const auto document = runtime->documents.constFind(documentId);
		if (document == runtime->documents.constEnd()) {
			return;
		}
		const bool standbyReplica = termState(serviceId).standbyPeerModes.contains(peer);
		if (!standbyReplica && !canPeerView(peer, serviceId, documentId)) {
			return;
		}
		const QString personalKey = serviceId + QLatin1Char('\n') + documentId
			+ QLatin1Char('\n') + QString::fromLatin1(normalizePeerId(peer));
		const auto& replica = *document.value()->boardState;
		if (replica.isEmpty()) {
			// Документ доски мог быть открыт до привязки к сервису. Тогда
			// отдаём сохранённый файл сервиса как начальный снимок (после проекции прав).
			const auto descriptor = q->service(serviceId);
			if (descriptor && descriptor->document.storageKind
				== QStringLiteral("file")
				&& !descriptor->document.storageRef.isEmpty() && databases) {
				QString path = descriptor->document.storageRef;
				if (QFileInfo(path).isRelative()) {
					QString base;
					if (network && network->globalContext()
						&& network->globalContext()->commandController()) {
						if (auto* resources = network->globalContext()
							->commandController()->resources()) {
							if (const auto directory =
								resources->Directories.get(
									QStringLiteral("path.databases"))) {
								base = directory->absolutePath();
							}
						}
					}
					if (!base.isEmpty()) {
						path = QDir(base).filePath(path);
					}
				}
				BoardDatabaseStorage storage(databases, path);
				const auto bytes = storage.load();
				if (bytes && !bytes->isEmpty()) {
					const QJsonObject state = QJsonDocument::fromJson(
						*bytes).object();
					if (!state.isEmpty()) {
						const quint64 personalRevision = replica.revision()
							+ (++personalBoardRevisions[personalKey]);
						sendToChannel(peer, kCollabDocumentChannel,
							BoardMessages::encodeState(serviceId, documentId,
								personalRevision, QStringLiteral("storage"),
								standbyReplica ? state : projectBoardStateForPeer(peer, serviceId, documentId, state)));
						return;
					}
				}
			}
			return;
		}
		const quint64 personalRevision = replica.revision()
			+ (++personalBoardRevisions[personalKey]);
		sendToChannel(peer, kCollabDocumentChannel, BoardMessages::encodeState(
			serviceId, documentId, personalRevision, replica.author(),
			standbyReplica ? replica.state() : projectBoardStateForPeer(peer, serviceId, documentId, replica.state())));
	}

	void attachMediaStoreSignals(CollabMediaStore* store) const {
		if (!store || watchedMediaStore == store) {
			return;
		}
		watchedMediaStore = store;
		QObject::connect(store, &CollabMediaStore::mediaAvailable, q,
			[this](const QString& hash) {
				const QString key = hash.toLower();
				missingChatMedia.remove(key);
				missingChatMediaSince.remove(key);
				if (pendingDownloadStickers.contains(key)) {
					trySavePendingSticker(key);
				}
			});
	}

	CollabMediaStore* ensureMediaStore() const {
		if (mediaStore) {
			attachMediaStoreSignals(mediaStore);
			return mediaStore;
		}
		if (!ownedMediaStore) {
			const std::shared_ptr<CommandContext> global = network
				? network->globalContext() : nullptr;
			ownedMediaStore = std::make_unique<CollabMediaStore>(databases,
				global, nullptr);
		}
		attachMediaStoreSignals(ownedMediaStore.get());
		return ownedMediaStore.get();
	}

	/// Сохранить скачанный стикер в пак downloads, если байты уже в кеше медиа.
	/// Хеш уже проверен транспортом (sha256 собранных чанков) либо ключом
	/// локального content-addressed кеша, поэтому передаётся как verifiedHash
	/// и повторно не пересчитывается.
	bool trySavePendingSticker(const QString& hash) const {
		const auto it = pendingDownloadStickers.constFind(hash);
		if (it == pendingDownloadStickers.constEnd() || !stickerPacks) {
			return false;
		}
		auto* store = ensureMediaStore();
		if (!store) {
			return false;
		}
		const QByteArray bytes = store->get(hash);
		if (bytes.isEmpty()) {
			return false;
		}
		const QJsonObject obj = it.value();
		QString mime = obj.value(QStringLiteral("mime")).toString();
		if (mime.isEmpty()) {
			if (const auto info = store->info(hash)) {
				mime = info->mime;
			}
		}
		if (mime.isEmpty()) {
			mime = QStringLiteral("image/png");
		}
		QString name = obj.value(QStringLiteral("name")).toString();
		if (name.contains(QLatin1Char('/'))) {
			name = name.section(QLatin1Char('/'), -1);
		}
		const qint64 durationMs = static_cast<qint64>(
			obj.value(QStringLiteral("durationMs")).toDouble());
		stickerPacks->saveDownloadedSticker(bytes, mime, name, QString(),
			durationMs, hash, nullptr);
		pendingDownloadStickers.remove(hash);
		downloadStickerChecked.insert(hash);
		if (downloadStickerChecked.size() > 10000) {
			downloadStickerChecked.clear();
			downloadStickerChecked.insert(hash);
		}
		return true;
	}

	/// Стикер приходит как обычное медиа с пометкой kind="sticker": получатель
	/// скачивает его через общий механизм медиа и кладёт в пак downloads.
	void collectIncomingStickers(const ChatMessage& message) const {
		if (!stickerPacks || message.author == localSubject()) {
			return;
		}
		auto* store = ensureMediaStore();
		for (const auto& value : message.attachments) {
			const QJsonObject obj = value.toObject();
			const bool markedSticker = obj.value(QStringLiteral("kind")).toString()
				== QLatin1String("sticker")
				|| message.kind == QLatin1String("sticker");
			if (!markedSticker) {
				continue;
			}
			const QString hash = obj.value(QStringLiteral("hash")).toString()
				.toLower();
			if (!CollabMediaStore::isHexHash(hash)
				|| downloadStickerChecked.contains(hash)) {
				continue;
			}
			pendingDownloadStickers.insert(hash, obj);
			if (trySavePendingSticker(hash)) {
				continue;
			}
			if (!store || !store->has(hash)) {
				q->requestMedia(hash, message.serviceId, nullptr);
			}
		}
	}

	ChannelId mediaChannelFor(const PeerId& peer) const {
		if (!network) {
			return kControlChannel;
		}
		return network->channel(peer, kAssetsChannel)
			? kAssetsChannel : kControlChannel;
	}

	bool sendMediaEnvelope(const PeerId& peer, QJsonObject object) {
		if (!network || !network->isRunning()) {
			return false;
		}
		object.insert(QStringLiteral("v"), 1);
		const QByteArray payload = QJsonDocument(object).toJson(
			QJsonDocument::Compact);
		QString error;
		const ChannelId channel = mediaChannelFor(peer);
		// Fallback на control выполняется в mediaChannelFor, когда канал 2 не
		// согласован. При ошибке отправки на уже открытом канале переключаться
		// нельзя: чанки одного объекта перемешаются между двумя каналами.
		return network->send(peer, channel, payload, &error);
	}

	bool pushMediaToPeer(const PeerId& peer, const QString& hash, QString* error) {
		auto* store = ensureMediaStore();
		if (!store) {
			if (error) {
				*error = QStringLiteral("Медиа-хранилище недоступно.");
			}
			return false;
		}
		const QByteArray data = store->get(hash);
		if (data.isEmpty()) {
			if (error) {
				*error = QStringLiteral("Медиа-объект не найден в локальном кеше.");
			}
			return false;
		}
		QString mime = QStringLiteral("application/octet-stream");
		if (const auto info = store->info(hash)) {
			mime = info->mime;
		}
		const qint64 totalSize = data.size();
		const int count = qMax(1,
			static_cast<int>((totalSize + kMediaChunkRawBytes - 1)
				/ kMediaChunkRawBytes));
		for (int index = 0; index < count; index++) {
			const QByteArray chunk = data.mid(
				static_cast<int>(index * kMediaChunkRawBytes),
				static_cast<int>(kMediaChunkRawBytes));
			QJsonObject object;
			object.insert(QStringLiteral("type"), QStringLiteral("media-chunk"));
			object.insert(QStringLiteral("hash"), hash);
			object.insert(QStringLiteral("mime"), mime);
			object.insert(QStringLiteral("size"), totalSize);
			object.insert(QStringLiteral("index"), index);
			object.insert(QStringLiteral("count"), count);
			object.insert(QStringLiteral("data"),
				QString::fromLatin1(chunk.toBase64()));
			if (!sendMediaEnvelope(peer, object)) {
				if (error) {
					*error = QStringLiteral("Не удалось передать чанк медиа пиру.");
				}
				return false;
			}
		}
		return true;
	}

	QJsonArray messageAttachments(const QString& text) {
		QJsonArray list;
		QSet<QString> seen;
		QHash<QString, QPair<QString, QString>> fileMeta;
		for (const auto& block : Markdown::parse(text)) {
			if (const auto* file = std::get_if<Markdown::FileBlock>(&block.content)) {
				if (const auto hash = CollabMediaStore::hashFromSource(file->source)) {
					fileMeta.insert(*hash, { file->name, QStringLiteral("file") });
				}
			}
		}
		auto* store = ensureMediaStore();
		if (store) {
			for (const auto& info : store->attachmentsForText(text)) {
				seen.insert(info.hash);
				QJsonObject object = info.toJson();
				if (const auto it = fileMeta.constFind(info.hash);
					it != fileMeta.constEnd()) {
					object.insert(QStringLiteral("name"), it.value().first);
					object.insert(QStringLiteral("kind"), it.value().second);
				}
				list.append(object);
			}
		}
		if (stickerPacks) {
			static const QRegularExpression tokenPattern(
				QStringLiteral(":([A-Za-z0-9_./+\\-]{1,120}):"));
			auto matchIt = tokenPattern.globalMatch(text);
			while (matchIt.hasNext()) {
				const QString inner = matchIt.next().captured(1);
				const auto st = stickerPacks->stickerMedia(inner);
				if (!st || st->data.isEmpty()) {
					continue;
				}
				QString hash = st->mediaHash.toLower();
				if (!CollabMediaStore::isHexHash(hash)) {
					hash = CollabMediaStore::hashForData(st->data);
				}
				if (seen.contains(hash)) {
					continue;
				}
				// Байты кладутся в транспортный медиа-кеш, чтобы их могли
				// скачать пиры по media-request; сам пак хранит их в себе.
				if (store && !store->has(hash)) {
					store->put(st->data, st->mime, st->durationMs, nullptr);
				}
				QJsonObject object;
				object.insert(QStringLiteral("hash"), hash);
				object.insert(QStringLiteral("mime"), st->mime);
				object.insert(QStringLiteral("size"), static_cast<double>(st->data.size()));
				object.insert(QStringLiteral("width"), st->width);
				object.insert(QStringLiteral("height"), st->height);
				object.insert(QStringLiteral("durationMs"), static_cast<double>(st->durationMs));
				object.insert(QStringLiteral("name"), inner);
				object.insert(QStringLiteral("kind"), QStringLiteral("sticker"));
				list.append(object);
				seen.insert(hash);
			}
		}
		return list;
	}

	void pushSmallImagesForMessage(const PeerId& peer,
		const ChatMessage& message, qint64* budget = nullptr) {
		auto* store = ensureMediaStore();
		if (!store) {
			return;
		}
		QVector<QString> hashes = CollabMediaStore::hashesInText(message.text);
		QSet<QString> seen(hashes.begin(), hashes.end());
		for (const auto& value : message.attachments) {
			const QString hash = value.toObject()
				.value(QStringLiteral("hash")).toString().toLower();
			if (CollabMediaStore::isHexHash(hash) && !seen.contains(hash)) {
				seen.insert(hash);
				hashes.append(hash);
			}
		}
		for (const auto& hash : hashes) {
			if (!store->has(hash)) {
				continue;
			}
			const auto info = store->info(hash);
			if (!info || info->size <= 0
				|| info->size > kMediaPushImageMaxBytes) {
				continue;
			}
			// Видео и gif целиком без запроса не передаются: только по media-request.
			if (!info->mime.startsWith(QStringLiteral("image/"))
				|| info->mime == QLatin1String("image/gif")) {
				continue;
			}
			if (budget && *budget < info->size) {
				continue;
			}
			if (pushMediaToPeer(peer, hash, nullptr) && budget) {
				*budget -= info->size;
			}
		}
	}

	void handleMediaMessage(const PeerId& peer, const QString& type,
		const QJsonObject& body) {
		auto* store = ensureMediaStore();
		if (!store) {
			return;
		}
		const QString hash = body.value(QStringLiteral("hash")).toString().toLower();
		if (!CollabMediaStore::isHexHash(hash)) {
			return;
		}

		if (type == QLatin1String("media-request")) {
			if (!store->has(hash)) {
				return;
			}
			const QString serveKey = QString::fromLatin1(peer.toHex()) + QLatin1Char(':') + hash;
			const qint64 now = QDateTime::currentMSecsSinceEpoch();
			if (lastMediaServes.value(serveKey, 0) + 500 > now) {
				return;
			}
			lastMediaServes.insert(serveKey, now);
			pushMediaToPeer(peer, hash, nullptr);
			return;
		}

		const int count = body.value(QStringLiteral("count")).toInt(0);
		const int index = body.value(QStringLiteral("index")).toInt(-1);
		const qint64 totalSize = body.value(QStringLiteral("size")).toInteger(0);
		if (count <= 0 || count > 100000 || index < 0 || index >= count
			|| totalSize <= 0 || totalSize > store->maxAttachmentBytes()) {
			return;
		}
		const QByteArray chunk = QByteArray::fromBase64(
			body.value(QStringLiteral("data")).toString().toLatin1());
		if (chunk.isEmpty() || chunk.size() > kMediaChunkRawBytes * 2) {
			return;
		}

		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		for (auto it = incomingMedia.begin(); it != incomingMedia.end();) {
			if (now - it.value().updatedAtMs > kMediaTransferTtlMs) {
				it = incomingMedia.erase(it);
			}
			else {
				++it;
			}
		}

		const QString key = QString::fromLatin1(peer.toHex()) + QLatin1Char(':') + hash;
		auto it = incomingMedia.find(key);
		if (it == incomingMedia.end() || it->count != count
			|| it->totalSize != totalSize) {
			IncomingMedia fresh;
			fresh.mime = cleanMediaMime(body.value(QStringLiteral("mime")).toString());
			fresh.totalSize = totalSize;
			fresh.count = count;
			fresh.parts.resize(count);
			fresh.received.fill(false, count);
			fresh.updatedAtMs = now;
			it = incomingMedia.insert(key, fresh);
		}
		IncomingMedia& entry = it.value();
		entry.updatedAtMs = now;
		if (!entry.received.at(index)) {
			entry.received[index] = true;
			entry.parts[index] = chunk;
			entry.receivedCount++;
			entry.receivedBytes += chunk.size();
		}
		if (entry.receivedCount < entry.count) {
			return;
		}

		QByteArray assembled;
		assembled.reserve(static_cast<int>(totalSize));
		for (const auto& part : entry.parts) {
			assembled.append(part);
		}
		const QString mime = entry.mime;
		incomingMedia.erase(it);

		// Хеш из сообщения не доверенный: сверяем sha256 собранных байтов.
		if (assembled.size() != totalSize
			|| CollabMediaStore::hashForData(assembled) != hash) {
			qWarning() << "CollabHostService: media hash mismatch, dropped" << hash;
			return;
		}
		store->put(assembled, mime, 0, nullptr);
	}

	void sendChatHistory(const PeerId& peer, const QString& serviceId) {
		if (!q || serviceId.isEmpty()) {
			return;
		}
		ChatJournal* journal = chatJournalFor(serviceId);
		const auto history = journal ? journal->syncHistory(500)
			: QVector<ChatMessage>();
		for (const auto& item : history) {
			ChatMessage snapshot = item;
			snapshot.fromAuthor = false;
			snapshot.sync = true;
			sendToChannel(peer, kControlChannel,
				ChatMessages::encode(snapshot));
		}
		// Снапшот истории несёт мелкие статичные картинки сразу; видео и gif
		// получатель запрашивает отдельно по media-request.
		qint64 budget = kHistoryMediaPushBudget;
		for (const auto& item : history) {
			if (item.deleted || budget <= 0) {
				continue;
			}
			pushSmallImagesForMessage(peer, item, &budget);
		}
	}

	void sendOwnChatStatesToHost(const QString& serviceId) {
		if (!q || serviceId.isEmpty()) {
			return;
		}
		const auto runtime = runtimeFor(serviceId);
		if (!runtime || runtime->hosting || runtime->hostPeer.isEmpty()) {
			return;
		}
		ChatJournal* journal = chatJournalFor(serviceId);
		if (!journal) {
			return;
		}
		const auto ownStates = journal->authorStates(q->localSubject());
		for (const auto& item : ownStates) {
			ChatMessage state = item;
			state.fromAuthor = false;
			state.sync = true;
			sendToChannel(runtime->hostPeer, kControlChannel,
				ChatMessages::encodeUpdate(state));
		}
	}

	void requestChatMediaForMessage(ChatMessage& message) {
		if (message.deleted) {
			return;
		}
		if (auto* store = ensureMediaStore(); store && store->autoDownload()) {
			for (const auto& value : message.attachments) {
				const QString hash = value.toObject()
					.value(QStringLiteral("hash")).toString();
				if (CollabMediaStore::isHexHash(hash) && !store->has(hash)) {
					q->requestMedia(hash, message.serviceId, nullptr);
				}
			}
		}
		collectIncomingStickers(message);
	}

	void emitChatStateSignals(const ChatMessage& state) {
		if (state.deleted) {
			emit q->chatMessageRemoved(state.serviceId, state.id);
		}
		else {
			emit q->chatMessageReceived(state.serviceId, state);
		}
	}

	void handleBoardState(const PeerId& peer, const QJsonObject& body) {
		QString error;
		const auto message = BoardMessages::fromDecoded(
			QStringLiteral("board-state"), body, &error);
		if (!message) {
			return;
		}
		ServiceRuntime* runtime = runtimeFor(message->service);
		if (!runtime) {
			return;
		}
		const bool activeLeaderHere = isLocalActiveLeader(message->service);
		if (activeLeaderHere) {
			const quint64 msgEpoch = static_cast<quint64>(
				body.value(QStringLiteral("epoch")).toInteger(0));
			if (termState(message->service).draining
				|| (msgEpoch != 0 && msgEpoch != currentServiceEpoch(message->service))) {
				metricCounter("redcomplex.collab.denied");
				sendAccessDenied(peer, message->service, QStringLiteral("authority.epoch"),
					message->document, QStringLiteral("Устаревшая эпоха ведущего — переподключитесь."));
				sendAuthorityHeartbeat(message->service, peer);
				return;
			}
		}
		else if (runtime->hosting) {
			metricCounter("redcomplex.collab.denied");
			return;
		}
		if (activeLeaderHere
			&& !message->state.contains(QStringLiteral("items"))) {
			if (!canPeerEdit(peer, message->service, message->document)) {
				metricCounter("redcomplex.collab.denied");
				sendAccessDenied(peer, message->service,
					editKeyFor(message->service, message->document),
					message->document, QStringLiteral("Нет права на снимок доски."));
				return;
			}
		}
		else if (activeLeaderHere) {
			const auto currentDoc = runtime->documents.constFind(message->document);
			if (currentDoc == runtime->documents.constEnd()
				|| !currentDoc.value() || !currentDoc.value()->boardState) {
				return;
			}
			const QJsonObject currentState = currentDoc.value()->boardState->state();
			QString deniedKey;
			const auto descriptor = localCatalog.service(message->service);
			const bool allowed = descriptor && RoomBoardRules::validateBoardStateDiff(
				*descriptor, policies.value(message->service), peerUsers.value(peer),
				message->document, currentState, message->state, &deniedKey);
			if (!allowed) {
				if (deniedKey.isEmpty()) {
					deniedKey = QStringLiteral("board.card.content.edit");
				}
				metricCounter("redcomplex.collab.denied");
				recordAudit(message->service, QStringLiteral("board.state.denied"),
					QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer)),
					deniedKey);
				sendAccessDenied(peer, message->service, deniedKey,
					message->document, QStringLiteral("Снимок содержит операции без права."));
				return;
			}
		}
		if (!activeLeaderHere && (runtime->hostPeer.isEmpty()
			|| normalizePeerId(peer) != normalizePeerId(runtime->hostPeer))) {
			metricCounter("redcomplex.collab.denied");
			return;
		}
		auto document = runtime->documents.find(message->document);
		if (document == runtime->documents.end()) {
			if (activeLeaderHere) {
				return;
			}
			documentRuntime(*runtime, message->document);
			document = runtime->documents.find(message->document);
		}
		auto* replica = document.value()->boardState.get();
		if (!replica->applyRemote(message->state, message->revision,
			message->author)) {
			return;
		}
		if (activeLeaderHere) {
			for (const auto& targetPeer : runtime->peers) {
				if (targetPeer != peer && canPeerView(targetPeer, message->service,
					message->document)) {
					sendBoardState(targetPeer, message->service, message->document);
				}
			}
		}
		else {
			noteRebindState(peer, message->service);
			if (standbyDescriptors.contains(message->service)) {
				saveStandbyCheckpoint(message->service,
					acceptedStandbyModes.value(message->service, QStringLiteral("hot")));
			}
		}
		q->notifyBoardStateChanged(message->service, message->document);
	}

	void handleInviteMessage(const PeerId& peer, const QString& type,
		const QJsonObject& body) {
		if (type == QStringLiteral("invite-redeem")) {
			QString error;
			const auto request = InviteMessages::decodeRedeem(body, &error);
			if (!request) {
				sendToChannel(peer, kControlChannel,
					InviteMessages::encodeDenied(QString(), error));
				return;
			}
			InvitePayload payload;
			if (!q->verifyInvite(request->token, &payload, &error)
				|| !q->redeemInvite(peer, request->token, &error)) {
				sendToChannel(peer, kControlChannel,
					InviteMessages::encodeDenied(request->serviceId, error));
				return;
			}
			sendToChannel(peer, kControlChannel,
				InviteMessages::encodeAccepted(payload.serviceId, payload.role));
			return;
		}
		if (type == QStringLiteral("invite-accepted")) {
			QString error;
			const auto accepted = InviteMessages::decodeAccepted(body, &error);
			if (accepted) {
				emit q->inviteRedeemed(accepted->serviceId, accepted->role);
				emit q->inviteRedeemResponse(peer, accepted->serviceId, true,
					accepted->role, QString());
			}
			return;
		}
		if (type == QStringLiteral("invite-denied")) {
			const QString serviceId = body.value(QStringLiteral("service")).toString();
			const QString reason = InviteMessages::decodeDeniedReason(body);
			emit q->inviteDenied(serviceId, reason);
			emit q->inviteRedeemResponse(peer, serviceId, false, QString(), reason);
		}
	}

	void handleChatMessage(const PeerId& peer, const QJsonObject& body) {
		QString error;
		auto message = ChatMessage::fromJson(body, &error);
		if (!message) {
			return;
		}
		if (message->serviceId == QString::fromLatin1(kGuestChatService)) {
			emit q->guestChatMessageReceived(peer, message->authorName,
				message->text, message->timestampMs);
			return;
		}
		const auto runtime = runtimeFor(message->serviceId);
		if (!runtime) {
			return;
		}
		ChatJournal* journal = chatJournalFor(message->serviceId);
		if (!journal) {
			return;
		}

		if (runtime->hosting) {
			// Хост обрабатывает только новые сообщения от участников: снимки
			// истории и правки идут отдельными путями и здесь не принимаются.
			if (message->sync || message->deleted) {
				return;
			}
			const QJsonObject bridgeMeta = body.value(QStringLiteral("bridge")).toObject();
			if (!bridgeMeta.isEmpty()) {
				// Сообщение телефона через мост гостевого узла: доверенный пир-мост
				// указывает субъект автора, а право chat.send проверяется для этого
				// субъекта по политике сервиса на ведущем. Дедупликация по messageId.
				if (!runtime->peers.contains(peer) && !lobbyApproved.contains(peer)
					&& !isTrustedSubject(message->serviceId, q->subjectForPeer(peer))) {
					return;
				}
				const QString originSubject = RoomBoardRules::canonicalSubject(
					bridgeMeta.value(QStringLiteral("subject")).toString());
				if (originSubject == QLatin1String("all")
					|| (!originSubject.startsWith(QLatin1String("user:"))
						&& !originSubject.startsWith(QLatin1String("peer:")))) {
					return;
				}
				const auto desc = localCatalog.service(message->serviceId);
				const QString docId = desc ? desc->document.id : QString();
				const auto rights = rightsForSubject(message->serviceId,
					originSubject, docId);
				if (rights && !rights->allowed(QStringLiteral("chat.send"), true)) {
					sendAccessDenied(peer, message->serviceId,
						QStringLiteral("chat.send"), docId,
						QStringLiteral("Нет права писать в чат."));
					return;
				}
				if (journal->message(message->id).has_value()) {
					return;
				}
				message->author = originSubject;
				const QString bridgeName = bridgeMeta.value(QStringLiteral("authorName")).toString();
				if (!bridgeName.isEmpty()) {
					message->authorName = bridgeName;
				}
				else if (names) {
					message->authorName = names->canonicalName(message->author,
						message->authorName);
				}
				if (message->timestampMs <= 0) {
					message->timestampMs = QDateTime::currentMSecsSinceEpoch();
				}
				message->storageId = chatStorageId(message->serviceId);
				message->color = participantColor(message->author);
				message->version = 1;
				message->deleted = false;
				message->fromAuthor = true;
				message->sync = false;
				message->serverSeq = 0;
				bool bridgeChanged = false;
				if (!journal->receiveState(*message, true, false, &bridgeChanged, &error)
					|| !bridgeChanged) {
					return;
				}
				const QByteArray encoded = ChatMessages::encode(*message);
				for (const auto& target : runtime->peers) {
					sendToChannel(target, kControlChannel, encoded);
				}
				const auto storedOpt = journal->message(message->id);
				ChatMessage stored = storedOpt ? *storedOpt : *message;
				stored.fromAuthor = false;
				emit q->chatMessageReceived(message->serviceId, stored);
				return;
			}
			const auto descriptor = localCatalog.service(message->serviceId);
			const auto rights = rightsForSubject(message->serviceId,
				peerUsers.value(peer), descriptor ? descriptor->document.id : QString());
			if (rights && !rights->allowed(QStringLiteral("chat.send"), true)) {
				sendAccessDenied(peer, message->serviceId,
					QStringLiteral("chat.send"),
					descriptor ? descriptor->document.id : QString(),
					QStringLiteral("Нет права писать в чат."));
				return;
			}
			message->author = chatAuthorForPeer(peer, message->author);
			message->authorName = names
				? names->canonicalName(message->author, QString()) : message->authorName;
			message->timestampMs = QDateTime::currentMSecsSinceEpoch();
			message->storageId = chatStorageId(message->serviceId);
			// Ведущий назначает цвет участнику: гость своего номера в палитре
			// не знает, а профиль цветов живёт на узле сервера.
			message->color = participantColor(message->author);
			message->version = 1;
			message->deleted = false;
			message->fromAuthor = true;
			message->sync = false;

			bool changed = false;
			if (!journal->receiveState(*message, true, false, &changed, &error)) {
				qWarning() << "CollabHostService: chat message rejected:" << error;
				return;
			}
			if (!changed) {
				return;
			}
			const QByteArray encoded = ChatMessages::encode(*message);
			for (const auto& target : runtime->peers) {
				sendToChannel(target, kControlChannel, encoded);
			}
			requestChatMediaForMessage(*message);
			ChatMessage stored = *journal->message(message->id);
			stored.fromAuthor = false;
			emit q->chatMessageReceived(message->serviceId, stored);
			return;
		}

		// Гость принимает комнатные сообщения от хоста сервиса (либо напрямую
		// от самого автора). Флаг fromAuthor доверен только от этих пиров.
		const QString senderSubject = q->subjectForPeer(peer);
		const bool directAuthor = peerOwnsAuthor(peer, message->author);
		if (peer != runtime->hostPeer && !directAuthor) {
			return;
		}
		const bool confirmedByAuthor = (peer == runtime->hostPeer
			&& message->fromAuthor) || directAuthor;
		bool changed = false;
		if (!journal->receiveState(*message, confirmedByAuthor, message->sync,
			&changed, &error)) {
			qWarning() << "CollabHostService: chat message receive failed:" << error;
			return;
		}
		if (!changed) {
			return;
		}
		const auto stored = journal->message(message->id);
		if (!stored) {
			return;
		}
		ChatMessage current = *stored;
		requestChatMediaForMessage(current);
		emitChatStateSignals(current);
	}

	void handleBridgeAccessRequest(const PeerId& sender, const QJsonObject& body) {
		const QString requestId = body.value(QStringLiteral("requestId")).toString();
		const QString serviceId = body.value(QStringLiteral("service")).toString();
		const QString subject = RoomBoardRules::canonicalSubject(
			body.value(QStringLiteral("subject")).toString());
		if (requestId.isEmpty() || serviceId.isEmpty()) {
			return;
		}
		bool canView = false;
		bool canSend = false;
		EffectiveRights effective;
		QString roleName = QStringLiteral("guest");
		const auto descriptor = localCatalog.service(serviceId);
		if (descriptor && descriptor->enabled && subject != QLatin1String("all")
			&& (subject.startsWith(QLatin1String("user:"))
				|| subject.startsWith(QLatin1String("peer:")))) {
			const AccessPolicy policy = policies.value(serviceId);
			const QString docId = descriptor->document.id;
			const auto rights = RoomBoardRules::rightsForSubject(*descriptor, policy,
				subject, docId);
			if (rights) {
				effective = *rights;
			}
			canView = RoomBoardRules::canView(*descriptor, policy, subject, docId);
			canSend = rights && rights->allowed(QStringLiteral("chat.send"), true);
			roleName = serviceRoleName(q->serviceRole(serviceId, subject));
		}
		QJsonObject reply;
		reply.insert(QStringLiteral("v"), 1);
		reply.insert(QStringLiteral("type"), QStringLiteral("chat-bridge-access-response"));
		reply.insert(QStringLiteral("requestId"), requestId);
		reply.insert(QStringLiteral("service"), serviceId);
		reply.insert(QStringLiteral("subject"), subject);
		reply.insert(QStringLiteral("canView"), canView);
		reply.insert(QStringLiteral("canSend"), canSend);
		reply.insert(QStringLiteral("role"), roleName);
		reply.insert(QStringLiteral("rights"), effective.toJson());
		sendToChannel(sender, kControlChannel,
			QJsonDocument(reply).toJson(QJsonDocument::Compact));
	}

	void handleChatUpdate(const PeerId& peer, const QJsonObject& body) {
		QString error;
		auto message = ChatMessage::fromJson(body, &error);
		if (!message || message->serviceId == QString::fromLatin1(kGuestChatService)) {
			return;
		}
		const auto runtime = runtimeFor(message->serviceId);
		if (!runtime) {
			return;
		}
		ChatJournal* journal = chatJournalFor(message->serviceId);
		if (!journal) {
			return;
		}
		if (!runtime->hosting) {
			if (peer != runtime->hostPeer) {
				return;
			}
			const bool confirmedByAuthor = message->fromAuthor
				|| peerOwnsAuthor(peer, message->author);
			bool changed = false;
			if (!journal->receiveState(*message, confirmedByAuthor, message->sync,
				&changed, &error)) {
				qWarning() << "CollabHostService: chat update receive failed:" << error;
				return;
			}
			if (!changed) {
				return;
			}
			const auto stored = journal->message(message->id);
			if (!stored) {
				return;
			}
			ChatMessage current = *stored;
			requestChatMediaForMessage(current);
			emitChatStateSignals(current);
			return;
		}

		// Хост доверяет правке/удалению только для сообщения, чей автор совпадает
		// с аутентифицированным пиром отправителя. Поле author из сети не доверяется.
		if (!peerOwnsAuthor(peer, message->author)) {
			return;
		}
		const auto existing = journal->message(message->id);
		if (message->sync) {
			// Анти-энтропия от автора: автор подтверждает своё состояние и чинит
			// копию хоста, если та была испорчена или устарела локально в БД.
			ChatMessage authorState = *message;
			if (existing && peerOwnsAuthor(peer, existing->author)) {
				authorState.author = existing->author;
			}
			bool changed = false;
			if (!journal->receiveState(authorState, true, true, &changed, &error)) {
				qWarning() << "CollabHostService: author sync rejected:" << error;
				return;
			}
			if (!changed) {
				return;
			}
			ChatMessage wire = *journal->message(message->id);
			wire.fromAuthor = true;
			wire.sync = false;
			const QByteArray encoded = ChatMessages::encodeUpdate(wire);
			for (const auto& target : runtime->peers) {
				sendToChannel(target, kControlChannel, encoded);
			}
			requestChatMediaForMessage(wire);
			emitChatStateSignals(wire);
			return;
		}

		if (!existing || existing->deleted) {
			return;
		}
		if (!peerOwnsAuthor(peer, existing->author)) {
			qWarning() << "CollabHostService: chat update denied for non-author";
			return;
		}

		ChatMessage updated = *existing;
		if (message->deleted) {
			updated.deleted = true;
			updated.text.clear();
			updated.attachments = QJsonArray();
			updated.kind = QStringLiteral("text");
		}
		else {
			const QString text = message->text.trimmed();
			if (text.isEmpty() || text.size() > ChatMessages::kMaxTextLength) {
				return;
			}
			updated.text = text;
			updated.attachments = messageAttachments(text);
			updated.kind = updated.attachments.isEmpty() ? QStringLiteral("text")
				: (isStickerOnlyText(text) ? QStringLiteral("sticker")
					: QStringLiteral("media"));
			updated.deleted = false;
		}
		updated.version = existing->version + 1;
		updated.fromAuthor = false;
		updated.sync = false;

		bool changed = false;
		if (!journal->receiveState(updated, true, false, &changed, &error)
			|| !changed) {
			if (!error.isEmpty()) {
				qWarning() << "CollabHostService: chat update apply failed:" << error;
			}
			return;
		}
		ChatMessage wire = *journal->message(message->id);
		wire.fromAuthor = true;
		wire.sync = false;
		const QByteArray encoded = ChatMessages::encodeUpdate(wire);
		for (const auto& target : runtime->peers) {
			sendToChannel(target, kControlChannel, encoded);
		}
		requestChatMediaForMessage(wire);
		emitChatStateSignals(wire);
	}

	QString localSubject() const {
		if (users && !users->currentUserHash().isEmpty()) {
			return QStringLiteral("user:%1").arg(users->currentUserHash());
		}
		return QStringLiteral("peer:%1").arg(localHolder());
	}

	/// Формы subject одного и того же участника для проверки авторства чата:
	/// узел с `users` подписывает сообщение `user:<hash>`, узел без него — `peer:<id>`,
	/// а рукопожатие пира при этом несёт его `userHash` в обоих случаях.
	QStringList chatAuthorAliases(const PeerId& peer) const {
		QStringList result;
		const QString peerForm = QStringLiteral("peer:%1")
			.arg(QString::fromLatin1(peer.toHex()));
		result.append(peerForm);
		const QString canonical = q->subjectForPeer(peer);
		if (!canonical.isEmpty() && !result.contains(canonical)) {
			result.append(canonical);
		}
		const QString userHash = peerUsers.value(peer);
		if (!userHash.isEmpty()) {
			const QString userForm = QStringLiteral("user:%1").arg(userHash);
			if (!result.contains(userForm)) {
				result.append(userForm);
			}
		}
		return result;
	}

	bool peerOwnsAuthor(const PeerId& peer, const QString& author) const {
		return !author.isEmpty() && chatAuthorAliases(peer).contains(author);
	}

	QString chatAuthorForPeer(const PeerId& peer, const QString& claimed) const {
		if (peerOwnsAuthor(peer, claimed)) {
			return claimed;
		}
		const QString canonical = q->subjectForPeer(peer);
		return canonical.isEmpty()
			? QStringLiteral("peer:%1").arg(QString::fromLatin1(peer.toHex()))
			: canonical;
	}

	/// Номер цвета участника в палитре темы.
	///
	/// Участник получает первый свободный номер и сохраняет его в своей записи
	/// на этом узле: после переподключения цвет тот же самый, а не следующий
	/// по очереди. Набору цветов тема чата задаёт длину палитры.
	int participantColor(const QString& subject) {
		if (subject.isEmpty()) {
			return -1;
		}
		const auto known = participantColors.constFind(subject);
		if (known != participantColors.constEnd()) {
			return known.value();
		}
		// Один и тот же участник не должен получать цвет два раза, даже если
		// очередь уже разошлась по кольцу палитры.
		int next = 0;
		QSet<int> taken;
		for (auto it = participantColors.constBegin();
			it != participantColors.constEnd(); ++it) {
			taken.insert(it.value());
		}
		while (taken.contains(next)) {
			next++;
		}
		if (storage && storage->saveParticipantColor(subject, next, nullptr)) {
			participantColors.insert(subject, next);
		}
		return next;
	}

	QString serverNameForCatalog() const {
		if (network && network->globalContext()) {
			const QString configured = network->globalContext()->variable(
				QStringLiteral("collab.server.name")).toString().trimmed();
			if (!configured.isEmpty()) {
				return configured;
			}
		}
		const QString own = localSubject();
		return own.isEmpty() ? QStringLiteral("Сервер") : own;
	}

	ChatJournal* chatJournalFor(const QString& serviceId) const {
		const auto existing = chatJournals.constFind(serviceId);
		if (existing != chatJournals.constEnd()) {
			return existing.value().get();
		}
		std::unique_ptr<IOperationStore> operations;
		std::unique_ptr<ISnapshotStore> snapshots;
		const QString path = q->chatDatabasePath(serviceId);
		if (databases && !path.isEmpty()) {
			operations = std::make_unique<CollabReplicaStorage>(databases,
				QStringLiteral("collab_chat"), path);
			snapshots = std::make_unique<CollabReplicaStorage>(databases,
				QStringLiteral("collab_chat"), path);
		}
		auto journal = std::make_shared<ChatJournal>(
			QStringLiteral("chat:%1").arg(serviceId), localSubject(),
			std::move(operations), std::move(snapshots));
		QString error;
		if (!journal->load(&error)) {
			qWarning() << "CollabHostService: chat journal load failed:" << error;
		}
		auto* result = journal.get();
		chatJournals.insert(serviceId, journal);
		return result;
	}

	qint64 authorityNowMs() const;
	QString selfPeerKey() const;
	QString selfUserHash() const;
	QString localEndpointText() const;
	AuthorityTermState& termState(const QString& serviceId);
	void persistVoterSnapshot(const QString& serviceId, const AuthorityVoterSnapshot& snapshot);
	void persistCurrentVoter(const QString& serviceId);
	QByteArray signAuthority(const QByteArray& data) const;
	std::optional<IdentityCard> sessionCardFor(const PeerId& peer);
	bool verifyAuthoritySignature(const PeerId& senderPeer, const AuthorityMessage& message);
	void refreshSessionCards();
	bool sessionConnected(const PeerId& peerId) const;
	void connectPeerEndpoint(const PeerId& peerId, const QString& endpoint);
	void sendSignedAuthority(const PeerId& peer, AuthorityMessage message);
	bool isLocalActiveLeader(const QString& serviceId) const;
	quint64 currentServiceEpoch(const QString& serviceId) const;
	bool isServiceWritable(const QString& serviceId) const;
	QStringList successorSubjectsFor(const ServiceDescriptor& descriptor) const;
	bool isSuccessorSubject(const ServiceDescriptor& descriptor, const QString& subject,
		QString* modeOut = nullptr, int* rankOut = nullptr) const;
	bool localHoldsAcceptedReplica(const QString& serviceId, QString* modeOut = nullptr) const;
	QString deputyModeForSubject(const ServiceDescriptor& descriptor, const QString& subject) const;
	void rememberServiceDescriptor(const QString& serviceId, const ServiceDescriptor& descriptor);
	void maybeSendStandbyOffer(const PeerId& peer, const QString& serviceId);
	void sendAuthorityHeartbeat(const QString& serviceId, const PeerId& onlyPeer = {});
	void sendAuthorityHeartbeats();
	void sendStandbyApplyTo(const PeerId& peer, const QString& serviceId);
	void sendStandbyApply(const PeerId& peer, const QString& serviceId);
	QStringList standbySubjectsForMessage(const QString& serviceId) const;
	void handleAuthorityMessage(const PeerId& peer, const QString& type, const QJsonObject& body);
	void handleAuthorityClaim(const PeerId& senderPeer, const AuthorityMessage& message);
	void handleAuthorityAck(const PeerId& senderPeer, const AuthorityMessage& message);
	void handleAuthorityChanged(const PeerId& senderPeer, const AuthorityMessage& message);
	void handleStandbyOffer(const PeerId& senderPeer, const AuthorityMessage& message);
	void handleStandbyResponse(const PeerId& senderPeer, const AuthorityMessage& message);
	void acceptStandbyOffer(const QString& serviceId, const PeerId& hostPeer,
		const QString& mode, bool rememberAccepted);
	void packReplicaState(const QString& serviceId, QJsonObject* outState) const;
	void restoreReplicaState(const QString& serviceId, const QJsonObject& state);
	void saveStandbyCheckpoint(const QString& serviceId, const QString& mode);
	bool promoteLocalToLeader(const QString& serviceId, quint64 newEpoch,
		const QString& reason, bool coldWithSnapshot, bool coldWithoutSnapshot,
		QString* error);
	void commitElectedCampaign(const QString& serviceId, const QString& reason);
	bool startTwoPhaseTransfer(const QString& serviceId, const PeerId& targetPeer,
		const QString& kind, QString* error);
	void handleTransferMessage(const PeerId& senderPeer, const AuthorityMessage& message);
	void handleHandbackMessage(const PeerId& senderPeer, const AuthorityMessage& message);
	void abortTransfer(const QString& serviceId, const QString& reason, bool notifyTarget);
	bool resolveTargetPeer(const QString& serviceId, const QString& target,
		PeerId* outPeer, QString* error) const;
	PeerId resolveSuccessorPeer(const QString& serviceId,
		const QString& successorSubject) const;
	void markAuthorityDegradedForPeer(const PeerId& peer);
	void recordFailoverDuration(const QString& serviceId, qint64 startMs);
	void tickAuthorityFailures();
	void advanceElectionForService(const QString& serviceId, qint64 nowMs);
	void sendCurrentClaim(const QString& serviceId);
	void maybeStartSelfCampaign(const QString& serviceId, qint64 nowMs);
	void startOrUpdateRebind(const QString& serviceId, const PeerId& leaderPeer,
		const QString& endpoint, const QString& reason);
	void driveRebind(const QString& serviceId);
	void noteRebindRights(const PeerId& senderPeer, const QString& serviceId);
	void noteRebindState(const PeerId& senderPeer, const QString& serviceId);
	void maybeFinishRebind(const QString& serviceId);
	void publishAuthorityState(const QString& serviceId);
	std::optional<ServiceDescriptor> knownServiceDescriptor(const QString& serviceId) const;
	bool senderIsServiceOwner(const PeerId& peer, const QString& serviceId) const;
	QString fanoutMode() const;
	void markFanoutDirty(const QString& serviceId = {});
	bool isLeaderFanoutTreeActive(const QString& serviceId) const;
	bool isLocalFanoutTreeActive(const QString& serviceId) const;
	bool isFromServiceLeader(const PeerId& sender, const QString& serviceId) const;
	QString endpointForFanoutPeer(const QString& serviceId, const QString& canonicalHex) const;
	void rebuildFanout(const QString& serviceId);
	void resetLocalFanout(const QString& serviceId);
	void tickFanout();
	void handleFanoutMessage(const PeerId& sender, const FanoutMessage& message);
	void handleFanoutFrame(const PeerId& sender, const QByteArray& payload);
	bool relayPresenceTree(const QString& serviceId, const QString& documentId,
		const CollabPresence& presence);
	void applyFanoutDownPresence(const FanoutFrame& frame, const QByteArray& body);
	void sendFanoutCapability(const QString& serviceId, const PeerId& toPeer = {});
	void sendFanoutAttach(const QString& serviceId, bool force);
	void handleFanoutPeerDisconnected(const PeerId& peer);
	void applyLeaderPresence(const PeerId& canonicalSender, const QString& serviceId,
		const QString& documentId, CollabPresence incoming);

	ServiceRuntime* runtimeFor(const QString& serviceId) const {
		const auto it = runtimes.constFind(serviceId);
		return it == runtimes.constEnd() ? nullptr : it.value().get();
	}

	DocumentRuntime* documentRuntime(ServiceRuntime& runtime,
		const QString& documentId) {
		const auto existing = runtime.documents.find(documentId);
		if (existing != runtime.documents.end()) {
			return existing.value().get();
		}
		auto created = std::make_shared<DocumentRuntime>(q, runtime.serviceId, documentId);
		auto* raw = created.get();
		runtime.documents.insert(documentId, std::move(created));
		return raw;
	}

	void syncLocalRuntimes() {
		for (auto it = runtimes.begin(); it != runtimes.end();) {
			if (it.value()->hosting && !localCatalog.service(it.key())) {
				it = runtimes.erase(it);
			}
			else {
				++it;
			}
		}

		for (const auto& descriptor : localCatalog.services()) {
			auto& runtime = runtimes[descriptor.id];
			if (!runtime) {
				runtime = std::make_shared<ServiceRuntime>();
				runtime->serviceId = descriptor.id;
			}
runtime->hosting = true;
	runtime->hostPeer.clear();
	runtime->isLeader = descriptor.authority.leader.isEmpty()
		|| descriptor.authority.leader == selfPeerKey();
	if (runtime->isLeader) {
		AuthorityState& st = authorityStates[descriptor.id];
		st.setTimings(authorityTimings);
		st.setService(descriptor.id);
		st.setOwner(authorityOwner(descriptor));
		st.setSuccessors(descriptor.authority.successors);
		if (st.leader() != selfPeerKey() || st.epoch() < descriptor.authority.epoch
			|| st.status() != AuthorityStatus::Running) {
			st.setLeader(selfPeerKey(), qMax(st.epoch(), descriptor.authority.epoch));
			st.setStatus(AuthorityStatus::Running);
		}
	}
	rememberServiceDescriptor(descriptor.id, descriptor);

	if (!runtime->documents.contains(descriptor.document.id)) {
				runtime->documents.insert(descriptor.document.id,
					std::make_shared<DocumentRuntime>(q, descriptor.id,
						descriptor.document.id));
			}
			for (auto it = runtime->documents.begin(); it != runtime->documents.end();) {
				if (it.key() != descriptor.document.id) {
					it = runtime->documents.erase(it);
				}
				else {
					++it;
				}
			}
		}
		if (network && !localCatalog.services().isEmpty()) {
			network->setGroupKeyAuthority(true);
		}
	}

	void removePeer(const PeerId& peer) {
		for (auto& runtime : runtimes) {
			runtime->peers.remove(peer);
		}
	}

	void clearGuestRuntimes() {
		bool joinedChanged = false;
		guestRights.clear();
		for (auto it = runtimes.begin(); it != runtimes.end();) {
			if (!it.value()->hosting) {
				it = runtimes.erase(it);
				joinedChanged = true;
			}
			else {
				it.value()->peers.clear();
				++it;
			}
		}
		if (joinedChanged) {
			q->notifyJoinedServicesChanged();
		}
	}

	void sendToChannel(const PeerId& peer, ChannelId channel, const QByteArray& payload) {
		if (!network) {
			return;
		}
		recordDebugEvent(peer, payload, QStringLiteral("out"));
		QString error;
		if (!network->send(peer, channel, payload, &error)) {
			qWarning() << "CollabHostService: cannot send to" << peer
				<< "on channel" << channel << error;
		}
	}

	void recordDebugEvent(const PeerId& peer, const QByteArray& payload,
		const QString& direction, const QString& serviceOverride = {}) {
		if (!q) {
			return;
		}
		const auto document = QJsonDocument::fromJson(payload);
		QJsonObject object = document.isObject()
			? document.object() : QJsonObject();
		QString serviceId = serviceOverride.isEmpty()
			? object.value(QStringLiteral("service")).toString()
			: serviceOverride;
		if (serviceId.isEmpty() && object.value(QStringLiteral("op")).isObject()) {
			const QString stream = object.value(QStringLiteral("op"))
				.toObject().value(QStringLiteral("stream")).toString();
			if (stream.startsWith(QStringLiteral("board:"))) {
				serviceId = stream.mid(QStringLiteral("board:").size());
			}
		}
		QString serviceName;
		if (const auto descriptor = localCatalog.service(serviceId)) {
			serviceName = descriptor->name;
		}
		else {
			for (const auto& catalog : remoteCatalogs) {
				if (const auto descriptor = catalog.service(serviceId)) {
					serviceName = descriptor->name;
					break;
				}
			}
		}
		const QString user = direction == QStringLiteral("out")
			? localSubject() : q->subjectForPeer(peer);
		const QJsonObject redacted = redactDebugObject(object);
		CollabDebugEvent event;
		event.timestampMs = QDateTime::currentMSecsSinceEpoch();
		event.direction = direction;
		event.serviceId = serviceId;
		event.serviceName = serviceName;
		event.user = user;
		event.payload = redacted.isEmpty()
			? payload : QJsonDocument(redacted).toJson(QJsonDocument::Compact);
		emit q->debugEvent(event);
	}

	QJsonObject redactDebugObject(const QJsonObject& object) const {
		QJsonObject result;
		for (auto it = object.constBegin(); it != object.constEnd(); it++) {
			const QString key = it.key();
			const QString lower = key.toLower();
			if (lower.contains(QStringLiteral("secret"))
				|| lower.contains(QStringLiteral("token"))
				|| lower.contains(QStringLiteral("password"))
				|| lower.contains(QStringLiteral("privatekey"))
				|| lower.contains(QStringLiteral("sessionkey"))) {
				result.insert(key, QStringLiteral("[secret]"));
			}
			else if (it.value().isObject()) {
				result.insert(key, redactDebugObject(it.value().toObject()));
			}
			else if (it.value().isArray()) {
				QJsonArray array;
				for (const auto& value : it.value().toArray()) {
					if (value.isObject()) {
						array.append(redactDebugObject(value.toObject()));
					}
					else {
						array.append(value);
					}
				}
				result.insert(key, array);
			}
			else {
				result.insert(key, it.value());
			}
		}
		return result;
	}

	void sendServicePayload(const PeerId& peer, const QByteArray& payload) {
		QByteArray out = payload;
		const QJsonObject object = QJsonDocument::fromJson(payload).object();
		const QString type = object.value(QStringLiteral("type")).toString();
		if (type == QLatin1String("text-insert") || type == QLatin1String("text-delete")
			|| type == QLatin1String("board-upsert") || type == QLatin1String("board-remove")
			|| type == QLatin1String("board-state")) {
			QJsonObject copy = object;
			const QString sid = copy.value(QStringLiteral("service")).toString();
			if (!copy.contains(QStringLiteral("epoch"))) {
				copy.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(currentServiceEpoch(sid))));
			}
			out = QJsonDocument(copy).toJson(QJsonDocument::Compact);
		}
		sendToChannel(peer, kCollabDocumentChannel, out);
	}

	void fanout(ServiceRuntime& runtime, const QByteArray& payload,
		const PeerId& except = {}) {
		for (const auto& peer : runtime.peers) {
			if (peer != except) {
				sendServicePayload(peer, payload);
			}
		}
	}

	void sendAccessToPeer(const PeerId& peer, const QString& serviceId, bool updated) {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return;
		}
		const QString subject = peerUsers.value(peer);
		const auto rights = rightsForSubject(serviceId,
			subject.isEmpty() ? QStringLiteral("all") : subject);
		if (!rights) {
			return;
		}
		sendToChannel(peer, kControlChannel, updated
			? AccessMessages::encodeAccessUpdated(serviceId, *rights)
			: AccessMessages::encodeAccessEffective(serviceId, *rights));
	}

	void broadcastAccess(const QString& serviceId, bool updated) {
		markFanoutDirty(serviceId);
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return;
		}
		for (const auto& peer : runtime->peers) {
			sendAccessToPeer(peer, serviceId, updated);
			for (auto it = runtime->documents.constBegin();
				it != runtime->documents.constEnd(); ++it) {
if (canPeerView(peer, serviceId, it.key())) {
	sendBoardState(peer, serviceId, it.key());
}
}
}
for (const auto& standbyPeer : authorityTerms.value(serviceId).standbyPeerModes.keys()) {
	sendStandbyApplyTo(standbyPeer, serviceId);
}
}

	void sendAccessDenied(const PeerId& peer, const QString& serviceId,
		const QString& key, const QString& documentId, const QString& reason) {
		AccessMessages::AccessDenied denied;
		denied.service = serviceId;
		denied.key = key;
		denied.scope = QStringLiteral("doc:%1").arg(documentId);
		denied.revision = policyRevisionFor(serviceId);
		denied.reason = reason;
		sendToChannel(peer, kControlChannel, AccessMessages::encodeAccessDenied(denied));
	}

	void handleServiceMessage(const PeerId& peer, const QByteArray& payload) {
		QString error;
		const auto message = CollabMessages::decode(payload, &error);
		if (!message) {
			return;
		}
		const QString serviceId = message->body.value(QStringLiteral("service")).toString();
		if (serviceId.isEmpty()) {
			return;
		}
		const QString documentId = message->body.value(QStringLiteral("doc")).toString();
		ServiceRuntime* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return;
		}
		if (message->type.startsWith(QStringLiteral("lock-"))) {
			handleLockMessage(peer, message->type, message->body);
			return;
		}
		if (message->type.startsWith(QStringLiteral("invite-"))) {
			handleInviteMessage(peer, message->type, message->body);
			return;
		}
		if (message->type == QStringLiteral("board-state")) {
			handleBoardState(peer, message->body);
			return;
		}

if (message->type == QStringLiteral("sync-request")) {
		if (!isLocalActiveLeader(serviceId) || documentId.isEmpty()) {
			return;
		}
		const int listenPortVal = message->body.value(QStringLiteral("listenPort")).toInt(0);
		if (listenPortVal > 0 && listenPortVal <= 65535) {
			peerListenPorts.insert(peer, static_cast<quint16>(listenPortVal));
		}
			const auto serviceDescriptor = localCatalog.service(serviceId);
			if (serviceDescriptor && !runtime->peers.contains(peer)
				&& runtime->peers.size() + 1
					>= serviceDescriptor->maxParticipants) {
				AccessMessages::AccessDenied denied;
				denied.service = serviceId;
				denied.key = QStringLiteral("service.join");
				denied.reason = QStringLiteral("Комната заполнена.");
				sendToChannel(peer, kControlChannel,
					AccessMessages::encodeAccessDenied(denied));
				return;
			}
			const QString guestSubject = q->subjectForPeer(peer);
if (!isTrustedSubject(serviceId, guestSubject)
	&& !lobbyApproved.contains(peer)
	&& !preApprovedMemberSubjects.value(serviceId).contains(guestSubject)) {
				if (serviceDescriptor
					&& serviceDescriptor->trustMode == ServiceTrustMode::Open) {
					roles[serviceId].insert(guestSubject, ServiceRole::Guest);
					if (storage) {
						QString roleError;
						storage->saveRole(serviceId, guestSubject,
							ServiceRole::Guest, &roleError);
					}
					recordAudit(serviceId, QStringLiteral("guest.open"),
						guestSubject, QString());
				}
				else {
					PendingGuest pending;
					pending.peer = peer;
					pending.subject = guestSubject;
					pending.displayName = QString::fromLatin1(peer);
					pending.requestedAtMs = QDateTime::currentMSecsSinceEpoch();
					pendingGuests[serviceId].insert(peer, pending);
					sendAccessDenied(peer, serviceId, QStringLiteral("service.join"),
						documentId, QStringLiteral("Ожидает подтверждения в гостевой комнате."));
					emit q->guestRequested(serviceId, peer, pending.displayName);
					emit q->guestChanged(serviceId);
					return;
				}
			}
			const auto document = runtime->documents.constFind(documentId);
			if (document == runtime->documents.constEnd()) {
				return;
			}
			sendAccessToPeer(peer, serviceId, false);
			if (!canPeerView(peer, serviceId, documentId)) {
				sendAccessDenied(peer, serviceId, viewKeyFor(serviceId, documentId),
					documentId, QStringLiteral("Нет права на просмотр."));
				return;
			}
			// Подключение к сервису даёт снимки всех его документов: дальше
			// правки приходят общим потоком с полем doc.
			for (auto it = runtime->documents.constBegin();
				it != runtime->documents.constEnd(); ++it) {
				if (!canPeerView(peer, serviceId, it.key())) {
					continue;
				}
				sendServicePayload(peer, CollabMessages::encodeSnapshot(
					*it.value()->text, *it.value()->board, serviceId, it.key()));
				sendBoardState(peer, serviceId, it.key());
			}
			runtime->peers.insert(peer);
			markFanoutDirty(serviceId);
			sendChatHistory(peer, serviceId);
			q->rebuildAdvertisedCatalog();
sendAuthorityHeartbeat(serviceId, peer);
	maybeSendStandbyOffer(peer, serviceId);
			return;
		}

if (message->type == QStringLiteral("snapshot")) {
		if (isLocalActiveLeader(serviceId) || documentId.isEmpty()) {
			return;
		}
		if (!runtime->hostPeer.isEmpty()
			&& normalizePeerId(peer) != normalizePeerId(runtime->hostPeer)) {
			return;
		}
			auto* document = documentRuntime(*runtime, documentId);
			QString snapshotError;
			document->text->applySnapshot(
				message->body.value(QStringLiteral("text")).toObject(), &snapshotError);
document->board->applySnapshot(
	message->body.value(QStringLiteral("board")).toObject(), &snapshotError);
	noteRebindState(peer, serviceId);
	return;
		}

		const bool isOperation = message->type == QStringLiteral("text-insert")
			|| message->type == QStringLiteral("text-delete")
			|| message->type == QStringLiteral("board-upsert")
			|| message->type == QStringLiteral("board-remove");
		if (!isOperation || documentId.isEmpty()) {
			return;
		}
if (isLocalActiveLeader(serviceId)) {
	const quint64 msgEpoch = static_cast<quint64>(
		message->body.value(QStringLiteral("epoch")).toInteger(0));
	if (termState(serviceId).draining
		|| (msgEpoch != 0 && msgEpoch != currentServiceEpoch(serviceId))) {
		metricCounter("redcomplex.collab.denied");
		sendAccessDenied(peer, serviceId, QStringLiteral("authority.epoch"),
			documentId, QStringLiteral("Устаревшая эпоха ведущего — переподключитесь."));
		sendAuthorityHeartbeat(serviceId, peer);
		return;
	}
}
else if (runtime->hosting) {
	metricCounter("redcomplex.collab.denied");
	sendAccessDenied(peer, serviceId, editKeyFor(serviceId, documentId),
		documentId, QStringLiteral("Этот узел больше не является ведущим сервиса."));
	return;
}
if (isLocalActiveLeader(serviceId)) {
	const bool boardOperation = message->type == QStringLiteral("board-upsert")
				|| message->type == QStringLiteral("board-remove");
			QString deniedKey = editKeyFor(serviceId, documentId);
			const bool allowed = boardOperation
				? canPeerPerformBoardOp(peer, serviceId, documentId, message->type,
					message->body, &deniedKey)
				: canPeerEdit(peer, serviceId, documentId);
			if (!allowed) {
				metricCounter("redcomplex.collab.denied");
				recordAudit(serviceId, QStringLiteral("board.op.denied"),
					QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer)),
					deniedKey);
				sendAccessDenied(peer, serviceId, deniedKey,
					documentId, QStringLiteral("Нет права на операцию с объектом доски."));
				return;
			}
		}

		auto documentIt = runtime->documents.find(documentId);
		if (documentIt == runtime->documents.end()) {
			if (runtime->hosting) {
				return;
			}
			documentRuntime(*runtime, documentId);
			documentIt = runtime->documents.find(documentId);
		}
		auto* document = documentIt.value().get();

		if (message->type == QStringLiteral("text-insert")) {
			const auto character = CollabTextChar::fromJson(
				message->body.value(QStringLiteral("char")).toObject());
			if (!character) {
				return;
			}
			document->text->applyInsert(*character);
		}
		else if (message->type == QStringLiteral("text-delete")) {
			const auto id = CollabCharId::fromJson(
				message->body.value(QStringLiteral("id")).toObject());
			if (!id) {
				return;
			}
			document->text->applyDelete(*id);
		}
		else if (message->type == QStringLiteral("board-upsert")) {
			const auto shape = CollabShape::fromJson(
				message->body.value(QStringLiteral("shape")).toObject());
			if (!shape) {
				return;
			}
			document->board->upsertRemote(*shape);
		}
		else if (message->type == QStringLiteral("board-remove")) {
			document->board->removeRemote(
				message->body.value(QStringLiteral("id")).toString());
		}

if (isLocalActiveLeader(serviceId)) {
	fanout(*runtime, payload, peer);
}
	}
};

qint64 CollabHostService::Private::authorityNowMs() const {
	return monotonicClock.isValid() ? monotonicClock.elapsed() + 1 : 1;
}

QString CollabHostService::Private::selfPeerKey() const {
	return network ? QString::fromLatin1(normalizePeerId(network->localPeerId())) : QString();
}

QString CollabHostService::Private::selfUserHash() const {
	if (network && !network->localIdentityCard().userHash.isEmpty()) {
		return network->localIdentityCard().userHash;
	}
	return users ? users->currentUserHash() : QString();
}

QString CollabHostService::Private::localEndpointText() const {
	if (!network || network->localPort() == 0) {
		return {};
	}
	QHostAddress host = QHostAddress::LocalHost;
	for (const QHostAddress& address : QNetworkInterface::allAddresses()) {
		if (address.protocol() == QAbstractSocket::IPv4Protocol
			&& !address.isLoopback()
			&& (address.toIPv4Address() & 0xffff0000u) != 0xa9fe0000u) {
			host = address;
			break;
		}
	}
	const QString text = host.toString();
	return host.protocol() == QAbstractSocket::IPv4Protocol
		? QStringLiteral("%1:%2").arg(text).arg(network->localPort())
		: QStringLiteral("[%1]:%2").arg(text).arg(network->localPort());
}

CollabHostService::Private::AuthorityTermState& CollabHostService::Private::termState(
	const QString& serviceId) {
	auto it = authorityTerms.find(serviceId);
	if (it == authorityTerms.end()) {
		AuthorityTermState state;
		state.campaign.setTimings(authorityTimings);
		it = authorityTerms.insert(serviceId, state);
	}
	if (!it->voterLoaded) {
		it->voterLoaded = true;
		if (storage) {
			AuthorityVoteRecord record;
			if (storage->loadAuthorityVote(serviceId, &record, nullptr)) {
				AuthorityVoterSnapshot snapshot;
				snapshot.maxSeenEpoch = record.maxSeenEpoch;
				snapshot.lastVotedEpoch = record.lastVotedEpoch;
				snapshot.votedCandidatePeerId = record.votedCandidatePeerId;
				snapshot.votedTermNonce = record.votedTermNonce;
				it->voter.setSnapshot(snapshot);
			}
		}
	}
	return it.value();
}

void CollabHostService::Private::persistVoterSnapshot(const QString& serviceId,
	const AuthorityVoterSnapshot& snapshot) {
	if (!storage) {
		return;
	}
	AuthorityVoteRecord record;
	record.serviceId = serviceId;
	record.maxSeenEpoch = snapshot.maxSeenEpoch;
	record.lastVotedEpoch = snapshot.lastVotedEpoch;
	record.votedCandidatePeerId = snapshot.votedCandidatePeerId;
	record.votedTermNonce = snapshot.votedTermNonce;
	storage->saveAuthorityVote(record, nullptr);
}

void CollabHostService::Private::persistCurrentVoter(const QString& serviceId) {
	persistVoterSnapshot(serviceId, termState(serviceId).voter.snapshot());
}

QByteArray CollabHostService::Private::signAuthority(const QByteArray& data) const {
	return network ? network->signTranscriptData(data) : QByteArray();
}

void CollabHostService::Private::refreshSessionCards() {
	if (!network) {
		return;
	}
	for (const auto& session : network->peers()) {
		sessionCards.insert(session.id, session.identity);
		if (!session.identity.userHash.isEmpty()) {
			peerUserHashByPeer.insert(session.id, session.identity.userHash);
		}
	}
}

std::optional<IdentityCard> CollabHostService::Private::sessionCardFor(
	const PeerId& peer) {
	refreshSessionCards();
	const auto exact = sessionCards.constFind(peer);
	if (exact != sessionCards.constEnd()) {
		return exact.value();
	}
	const QByteArray normalized = normalizePeerId(peer);
	for (auto it = sessionCards.constBegin(); it != sessionCards.constEnd(); ++it) {
		if (normalizePeerId(it.key()) == normalized) {
			return it.value();
		}
	}
	return std::nullopt;
}

bool CollabHostService::Private::verifyAuthoritySignature(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	if (message.signature.isEmpty()) {
		return false;
	}
	const auto card = sessionCardFor(senderPeer);
	if (!card || card->signPublicKey.isEmpty()) {
		return false;
	}
	const QByteArray expectedPeer = Identity::peerId(card->signPublicKey).toLatin1();
	if (!normalizePeerId(expectedPeer).isEmpty()
		&& normalizePeerId(expectedPeer) != normalizePeerId(senderPeer)) {
		return false;
	}
	const QByteArray signatureBytes = QByteArray::fromHex(message.signature.toLatin1());
	if (signatureBytes.isEmpty()) {
		return false;
	}
	return Identity::verify(card->signPublicKey,
		AuthorityMessages::signatureTranscript(message), signatureBytes);
}

bool CollabHostService::Private::sessionConnected(const PeerId& peerId) const {
	if (!network || peerId.isEmpty()) {
		return false;
	}
	const QByteArray normalized = normalizePeerId(peerId);
	if (normalized.isEmpty()) {
		return false;
	}
	for (const auto& session : network->peers()) {
		if (normalizePeerId(session.id) == normalized) {
			return true;
		}
	}
	return false;
}

void CollabHostService::Private::connectPeerEndpoint(const PeerId& peerId,
	const QString& endpoint) {
	if (!network || peerId.isEmpty() || sessionConnected(peerId)) {
		return;
	}
	const QString trimmed = endpoint.trimmed();
	const int colon = trimmed.lastIndexOf(QLatin1Char(':'));
	if (colon <= 0 || colon == trimmed.size() - 1) {
		return;
	}
	bool portOk = false;
	const quint16 port = trimmed.mid(colon + 1).toUShort(&portOk);
	QString host = trimmed.left(colon).trimmed();
	if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']'))) {
		host = host.mid(1, host.size() - 2);
	}
	QHostAddress address;
	if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0) {
		address = QHostAddress::LocalHost;
	}
	else {
		address.setAddress(host);
	}
	if (!portOk || port == 0 || address.isNull()) {
		return;
	}
	PeerInfo info;
	info.id = peerId;
	info.address = address;
	info.port = port;
	info.appId = QByteArrayLiteral("redcomplex.tools");
	network->connectToPeer(info, QString(), nullptr);
}

void CollabHostService::Private::sendSignedAuthority(const PeerId& peer,
	AuthorityMessage message) {
	const QByteArray raw = signAuthority(AuthorityMessages::signatureTranscript(message));
	if (raw.isEmpty()) {
		qWarning() << "CollabHostService: authority signing key unavailable, message skipped"
			<< message.type;
		return;
	}
	message.signature = QString::fromLatin1(raw.toHex());
	sendToChannel(peer, kControlChannel, AuthorityMessages::encode(message));
}

bool CollabHostService::Private::isLocalActiveLeader(const QString& serviceId) const {
	const auto* runtime = runtimeFor(serviceId);
	return runtime && runtime->hosting && runtime->isLeader;
}

namespace {

QString canonicalFanoutHex(const QByteArray& peer) {
	return QString::fromLatin1(normalizePeerId(peer));
}

} // namespace

QString CollabHostService::Private::fanoutMode() const {
	if (network && network->globalContext()) {
		return network->globalContext()
			->variable(QString::fromLatin1(SystemOptions::kCollabFanout),
				QString::fromLatin1(SystemOptions::kCollabFanoutStar)).toString();
	}
	return QString::fromLatin1(SystemOptions::kCollabFanoutStar);
}

void CollabHostService::Private::markFanoutDirty(const QString& serviceId) {
	if (serviceId.isEmpty()) {
		for (auto it = fanoutStates.begin(); it != fanoutStates.end(); ++it) {
			it.value().dirty = true;
		}
	}
	else {
		fanoutStates[serviceId].dirty = true;
	}
}

bool CollabHostService::Private::isLeaderFanoutTreeActive(const QString& serviceId) const {
	if (fanoutMode() != QLatin1String(SystemOptions::kCollabFanoutRelayTree)
		|| !isLocalActiveLeader(serviceId)) {
		return false;
	}
	const auto it = fanoutStates.constFind(serviceId);
	if (it == fanoutStates.constEnd() || !it->builtOnce || !it->router.isTreeActive()) {
		return false;
	}
	return it->builtEpoch == currentServiceEpoch(serviceId)
		&& it->epoch == currentServiceEpoch(serviceId) && !rebinds.contains(serviceId);
}

bool CollabHostService::Private::isLocalFanoutTreeActive(const QString& serviceId) const {
	if (isLocalActiveLeader(serviceId)) {
		return false;
	}
	const auto it = fanoutStates.constFind(serviceId);
	if (it == fanoutStates.constEnd() || !it->localActive || !it->router.localTreeActive()) {
		return false;
	}
	return it->epoch == currentServiceEpoch(serviceId)
		&& network && network->isRunning() && network->hasGroupRoomKey();
}

bool CollabHostService::Private::isFromServiceLeader(const PeerId& sender,
	const QString& serviceId) const {
	if (isLocalActiveLeader(serviceId)) {
		return false;
	}
	const auto* runtime = runtimeFor(serviceId);
	if (!runtime || runtime->hostPeer.isEmpty()) {
		return false;
	}
	const QByteArray senderNorm = normalizePeerId(sender);
	const QByteArray leaderNorm = normalizePeerId(runtime->hostPeer);
	return !senderNorm.isEmpty() && senderNorm == leaderNorm;
}

QString CollabHostService::Private::endpointForFanoutPeer(const QString& serviceId,
	const QString& canonicalHex) const {
	const auto it = fanoutStates.constFind(serviceId);
	if (it != fanoutStates.constEnd()) {
		const QString cached = it->endpoints.value(canonicalHex);
		if (!cached.isEmpty()) {
			return cached;
		}
	}
	quint16 port = 0;
	for (auto pit = peerListenPorts.constBegin(); pit != peerListenPorts.constEnd(); ++pit) {
		if (canonicalFanoutHex(pit.key()) == canonicalHex) {
			port = pit.value();
			break;
		}
	}
	if (port == 0 || !network) {
		return {};
	}
	QHostAddress host = QHostAddress::LocalHost;
	const QByteArray needle = normalizePeerId(canonicalHex.toLatin1());
	for (const auto& session : network->peers()) {
		if (normalizePeerId(session.id) == needle) {
			if (!session.address.isNull() && session.address != QHostAddress::Any
				&& session.address != QHostAddress::AnyIPv4
				&& session.address != QHostAddress::AnyIPv6) {
				host = session.address;
			}
			break;
		}
	}
	const QString hostText = host.toString();
	return host.protocol() == QAbstractSocket::IPv4Protocol
		? QStringLiteral("%1:%2").arg(hostText).arg(port)
		: QStringLiteral("[%1]:%2").arg(hostText).arg(port);
}

void CollabHostService::Private::rebuildFanout(const QString& serviceId) {
	if (!isLocalActiveLeader(serviceId)) {
		return;
	}
	auto& st = fanoutStates[serviceId];
	const quint64 epoch = currentServiceEpoch(serviceId);
	const auto context = network ? network->globalContext() : nullptr;
	int width = SystemOptions::kCollabFanoutWidthDefault;
	int fanoutThreshold = SystemOptions::kCollabFanoutThresholdDefault;
	if (context) {
		width = context->variable(QString::fromLatin1(SystemOptions::kCollabFanoutWidth), width).toInt();
		fanoutThreshold = context->variable(
			QString::fromLatin1(SystemOptions::kCollabFanoutThreshold), fanoutThreshold).toInt();
	}
	const QString selfCanonical = selfPeerKey();
	const auto* runtime = runtimeFor(serviceId);
	const auto descriptor = localCatalog.service(serviceId);
	const QString mainDocId = descriptor ? descriptor->document.id : QString();

	QVector<FanoutParticipant> participants;
	if (runtime && network) {
		for (const PeerId& peer : runtime->peers) {
			const QByteArray peerNorm = normalizePeerId(peer);
			if (peerNorm.isEmpty() || !sessionConnected(peerNorm)) {
				continue;
			}
			const QString hex = QString::fromLatin1(peerNorm);
			if (hex == selfCanonical) {
				continue;
			}
			FanoutParticipant p;
			p.peerId = hex;
			p.endpoint = endpointForFanoutPeer(serviceId, hex);
			p.relayConsent = st.relayConsent.value(hex, false);
			p.relayCapable = !p.endpoint.isEmpty();
			p.hasView = !mainDocId.isEmpty() && canPeerView(peerNorm, serviceId, mainDocId);
			for (const auto& session : network->peers()) {
				if (normalizePeerId(session.id) == peerNorm) {
					p.rttMs = session.rttMs;
					break;
				}
			}
			participants.append(p);
		}
	}

	const QStringList previousFanoutViewers = st.router.allViewers();
	st.router.setParameters(width, fanoutThreshold);
	st.router.recompute(selfCanonical, epoch, participants,
		fanoutMode() == QLatin1String(SystemOptions::kCollabFanoutRelayTree));
	st.epoch = epoch;
	st.builtEpoch = epoch;
	st.builtOnce = true;
	st.dirty = false;
	st.lastBuildMs = authorityNowMs();

	QSet<QString> nextMoved;
	for (const QString& child : st.movedChildren) {
		const QString parent = st.router.parentOf(child);
		if (!parent.isEmpty() && st.router.relayIds().contains(parent)
			&& st.router.childrenOf(parent).contains(child)) {
			nextMoved.insert(child);
		}
	}
	st.movedChildren = nextMoved;

	const auto updateRelaysGauge = [this]() {
		qint64 activeRelays = 0;
		for (auto it = fanoutStates.constBegin(); it != fanoutStates.constEnd(); ++it) {
			if (isLocalActiveLeader(it.key()) && it.value().router.isTreeActive()) {
				activeRelays += it.value().router.relayIds().size();
			}
		}
		metricGauge("redcomplex.collab.fanout.relays", activeRelays);
	};

	if (!st.router.isTreeActive()) {
		if (st.wasTreeActive) {
			FanoutMessage detach;
			detach.type = QStringLiteral("fanout-detach");
			detach.service = serviceId;
			detach.epoch = epoch;
			detach.topologyRevision = st.router.topologyRevision();
			detach.leaderPeerId = selfCanonical;
			const QByteArray payload = encodeFanoutMessage(detach);
			for (const auto& session : network->peers()) {
				if (sessionConnected(session.id)) {
					sendToChannel(session.id, kControlChannel, payload);
				}
			}
		}
		st.wasTreeActive = false;
		st.movedChildren.clear();
		updateRelaysGauge();
		return;
	}

	st.wasTreeActive = true;
	const QStringList relays = st.router.relayIds();
	const quint64 revision = st.router.topologyRevision();
	for (const QString& relay : relays) {
		FanoutMessage offer;
		offer.type = QStringLiteral("fanout-offer");
		offer.service = serviceId;
		offer.epoch = epoch;
		offer.topologyRevision = revision;
		offer.leaderPeerId = selfCanonical;
		offer.children = st.router.childrenOf(relay);
		sendToChannel(normalizePeerId(relay.toLatin1()), kControlChannel,
			encodeFanoutMessage(offer));
	}
	for (const QString& viewer : st.router.allViewers()) {
		const PeerId viewerBytes = normalizePeerId(viewer.toLatin1());
		if (!sessionConnected(viewerBytes)) {
			continue;
		}
		const QString parent = st.router.parentOf(viewer);
		const bool isRelay = relays.contains(viewer);
		FanoutMessage assign;
		assign.type = QStringLiteral("fanout-assign");
		assign.service = serviceId;
		assign.epoch = epoch;
		assign.topologyRevision = revision;
		assign.leaderPeerId = selfCanonical;
		assign.parentPeerId = parent;
		assign.parentEndpoint = parent == selfCanonical
			? localEndpointText() : endpointForFanoutPeer(serviceId, parent);
		if (assign.parentEndpoint.isEmpty()) {
			assign.parentEndpoint = QStringLiteral("127.0.0.1:%1").arg(network->localPort());
		}
		assign.isRelay = isRelay;
		assign.children = isRelay ? st.router.childrenOf(viewer) : QStringList();
		sendToChannel(viewerBytes, kControlChannel, encodeFanoutMessage(assign));
	}
	const QStringList currentViewers = st.router.allViewers();
	for (const QString& previous : previousFanoutViewers) {
		if (currentViewers.contains(previous)) {
			continue;
		}
		const PeerId prevBytes = normalizePeerId(previous.toLatin1());
		if (sessionConnected(prevBytes)) {
			FanoutMessage detach;
			detach.type = QStringLiteral("fanout-detach");
			detach.service = serviceId;
			detach.epoch = epoch;
			detach.topologyRevision = revision;
			detach.leaderPeerId = selfCanonical;
			sendToChannel(prevBytes, kControlChannel, encodeFanoutMessage(detach));
		}
	}
	updateRelaysGauge();

}

void CollabHostService::Private::resetLocalFanout(const QString& serviceId) {
	const auto it = fanoutStates.find(serviceId);
	if (it == fanoutStates.end()) {
		return;
	}
	it.value().localActive = false;
	it.value().epoch = 0;
	it.value().router.resetLocal();
	it.value().lastAttachSentMs.clear();
	it.value().movedChildren.clear();
}

void CollabHostService::Private::tickFanout() {
	const qint64 now = authorityNowMs();
	if (now - lastFanoutTickMs < 500) {
		return;
	}
	lastFanoutTickMs = now;
	const QStringList keys = fanoutStates.keys();
	for (const QString& serviceId : keys) {
		if (isLocalActiveLeader(serviceId)) {
			auto& st = fanoutStates[serviceId];
			if (st.dirty || !st.builtOnce || st.builtEpoch != currentServiceEpoch(serviceId)) {
				rebuildFanout(serviceId);
			}
			continue;
		}
		auto it = fanoutStates.find(serviceId);
		if (it == fanoutStates.end() || !it->localActive) {
			continue;
		}
		if (it->epoch != currentServiceEpoch(serviceId)
			|| !network || !network->isRunning()) {
			resetLocalFanout(serviceId);
			continue;
		}
		sendFanoutAttach(serviceId, false);
	}
}

void CollabHostService::Private::sendFanoutCapability(const QString& serviceId,
	const PeerId& toPeer) {
	if (!network || !network->isRunning()) {
		return;
	}
	const auto* runtime = runtimeFor(serviceId);
	PeerId target = toPeer;
	if (target.isEmpty() && runtime && !runtime->hosting) {
		target = runtime->hostPeer;
	}
	if (target.isEmpty() || isLocalActiveLeader(serviceId)) {
		return;
	}
	FanoutMessage cap;
	cap.type = QStringLiteral("fanout-capability");
	cap.service = serviceId;
	cap.epoch = currentServiceEpoch(serviceId);
	cap.relayAllowed = optionBool(SystemOptions::kCollabFanoutRelayAllowed,
		SystemOptions::kCollabFanoutRelayAllowedDefault);
	cap.listenPort = network->localPort();
	sendToChannel(target, kControlChannel, encodeFanoutMessage(cap));
}

void CollabHostService::Private::sendFanoutAttach(const QString& serviceId, bool force) {
	const auto it = fanoutStates.find(serviceId);
	if (it == fanoutStates.end() || !it->localActive || isLocalActiveLeader(serviceId)
		|| it->epoch != currentServiceEpoch(serviceId)) {
		return;
	}
	const QString parentHex = it->router.localParent();
	if (parentHex.isEmpty() || parentHex == selfPeerKey()) {
		return;
	}
	const PeerId parentBytes = normalizePeerId(parentHex.toLatin1());
	if (!sessionConnected(parentBytes)) {
		return;
	}
	const qint64 now = authorityNowMs();
	if (!force && now - it->lastAttachSentMs.value(parentHex, -100000) < 1500) {
		return;
	}
	it->lastAttachSentMs.insert(parentHex, now);
	FanoutMessage attach;
	attach.type = QStringLiteral("fanout-attach");
	attach.service = serviceId;
	attach.epoch = it->epoch;
	attach.topologyRevision = it->router.localTopologyRevision();
	attach.childPeerId = selfPeerKey();
	sendToChannel(parentBytes, kControlChannel, encodeFanoutMessage(attach));
}

void CollabHostService::Private::handleFanoutMessage(const PeerId& sender,
	const FanoutMessage& message) {
	if (!network || !network->isRunning()) {
		return;
	}
	const QString serviceId = message.service;
	const PeerId senderNorm = normalizePeerId(sender);
	if (senderNorm.isEmpty()) {
		return;
	}
	const QString senderHex = QString::fromLatin1(senderNorm);
	const quint64 currentEpoch = currentServiceEpoch(serviceId);
	const QString selfHex = selfPeerKey();

	if (message.type == QLatin1String("fanout-capability")) {
		auto& st = fanoutStates[serviceId];
		st.relayConsent.insert(senderHex, message.relayAllowed);
		if (message.listenPort > 0) {
			peerListenPorts.insert(sender, message.listenPort);
			const QByteArray bytes = normalizePeerId(sender);
			QHostAddress host = QHostAddress::LocalHost;
			for (const auto& session : network->peers()) {
				if (normalizePeerId(session.id) == bytes && !session.address.isNull()) {
					host = session.address;
					break;
				}
			}
			const QString hostText = host.toString();
			const QString endpoint = host.protocol() == QAbstractSocket::IPv4Protocol
				? QStringLiteral("%1:%2").arg(hostText).arg(message.listenPort)
				: QStringLiteral("[%1]:%2").arg(hostText).arg(message.listenPort);
			st.endpoints.insert(senderHex, endpoint);
		}
		if (isLocalActiveLeader(serviceId)) {
			st.dirty = true;
		}
		return;
	}

	if (message.type == QLatin1String("fanout-offer")) {
		if (!isFromServiceLeader(sender, serviceId) || message.epoch != currentEpoch) {
			return;
		}
		const auto* runtime = runtimeFor(serviceId);
		const QString leaderHex = canonicalFanoutHex(runtime->hostPeer);
		if (!message.leaderPeerId.isEmpty()
			&& canonicalFanoutHex(message.leaderPeerId.toLatin1()) != leaderHex) {
			return;
		}
		if (!optionBool(SystemOptions::kCollabFanoutRelayAllowed,
			SystemOptions::kCollabFanoutRelayAllowedDefault)) {
			FanoutMessage decline;
			decline.type = QStringLiteral("fanout-decline");
			decline.service = serviceId;
			decline.epoch = message.epoch;
			decline.topologyRevision = message.topologyRevision;
			decline.reason = QStringLiteral("disabled");
			sendToChannel(sender, kControlChannel, encodeFanoutMessage(decline));
			resetLocalFanout(serviceId);
			return;
		}
		auto& st = fanoutStates[serviceId];
		if (!st.router.applyLocalAssign(message.topologyRevision, message.epoch,
			leaderHex, true, message.children)) {
			return;
		}
		st.localActive = true;
		st.epoch = message.epoch;
		st.lastAttachSentMs.clear();
		FanoutMessage accept;
		accept.type = QStringLiteral("fanout-accept");
		accept.service = serviceId;
		accept.epoch = message.epoch;
		accept.topologyRevision = message.topologyRevision;
		sendToChannel(sender, kControlChannel, encodeFanoutMessage(accept));
		return;
	}

	if (message.type == QLatin1String("fanout-accept")) {
		return;
	}

	if (message.type == QLatin1String("fanout-decline")) {
		if (!isLocalActiveLeader(serviceId) || message.epoch != currentEpoch) {
			return;
		}
		auto it = fanoutStates.find(serviceId);
		if (it == fanoutStates.end()) {
			return;
		}
		it->relayConsent.insert(senderHex, false);
		it->router.noteRelayUnavailable(senderHex);
		rebuildFanout(serviceId);
		return;
	}

	if (message.type == QLatin1String("fanout-assign")) {
		if (!isFromServiceLeader(sender, serviceId) || message.epoch != currentEpoch) {
			return;
		}
		const auto* runtime = runtimeFor(serviceId);
		const QString leaderHex = canonicalFanoutHex(runtime->hostPeer);
		if (!message.leaderPeerId.isEmpty()
			&& canonicalFanoutHex(message.leaderPeerId.toLatin1()) != leaderHex) {
			return;
		}
		bool isRelay = message.isRelay;
		if (isRelay && !optionBool(SystemOptions::kCollabFanoutRelayAllowed,
			SystemOptions::kCollabFanoutRelayAllowedDefault)) {
			FanoutMessage decline;
			decline.type = QStringLiteral("fanout-decline");
			decline.service = serviceId;
			decline.epoch = message.epoch;
			decline.topologyRevision = message.topologyRevision;
			decline.reason = QStringLiteral("disabled");
			sendToChannel(sender, kControlChannel, encodeFanoutMessage(decline));
			return;
		}
		QString parentHex = canonicalFanoutHex(message.parentPeerId.toLatin1());
		if (parentHex.isEmpty()) {
			parentHex = leaderHex;
		}
		if (parentHex == selfHex) {
			return;
		}
		auto& st = fanoutStates[serviceId];
		if (!st.router.applyLocalAssign(message.topologyRevision, message.epoch,
			parentHex, isRelay, message.children)) {
			return;
		}
		st.localActive = true;
		st.epoch = message.epoch;
		st.lastAttachSentMs.clear();
		if (!message.parentEndpoint.isEmpty()) {
			st.endpoints.insert(parentHex, message.parentEndpoint);
		}
		if (parentHex != leaderHex) {
			connectPeerEndpoint(normalizePeerId(parentHex.toLatin1()), message.parentEndpoint);
			sendFanoutAttach(serviceId, true);
		}
		return;
	}

	if (message.type == QLatin1String("fanout-attach")) {
		const auto it = fanoutStates.find(serviceId);
		if (it == fanoutStates.end() || !it->localActive || !it->router.localIsRelay()) {
			return;
		}
		QString childHex = canonicalFanoutHex(message.childPeerId.toLatin1());
		if (childHex.isEmpty()) {
			childHex = senderHex;
		}
		if (childHex != senderHex) {
			return;
		}
		if (it->router.acceptAttach(childHex, message.topologyRevision, message.epoch)) {
			const auto* runtime = runtimeFor(serviceId);
			if (runtime && !runtime->hostPeer.isEmpty()
				&& canonicalFanoutHex(runtime->hostPeer) != selfPeerKey()) {
				FanoutMessage attached;
				attached.type = QStringLiteral("fanout-attached");
				attached.service = serviceId;
				attached.epoch = message.epoch;
				attached.topologyRevision = message.topologyRevision;
				attached.childPeerId = childHex;
				sendToChannel(runtime->hostPeer, kControlChannel,
					encodeFanoutMessage(attached));
			}
		}
		return;
	}

	if (message.type == QLatin1String("fanout-attached")) {
		if (!isLocalActiveLeader(serviceId) || message.epoch != currentEpoch) {
			return;
		}
		auto it = fanoutStates.find(serviceId);
		if (it == fanoutStates.end()
			|| message.topologyRevision != it->router.topologyRevision()) {
			return;
		}
		const QString childHex = canonicalFanoutHex(message.childPeerId.toLatin1());
		if (it->router.relayIds().contains(senderHex)
			&& it->router.childrenOf(senderHex).contains(childHex)) {
			it->movedChildren.insert(childHex);
		}
		return;
	}

	if (message.type == QLatin1String("fanout-detach")) {
		if (isFromServiceLeader(sender, serviceId) && message.epoch == currentEpoch) {
			resetLocalFanout(serviceId);
		}
		return;
	}
}

bool CollabHostService::Private::relayPresenceTree(const QString& serviceId,
	const QString& documentId, const CollabPresence& presence) {
	if (!network || !isLeaderFanoutTreeActive(serviceId)) {
		return false;
	}
	QByteArray origin = normalizePeerId(presence.peerId.toLatin1());
	if (origin.isEmpty()) {
		origin = normalizePeerId(network->localPeerId());
	}
	if (origin.isEmpty()) {
		return false;
	}
	const QByteArray payload = CollabMessages::encodePresence(presence, serviceId, documentId);
	const QByteArray sealed = network->sealGroupForOrigin(kCollabPresenceChannel, origin, payload);
	const QByteArray frame = FanoutFrameCodec::encode(serviceId, origin,
		presence.seq, true, 0, sealed);
	if (sealed.isEmpty() || frame.isEmpty()) {
		return false;
	}
	auto& st = fanoutStates[serviceId];
	QSet<QString> targetSet;
	for (const QString& id : st.router.downlinkPeerIds()) {
		targetSet.insert(id);
	}
	for (const QString& viewer : st.router.allViewers()) {
		if (!st.movedChildren.contains(viewer)) {
			targetSet.insert(viewer);
		}
	}
	QStringList targets = targetSet.values();
	targets.sort();
	qint64 sent = 0;
	for (const QString& hex : targets) {
		const PeerId peerBytes = normalizePeerId(hex.toLatin1());
		if (peerBytes.isEmpty() || !sessionConnected(peerBytes)) {
			continue;
		}
		if (network->send(peerBytes, kCollabPresenceChannel, frame, nullptr)) {
			sent++;
			st.rootPresenceCopies++;
		}
	}
	if (sent > 0) {
		metricCounter("redcomplex.collab.fanout.copies", sent);
	}
	return true;
}

void CollabHostService::Private::applyFanoutDownPresence(const FanoutFrame& frame,
	const QByteArray& body) {
	if (!network) {
		return;
	}
	QString error;
	const auto message = CollabMessages::decode(body, &error);
	if (!message) {
		return;
	}
	const QString serviceId = message->body.value(QStringLiteral("service")).toString();
	const QString documentId = message->body.value(QStringLiteral("doc")).toString();
	if (serviceId != frame.service || documentId.isEmpty()) {
		return;
	}
	const PeerId selfCanonical = normalizePeerId(network->localPeerId());
	const PeerId originPeer = normalizePeerId(frame.origin);
	if (originPeer.isEmpty() || originPeer == selfCanonical || frame.seq == 0) {
		return;
	}
	CollabPresence incoming = CollabPresence::fromJson(message->body);
	if (incoming.seq != frame.seq
		|| normalizePeerId(incoming.peerId.toLatin1()) != originPeer) {
		metricCounter("redcomplex.collab.presence.dropped");
		return;
	}
	const QString key = presenceKey(serviceId, documentId);
	auto& entries = presences[key];
	const auto existing = entries.constFind(originPeer);
	if (existing != entries.constEnd() && incoming.seq != 0
		&& incoming.seq <= existing.value().presence.seq) {
		metricCounter("redcomplex.collab.presence.dropped");
		return;
	}
	incoming.peerId = QString::fromLatin1(originPeer);
	incoming.name.clear();
	incoming.color.clear();
	incoming.doc = documentId;
	entries.insert(originPeer, PresenceEntry{ incoming, QDateTime::currentMSecsSinceEpoch() });
	metricCounter("redcomplex.collab.presence.messages");
	q->notifyPresenceChanged(serviceId, documentId);
}

void CollabHostService::Private::handleFanoutFrame(const PeerId& sender,
	const QByteArray& payload) {
	const auto frame = FanoutFrameCodec::decode(payload);
	if (!frame || !network || frame->hops > FanoutFrameCodec::kMaxHops) {
		return;
	}
	const QString& serviceId = frame->service;
	auto* runtime = runtimeFor(serviceId);
	if (!runtime) {
		return;
	}
	const QByteArray selfCanonical = normalizePeerId(network->localPeerId());
	const quint64 currentEpoch = currentServiceEpoch(serviceId);

	if (!frame->down) {
		if (isLocalActiveLeader(serviceId)) {
			auto it = fanoutStates.find(serviceId);
			if (it == fanoutStates.end() || it->epoch != currentEpoch) {
				return;
			}
			const QString originHex = QString::fromLatin1(frame->origin);
			if (!it->router.isViewer(originHex)) {
				metricCounter("redcomplex.collab.denied");
				return;
			}
			const auto body = network->openRelayedGroup(kCollabPresenceChannel,
				frame->origin, frame->groupFrame);
			if (!body) {
				metricCounter("redcomplex.collab.denied");
				return;
			}
			QString error;
			const auto decoded = CollabMessages::decode(*body, &error);
			if (!decoded || decoded->body.value(QStringLiteral("service")).toString() != serviceId) {
				return;
			}
			const QString doc = decoded->body.value(QStringLiteral("doc")).toString();
			if (doc.isEmpty()) {
				return;
			}
			CollabPresence incoming = CollabPresence::fromJson(decoded->body);
			const PeerId originPeer = normalizePeerId(frame->origin);
			if (incoming.seq != frame->seq || frame->seq == 0
				|| normalizePeerId(incoming.peerId.toLatin1()) != originPeer) {
				metricCounter("redcomplex.collab.presence.dropped");
				return;
			}
			if (!it->router.acceptFrame(frame->origin, kCollabPresenceChannel,
				frame->seq, authorityNowMs())) {
				return;
			}
			applyLeaderPresence(originPeer, serviceId, doc, incoming);
			return;
		}

		auto it = fanoutStates.find(serviceId);
		if (it == fanoutStates.end() || !it->localActive || !it->router.localIsRelay()
			|| it->epoch != currentEpoch || frame->hops >= FanoutFrameCodec::kMaxHops) {
			return;
		}
		const QString originHex = QString::fromLatin1(frame->origin);
		if (normalizePeerId(sender) != frame->origin
			|| !it->router.localAssignedChildren().contains(originHex)) {
			metricCounter("redcomplex.collab.denied");
			return;
		}
		if (!it->router.acceptFrame(frame->origin, kCollabPresenceChannel,
			frame->seq, authorityNowMs())) {
			return;
		}
		const QByteArray updated = FanoutFrameCodec::encode(serviceId, frame->origin,
			frame->seq, false, frame->hops + 1, frame->groupFrame);
		if (!updated.isEmpty() && !runtime->hostPeer.isEmpty()
			&& network->send(runtime->hostPeer, kCollabPresenceChannel, updated, nullptr)) {
			metricCounter("redcomplex.collab.fanout.copies");
		}
		return;
	}

	// DOWN: принимаем от лидера комнаты или от назначенного родителя-ретранслятора.
	const PeerId senderNorm = normalizePeerId(sender);
	const PeerId hostNorm = normalizePeerId(runtime->hostPeer);
	bool fromUpstream = !hostNorm.isEmpty() && senderNorm == hostNorm;
	auto stateIt = fanoutStates.find(serviceId);
	if (!fromUpstream && stateIt != fanoutStates.end() && stateIt->localActive) {
		const QString senderHex = QString::fromLatin1(senderNorm);
		fromUpstream = !senderHex.isEmpty() && senderHex == stateIt->router.localParent()
			&& stateIt->epoch == currentEpoch;
	}
	if (!fromUpstream) {
		return;
	}
	auto& st = fanoutStates[serviceId];
	if (st.localActive && st.epoch != currentEpoch) {
		return;
	}
	if (frame->origin == selfCanonical) {
		return;
	}
	const auto body = network->openRelayedGroup(kCollabPresenceChannel,
		frame->origin, frame->groupFrame);
	if (!body) {
		return;
	}
	if (!st.router.acceptFrame(frame->origin, kCollabPresenceChannel,
		frame->seq, authorityNowMs(), true)) {
		return;
	}
	applyFanoutDownPresence(*frame, *body);
	if (st.localActive && st.router.localIsRelay() && st.epoch == currentEpoch
		&& frame->hops < FanoutFrameCodec::kMaxHops) {
		const QByteArray updated = FanoutFrameCodec::encode(serviceId, frame->origin,
			frame->seq, true, frame->hops + 1, frame->groupFrame);
		if (updated.isEmpty()) {
			return;
		}
		qint64 forwarded = 0;
		for (const QString& childHex : st.router.localAttachedChildren()) {
			const PeerId childPeer = normalizePeerId(childHex.toLatin1());
			if (childPeer.isEmpty() || !sessionConnected(childPeer)) {
				continue;
			}
			if (network->send(childPeer, kCollabPresenceChannel, updated, nullptr)) {
				forwarded++;
			}
		}
		if (forwarded > 0) {
			metricCounter("redcomplex.collab.fanout.copies", forwarded);
		}
	}
}

void CollabHostService::Private::applyLeaderPresence(const PeerId& canonicalSender,
	const QString& serviceId, const QString& documentId, CollabPresence incoming) {
	const PeerId canonical = normalizePeerId(canonicalSender);
	if (canonical.isEmpty()) {
		return;
	}
	if (!canPeerView(canonical, serviceId, documentId)) {
		metricCounter("redcomplex.collab.denied");
		return;
	}
	const QString key = presenceKey(serviceId, documentId);
	auto& entries = presences[key];
	const auto existing = entries.constFind(canonical);
	if (existing != entries.constEnd() && incoming.seq != 0
		&& incoming.seq <= existing.value().presence.seq) {
		metricCounter("redcomplex.collab.presence.dropped");
		return;
	}
	incoming.peerId = QString::fromLatin1(canonical);
	incoming.name.clear();
	incoming.color.clear();
	incoming.doc = documentId;
	entries.insert(canonical, PresenceEntry{ incoming, QDateTime::currentMSecsSinceEpoch() });
	metricCounter("redcomplex.collab.presence.messages");
	q->notifyPresenceChanged(serviceId, documentId);
	relayPresence(serviceId, documentId, incoming, canonical);
}

void CollabHostService::Private::handleFanoutPeerDisconnected(const PeerId& peer) {
	const PeerId lostNorm = normalizePeerId(peer);
	const QString lostHex = QString::fromLatin1(lostNorm);
	for (auto it = fanoutStates.begin(); it != fanoutStates.end(); ++it) {
		const QString serviceId = it.key();
		if (isLocalActiveLeader(serviceId)) {
			rebuildFanout(serviceId);
		}
		else if (it->localActive && it->router.localParent() == lostHex) {
			// Временно шлём up напрямую ведущему, пока не придёт новый fanout-assign.
			const auto* runtime = runtimeFor(serviceId);
			const QString leaderHex = runtime ? canonicalFanoutHex(runtime->hostPeer) : QString();
			it->router.applyLocalAssign(it->router.localTopologyRevision(), it->epoch,
				leaderHex, false, {});
			it->localActive = !leaderHex.isEmpty();
			it->lastAttachSentMs.clear();
		}
	}
}

QJsonObject CollabHostService::diagnosticSummary() const {
	QJsonObject root;
	QJsonObject net;
	const bool netRunning = d->network && d->network->isRunning();
	net.insert(QStringLiteral("enabled"), d->network && d->network->isNetworkEnabled());
	net.insert(QStringLiteral("running"), netRunning);
	net.insert(QStringLiteral("port"), d->network ? static_cast<int>(d->network->localPort()) : 0);
	const QByteArray selfHex = d->network ? normalizePeerId(d->network->localPeerId()) : QByteArray();
	net.insert(QStringLiteral("peerId"), QString::fromLatin1(selfHex.left(12)));
	net.insert(QStringLiteral("e2e"), d->network && d->network->isE2EEnabled());
	net.insert(QStringLiteral("discovery"), d->network && d->network->isDiscoveryEnabled());
	if (d->network && d->network->globalContext()) {
		net.insert(QStringLiteral("discoveryOption"), d->network->globalContext()
			->variable(QStringLiteral("collab.discovery"), false).toBool());
	}
	net.insert(QStringLiteral("peers"), d->network ? d->network->peers().size() : 0);
	net.insert(QStringLiteral("relayedSessions"), d->network ? d->network->relayedSessionCount() : 0);
	if (d->network) {
		const TransportStats st = d->network->transportStats();
		net.insert(QStringLiteral("bytesSent"), static_cast<qint64>(st.bytesSent));
		net.insert(QStringLiteral("bytesReceived"), static_cast<qint64>(st.bytesReceived));
		net.insert(QStringLiteral("messagesDropped"), static_cast<qint64>(st.messagesDropped));
		QJsonArray peersArr;
		const auto sessions = d->network->peers();
		for (int i = 0; i < sessions.size() && i < 32; i++) {
			const auto& s = sessions.at(i);
			QJsonObject po;
			po.insert(QStringLiteral("peerId"),
				QString::fromLatin1(normalizePeerId(s.id).left(12)));
			po.insert(QStringLiteral("rttMs"), static_cast<qint64>(s.rttMs));
			po.insert(QStringLiteral("connectedAtMs"), static_cast<qint64>(s.connectedAtMs));
			peersArr.append(po);
		}
		net.insert(QStringLiteral("peerSample"), peersArr);
	}
	root.insert(QStringLiteral("network"), net);

	QJsonObject natObj;
	if (d->network) {
		const NatMappingInfo info = d->network->natMapping();
		natObj.insert(QStringLiteral("mode"), d->network->natMode());
		natObj.insert(QStringLiteral("mapped"), info.mapped);
		natObj.insert(QStringLiteral("method"), info.method);
		natObj.insert(QStringLiteral("status"), info.status);
		natObj.insert(QStringLiteral("cgnatOrDoubleNat"), info.cgnatOrDoubleNat);
		if (info.mapped && info.externalPort > 0) {
			natObj.insert(QStringLiteral("externalEndpoint"),
				QStringLiteral("%1:%2").arg(info.externalAddress.toString()).arg(info.externalPort));
		}
	}
	root.insert(QStringLiteral("nat"), natObj);
	root.insert(QStringLiteral("locks"), static_cast<int>(d->lockRegistry.leases(
		QDateTime::currentMSecsSinceEpoch()).size()));

	QJsonArray servicesArr;
	for (const auto& descriptor : d->localCatalog.services()) {
		QJsonObject so;
		so.insert(QStringLiteral("id"), descriptor.id);
		so.insert(QStringLiteral("name"), descriptor.name);
		so.insert(QStringLiteral("enabled"), descriptor.enabled);
		so.insert(QStringLiteral("maxParticipants"), static_cast<int>(descriptor.maxParticipants));
		const QString trustStr = descriptor.trustMode == ServiceTrustMode::Open ? QStringLiteral("open")
			: descriptor.trustMode == ServiceTrustMode::GuestRoom ? QStringLiteral("guest-room")
			: QStringLiteral("approval");
		so.insert(QStringLiteral("trustMode"), trustStr);
		const auto* rt = d->runtimeFor(descriptor.id);
		so.insert(QStringLiteral("peers"), rt ? rt->peers.size() : 0);
		so.insert(QStringLiteral("policyRevision"), static_cast<qint64>(d->policyRevisionFor(descriptor.id)));
		const auto policy = d->policies.constFind(descriptor.id);
		so.insert(QStringLiteral("policyRules"), policy != d->policies.constEnd()
			? policy->rules().size() : 0);
		const auto auth = authority(descriptor.id);
		QJsonObject authObj;
		if (auth) {
			authObj.insert(QStringLiteral("epoch"), static_cast<qint64>(auth->epoch()));
			authObj.insert(QStringLiteral("status"), authorityStatusName(auth->status()));
			authObj.insert(QStringLiteral("leader"), auth->leader());
			authObj.insert(QStringLiteral("owner"), auth->owner().left(12));
			authObj.insert(QStringLiteral("reason"), auth->reason());
			authObj.insert(QStringLiteral("successors"), auth->successors().size());
		}
		so.insert(QStringLiteral("authority"), authObj);
		so.insert(QStringLiteral("standbyCopy"), d->standbyDescriptors.contains(descriptor.id));
		QJsonObject fanObj;
		fanObj.insert(QStringLiteral("active"), d->isLeaderFanoutTreeActive(descriptor.id)
			|| d->isLocalFanoutTreeActive(descriptor.id));
		fanObj.insert(QStringLiteral("relays"), fanoutActiveRelayCount(descriptor.id));
		so.insert(QStringLiteral("fanout"), fanObj);
		servicesArr.append(so);
	}
	root.insert(QStringLiteral("services"), servicesArr);
	root.insert(QStringLiteral("joinedServices"), joinedServices().size());

	QJsonObject metricsObj;
	if (auto* metrics = MetricsService::active()) {
		const auto snapshot = metrics->snapshot();
		for (const auto& point : snapshot.points) {
			if (!point.name.startsWith(QStringLiteral("redcomplex.collab."))) {
				continue;
			}
			metricsObj.insert(point.name, point.isGauge
				? QJsonValue(point.doubleValue) : QJsonValue(point.intValue));
		}
	}
	root.insert(QStringLiteral("metrics"), metricsObj);

	auto sanitizeText = [](const QString& input) {
		QString text = input.left(160);
		static const QRegularExpression secretRe(
			QStringLiteral("(token|password|key)=([^\\s,;]+)"),
			QRegularExpression::CaseInsensitiveOption);
		text.replace(secretRe, QStringLiteral("\\1=***"));
		return text;
	};
	QVector<AuditEntry> auditAll;
	if (d->storage) {
		for (const auto& descriptor : d->localCatalog.services()) {
			QVector<AuditEntry> part;
			if (d->storage->loadAudit(descriptor.id, 25, &part, nullptr)) {
				auditAll += part;
			}
		}
	}
	std::sort(auditAll.begin(), auditAll.end(), [](const AuditEntry& a, const AuditEntry& b) {
		return a.timestampMs > b.timestampMs;
	});
	QJsonArray auditArr;
	for (int i = 0; i < auditAll.size() && i < 50; i++) {
		const auto& e = auditAll.at(i);
		QJsonObject ao;
		ao.insert(QStringLiteral("timestampMs"), static_cast<qint64>(e.timestampMs));
		ao.insert(QStringLiteral("service"), e.serviceId);
		ao.insert(QStringLiteral("action"), e.action);
		ao.insert(QStringLiteral("details"), sanitizeText(e.details));
		auditArr.append(ao);
	}
	root.insert(QStringLiteral("recentAudit"), auditArr);
	return root;
}

bool CollabHostService::isFanoutTreeActive(const QString& serviceId) const {

	return d->isLeaderFanoutTreeActive(serviceId) || d->isLocalFanoutTreeActive(serviceId);
}

int CollabHostService::fanoutActiveRelayCount(const QString& serviceId) const {
	const auto it = d->fanoutStates.constFind(serviceId);
	if (it == d->fanoutStates.constEnd() || !d->isLeaderFanoutTreeActive(serviceId)) {
		return 0;
	}
	return it->router.relayIds().size();
}

QString CollabHostService::fanoutLocalParent(const QString& serviceId) const {
	const auto it = d->fanoutStates.constFind(serviceId);
	if (it == d->fanoutStates.constEnd() || !it->localActive) {
		return {};
	}
	return it->router.localParent();
}

quint64 CollabHostService::rootPresenceCopiesSent(const QString& serviceId) const {
	return d->fanoutStates.value(serviceId).rootPresenceCopies;
}

quint64 CollabHostService::Private::currentServiceEpoch(const QString& serviceId) const {
	quint64 epoch = 0;
	const auto state = authorityStates.constFind(serviceId);
	if (state != authorityStates.constEnd()) {
		epoch = state.value().epoch();
	}
	const auto local = localCatalog.service(serviceId);
	if (local && local->authority.epoch > epoch) {
		epoch = local->authority.epoch;
	}
	const auto known = lastKnownDescriptors.constFind(serviceId);
	if (known != lastKnownDescriptors.constEnd() && known->authority.epoch > epoch) {
		epoch = known->authority.epoch;
	}
	return epoch;
}

bool CollabHostService::Private::isServiceWritable(const QString& serviceId) const {
	if (rebinds.contains(serviceId)) {
		return false;
	}
	const auto term = authorityTerms.constFind(serviceId);
	if (term != authorityTerms.constEnd() && (term->campaignActive || term->draining)) {
		return false;
	}
	const auto state = authorityStates.constFind(serviceId);
	if (state != authorityStates.constEnd() && state->status() != AuthorityStatus::Running) {
		return false;
	}
	const auto* runtime = runtimeFor(serviceId);
	if (!runtime) {
		return false;
	}
	if (isLocalActiveLeader(serviceId)) {
		const auto descriptor = localCatalog.service(serviceId);
		return descriptor && descriptor->enabled;
	}
	return !runtime->hostPeer.isEmpty();
}

QStringList CollabHostService::Private::successorSubjectsFor(
	const ServiceDescriptor& descriptor) const {
	return descriptor.authority.successors;
}

bool CollabHostService::Private::isSuccessorSubject(
	const ServiceDescriptor& descriptor, const QString& subject,
	QString* modeOut, int* rankOut) const {
	const QStringList successors = successorSubjectsFor(descriptor);
	for (int index = 0; index < successors.size(); ++index) {
		if (AuthorityIds::sameSuccessorSubject(successors.at(index), subject)) {
			if (modeOut) {
				*modeOut = deputyModeForSubject(descriptor, successors.at(index));
			}
			if (rankOut) {
				*rankOut = index;
			}
			return true;
		}
	}
	return false;
}

QString CollabHostService::Private::deputyModeForSubject(
	const ServiceDescriptor& descriptor, const QString& subject) const {
	for (const auto& deputy : descriptor.authority.deputies) {
		if (AuthorityIds::sameSuccessorSubject(deputy.subject, subject)) {
			return deputy.mode == QLatin1String("cold") ? QStringLiteral("cold")
				: QStringLiteral("hot");
		}
	}
	return QStringLiteral("hot");
}

bool CollabHostService::Private::localHoldsAcceptedReplica(
	const QString& serviceId, QString* modeOut) const {
	const auto it = acceptedStandbyModes.constFind(serviceId);
	if (it == acceptedStandbyModes.constEnd()) {
		return false;
	}
	if (modeOut) {
		*modeOut = it.value();
	}
	return true;
}

void CollabHostService::Private::rememberServiceDescriptor(const QString& serviceId,
	const ServiceDescriptor& descriptor) {
	lastKnownDescriptors.insert(serviceId, descriptor);
}

void CollabHostService::Private::maybeSendStandbyOffer(const PeerId& peer,
	const QString& serviceId) {
	const auto descriptor = localCatalog.service(serviceId);
	if (!descriptor || !network) {
		return;
	}
	QString mode;
	bool match = isSuccessorSubject(*descriptor, q->subjectForPeer(peer), &mode);
	if (!match && !peerUsers.value(peer).isEmpty()) {
		match = isSuccessorSubject(*descriptor,
			QStringLiteral("user:") + peerUsers.value(peer), &mode);
	}
	if (!match) {
		return;
	}
	sendToChannel(peer, kControlChannel, AuthorityMessages::encodeStandbyOffer(
		serviceId, mode, descriptor->authority.epoch));
}

QStringList CollabHostService::Private::standbySubjectsForMessage(
	const QString& serviceId) const {
	QSet<QString> subjects;
	for (const QString& roleKey : roles.value(serviceId).keys()) {
		subjects.insert(roleKey);
	}
	if (const auto descriptor = localCatalog.service(serviceId)) {
		if (!descriptor->owner.isEmpty()) {
			subjects.insert(descriptor->owner);
		}
	}
	const auto* runtime = runtimeFor(serviceId);
	if (runtime) {
		for (const auto& peer : runtime->peers) {
			const QString subj = q->subjectForPeer(peer);
			if (!subj.isEmpty()) {
				subjects.insert(subj);
			}
		}
	}
	return subjects.values();
}

void CollabHostService::Private::sendStandbyApplyTo(const PeerId& peer,
	const QString& serviceId) {
	const auto descriptor = localCatalog.service(serviceId)
		? localCatalog.service(serviceId) : lastKnownDescriptors.value(serviceId);
	if (!descriptor || !network) {
		return;
	}
	AuthorityMessage message;
	message.type = QStringLiteral("standby-apply");
	message.service = serviceId;
	message.descriptor = descriptor->toJson();
	message.policy = policies.value(serviceId).toJson();
	message.epoch = descriptor->authority.epoch;
	message.memberSubjects = standbySubjectsForMessage(serviceId);
	sendSignedAuthority(peer, message);
}

void CollabHostService::Private::sendStandbyApply(const PeerId& peer,
	const QString& serviceId) {
	sendStandbyApplyTo(peer, serviceId);
}

void CollabHostService::Private::sendAuthorityHeartbeat(const QString& serviceId,
	const PeerId& onlyPeer) {
	if (!isLocalActiveLeader(serviceId) || !network || !network->isRunning()) {
		return;
	}
	const auto descriptor = localCatalog.service(serviceId);
	if (!descriptor || !descriptor->enabled) {
		return;
	}
	const auto* runtime = runtimeFor(serviceId);
	const QString leader = selfPeerKey();
	if (leader.isEmpty()) {
		return;
	}
	QSet<QString> memberSet;
	memberSet.insert(leader);
	QSet<PeerId> recipients = runtime->peers;
	if (onlyPeer.isEmpty()) {
		for (const auto& session : network->peers()) {
			recipients.insert(session.id);
		}
	}
	else {
		recipients = { onlyPeer };
	}
	for (const auto& peer : runtime->peers) {
		const QString key = QString::fromLatin1(normalizePeerId(peer));
		if (!key.isEmpty()) {
			memberSet.insert(key);
		}
	}
	QStringList members = memberSet.values();
	members.sort();

	QJsonObject endpoints;
	endpoints.insert(leader, localEndpointText());
	for (const auto& peer : runtime->peers) {
		const QString key = QString::fromLatin1(normalizePeerId(peer));
		quint16 port = peerListenPorts.value(peer, 0);
		if (port == 0) {
			for (const auto& info : network->discoveredPeers()) {
				if (normalizePeerId(info.id) == normalizePeerId(peer)) {
					port = info.port;
					break;
				}
			}
		}
		QString host = QStringLiteral("127.0.0.1");
		for (const auto& session : network->peers()) {
			if (session.id == peer && !session.address.isNull()) {
				const QString sessionHost = session.address.toString();
				if (!session.address.isLoopback() && !sessionHost.isEmpty()) {
					host = sessionHost;
				}
			}
		}
		if (port != 0) {
			endpoints.insert(key, QStringLiteral("%1:%2").arg(host).arg(port));
		}
	}

	const quint64 epoch = qMax(descriptor->authority.epoch,
		authorityStates.value(serviceId).epoch());
	const quint64 revision = descriptor->revision;
	AuthorityMessage message;
	message.type = QStringLiteral("authority-heartbeat");
	message.service = serviceId;
	message.leader = leader;
	message.epoch = epoch;
	message.revision = revision;
	message.members = members;
	message.endpoints = endpoints;
	const QByteArray signature = signAuthority(AuthorityMessages::signatureTranscript(message));
	if (signature.isEmpty()) {
		return;
	}
	message.signature = QString::fromLatin1(signature.toHex());
	const QByteArray payload = AuthorityMessages::encode(message);
	for (const auto& peer : recipients) {
		sendToChannel(peer, kControlChannel, payload);
	}

	AuthorityState& state = authorityStates[serviceId];
	state.setTimings(authorityTimings);
	state.setService(serviceId);
	state.setOwner(authorityOwner(*descriptor));
	state.setSuccessors(descriptor->authority.successors);
	state.setEndpoint(endpoints.value(leader).toString());
	state.applyHeartbeat(leader, epoch, revision, members, authorityNowMs());
	auto& term = termState(serviceId);
	term.knownMembers = state.members();
	for (auto it = endpoints.constBegin(); it != endpoints.constEnd(); ++it) {
		term.memberEndpoints.insert(it.key(), it.value());
	}
	publishAuthorityState(serviceId);
}

void CollabHostService::Private::sendAuthorityHeartbeats() {
	for (const auto& descriptor : localCatalog.services()) {
		sendAuthorityHeartbeat(descriptor.id);
	}
}

void CollabHostService::Private::packReplicaState(const QString& serviceId,
	QJsonObject* outState) const {
	if (!outState) {
		return;
	}
	QJsonObject documents;
	const auto* runtime = runtimeFor(serviceId);
	if (runtime) {
		for (auto it = runtime->documents.constBegin(); it != runtime->documents.constEnd(); ++it) {
			const auto& doc = it.value();
			if (!doc) {
				continue;
			}
			QJsonObject entry;
			entry.insert(QStringLiteral("text"), doc->text->snapshot());
			entry.insert(QStringLiteral("board"), doc->board->snapshot());
			entry.insert(QStringLiteral("boardState"), doc->boardState->state());
			entry.insert(QStringLiteral("boardRevision"),
				QJsonValue(static_cast<qint64>(doc->boardState->revision())));
			documents.insert(it.key(), entry);
		}
	}
	QJsonObject state;
	state.insert(QStringLiteral("documents"), documents);
	*outState = state;
}

void CollabHostService::Private::restoreReplicaState(const QString& serviceId,
	const QJsonObject& state) {
	auto& runtimePtr = runtimes[serviceId];
	if (!runtimePtr) {
		runtimePtr = std::make_shared<ServiceRuntime>();
		runtimePtr->serviceId = serviceId;
	}
	auto* runtime = runtimePtr.get();
	const QJsonObject documents = state.value(QStringLiteral("documents")).toObject();
	for (auto it = documents.constBegin(); it != documents.constEnd(); ++it) {
		const QJsonObject entry = it.value().toObject();
		auto* doc = documentRuntime(*runtime, it.key());
		const QJsonObject textSnapshot = entry.value(QStringLiteral("text")).toObject();
		if (!textSnapshot.isEmpty()) {
			doc->text->applySnapshot(textSnapshot, nullptr);
		}
		const QJsonObject boardSnapshot = entry.value(QStringLiteral("board")).toObject();
		if (!boardSnapshot.isEmpty()) {
			doc->board->applySnapshot(boardSnapshot, nullptr);
		}
		const QJsonObject boardState = entry.value(QStringLiteral("boardState")).toObject();
		if (!boardState.isEmpty()) {
			const quint64 rev = static_cast<quint64>(
				qMax<qint64>(1, entry.value(QStringLiteral("boardRevision")).toInteger(1)));
			doc->boardState->applyLocal(boardState, rev + 2, QStringLiteral("promoted"));
		}
	}
}

void CollabHostService::Private::saveStandbyCheckpoint(const QString& serviceId,
	const QString& mode) {
	if (!storage || !network || !network->isRunning()) {
		return;
	}
	StandbySnapshotRecord record;
	record.serviceId = serviceId;
	record.mode = mode;
	const auto state = authorityStates.constFind(serviceId);
	record.epoch = state != authorityStates.constEnd() ? state->epoch()
		: currentServiceEpoch(serviceId);
	packReplicaState(serviceId, &record.state);
	const auto boardDoc = localCatalog.service(serviceId);
	record.revision = boardDoc ? boardDoc->revision : record.epoch;
	storage->saveStandbySnapshot(record, nullptr);
}

bool CollabHostService::Private::promoteLocalToLeader(const QString& serviceId,
	quint64 newEpoch, const QString& reason, bool coldWithSnapshot,
	bool coldWithoutSnapshot, QString* error) {
	ServiceDescriptor promoted;
	if (standbyDescriptors.contains(serviceId)) {
		promoted = standbyDescriptors.value(serviceId);
	}
	else if (lastKnownDescriptors.contains(serviceId)) {
		promoted = lastKnownDescriptors.value(serviceId);
	}
	else if (localCatalog.service(serviceId)) {
		promoted = *localCatalog.service(serviceId);
	}
	else {
		if (error) {
			*error = QStringLiteral("Нет дескриптора резерва для сервиса %1.").arg(serviceId);
		}
		return false;
	}

	const quint64 previousEpoch = currentServiceEpoch(serviceId);
	const quint64 epoch = qMax<quint64>(1, qMax(newEpoch, previousEpoch + (reason == QLatin1String("timeout") ? 0 : 1)));
	const QString originalOwner = authorityOwner(promoted);

	if (coldWithSnapshot) {
		if (storage) {
			StandbySnapshotRecord snapshot;
			if (storage->loadStandbySnapshot(serviceId, &snapshot, nullptr)
				&& !snapshot.state.isEmpty()) {
				restoreReplicaState(serviceId, snapshot.state);
			}
		}
	}

	auto& runtimePtr = runtimes[serviceId];
	if (!runtimePtr) {
		runtimePtr = std::make_shared<ServiceRuntime>();
		runtimePtr->serviceId = serviceId;
	}
	auto* runtime = runtimePtr.get();
	const QString mainDocId = promoted.document.id;
	if (!mainDocId.isEmpty() && !runtime->documents.contains(mainDocId)) {
		documentRuntime(*runtime, mainDocId);
	}
	for (auto it = runtime->documents.begin(); it != runtime->documents.end(); ++it) {
		if (it.value()) {
			it.value()->boardState->applyLocal(it.value()->boardState->state(),
				it.value()->boardState->revision() + 5, selfPeerKey());
		}
	}

	promoted.authority.epoch = epoch;
	promoted.authority.leader = selfPeerKey();
	promoted.authority.endpoint = localEndpointText();
	promoted.authority.owner = originalOwner;
	promoted.revision = qMax<quint64>(1, promoted.revision + 1);
	promoted.enabled = true;

	AccessPolicy replicaPolicy = standbyPolicies.value(serviceId);
	if (!replicaPolicy.revision() && policies.contains(serviceId)) {
		replicaPolicy = policies.value(serviceId);
	}
	if (!replicaPolicy.revision()) {
		replicaPolicy = AccessPolicy();
	}

	if (storage) {
		if (!storage->saveService(promoted, error)) {
			return false;
		}
		if (replicaPolicy.revision()) {
			storage->saveAccessPolicy(serviceId, replicaPolicy, error);
		}
	}
	if (replicaPolicy.revision()) {
		policies.insert(serviceId, replicaPolicy);
	}

	localCatalog.addOrUpdate(promoted);
	rememberServiceDescriptor(serviceId, promoted);
	standbyDescriptors.remove(serviceId);
	standbyPolicies.remove(serviceId);
	QSet<QString> approvedMembers;
	for (const QString& subj : standbyMemberSubjects.value(serviceId)) {
		approvedMembers.insert(subj);
	}
	for (const QString& roleSubj : roles.value(serviceId).keys()) {
		approvedMembers.insert(roleSubj);
	}
	preApprovedMemberSubjects[serviceId] = approvedMembers;
	acceptedStandbyModes.remove(serviceId);
	runtime->hosting = true;
	runtime->isLeader = true;
	runtime->hostPeer.clear();
	runtime->peers.clear();
	syncLocalRuntimes();

	auto& state = authorityStates[serviceId];
	state.setTimings(authorityTimings);
	state.setService(serviceId);
	state.setOwner(originalOwner);
	state.setSuccessors(promoted.authority.successors);
	state.setEndpoint(promoted.authority.endpoint);
	state.setLeader(selfPeerKey(), epoch);
	state.setStatus(coldWithoutSnapshot ? AuthorityStatus::Degraded : AuthorityStatus::Running);
	state.setReason(coldWithoutSnapshot
		? QStringLiteral("cold-no-snapshot") : reason);
	state.applyHeartbeat(selfPeerKey(), epoch, promoted.revision,
		termState(serviceId).knownMembers, authorityNowMs());
	state.setStatus(coldWithoutSnapshot ? AuthorityStatus::Degraded : AuthorityStatus::Running);
	state.setReason(coldWithoutSnapshot
		? QStringLiteral("Резерв без снимка — только чтение до возвращения владельца")
		: reason);
	state.setEndpoint(promoted.authority.endpoint);

	auto& term = termState(serviceId);
	term.campaignActive = false;
	term.campaign.stopCampaign();
	term.voter.recordObservedEpoch(epoch);
	persistCurrentVoter(serviceId);

	q->clearLocks(serviceId);
	q->rebuildAdvertisedCatalog();

	AuthorityMessage changed;
	changed.type = QStringLiteral("authority-changed");
	changed.service = serviceId;
	changed.owner = originalOwner;
	changed.leader = selfPeerKey();
	changed.endpoint = promoted.authority.endpoint;
	changed.epoch = epoch;
	changed.revision = promoted.revision;
	changed.reason = reason;
	changed.termNonce = QUuid::createUuid().toString(QUuid::WithoutBraces).left(16);
	if (network) {
		for (const auto& session : network->peers()) {
			sendSignedAuthority(session.id, changed);
		}
	}
	sendAuthorityHeartbeat(serviceId);
	saveStandbyCheckpoint(serviceId, QStringLiteral("leader"));
	metricCounter("redcomplex.collab.failover.count");
	auto& failoverTerm = termState(serviceId);
	if (failoverTerm.failoverStartedMs > 0) {
		recordFailoverDuration(serviceId, failoverTerm.failoverStartedMs);
		failoverTerm.failoverStartedMs = 0;
	}
	q->notifyAuthorityChanged(serviceId);
	emit q->servicesChanged();
	return true;
}

void CollabHostService::Private::commitElectedCampaign(const QString& serviceId,
	const QString& reason) {
	const auto& term = authorityTerms.value(serviceId);
	const quint64 epoch = term.campaign.epoch();
	QString error;
	if (promoteLocalToLeader(serviceId, epoch, reason, false, false, &error)) {
		recordAudit(serviceId, QStringLiteral("authority.elected"), selfPeerKey(),
			QStringLiteral("epoch=%1 reason=%2").arg(epoch).arg(reason));
	}
	else {
		qWarning() << "CollabHostService: elected promotion failed for" << serviceId << error;
	}
}

std::optional<ServiceDescriptor> CollabHostService::Private::knownServiceDescriptor(
	const QString& serviceId) const {
	if (const auto local = localCatalog.service(serviceId)) {
		return *local;
	}
	if (standbyDescriptors.contains(serviceId)) {
		return standbyDescriptors.value(serviceId);
	}
	if (lastKnownDescriptors.contains(serviceId)) {
		return lastKnownDescriptors.value(serviceId);
	}
	for (auto it = remoteCatalogs.constBegin(); it != remoteCatalogs.constEnd(); ++it) {
		if (const auto remote = it.value().service(serviceId)) {
			return *remote;
		}
	}
	return std::nullopt;
}

bool CollabHostService::Private::senderIsServiceOwner(const PeerId& peer,
	const QString& serviceId) const {
	const auto descriptor = knownServiceDescriptor(serviceId);
	if (!descriptor) {
		return false;
	}
	const QString owner = descriptor->authority.owner.isEmpty()
		? descriptor->owner : descriptor->authority.owner;
	const QString subject = q->subjectForPeer(peer);
	if (!subject.isEmpty() && (subject == owner
		|| AuthorityIds::sameSuccessorSubject(subject, owner))) {
		return true;
	}
	if (network) {
		for (const auto& session : network->peers()) {
			if (session.id == peer && !session.identity.userHash.isEmpty()
				&& session.identity.userHash == AuthorityIds::userHashFromSubject(owner)) {
				return true;
			}
		}
	}
	return false;
}

PeerId CollabHostService::Private::resolveSuccessorPeer(const QString& serviceId,
	const QString& successorSubject) const {
	Q_UNUSED(serviceId);
	if (successorSubject.trimmed().isEmpty()) {
		return {};
	}
	if (network) {
		for (const auto& session : network->peers()) {
			const QString canonicalPeer = QString::fromLatin1(normalizePeerId(session.id));
			const QString subj = session.identity.userHash.isEmpty()
				? QStringLiteral("peer:") + canonicalPeer
				: QStringLiteral("user:") + session.identity.userHash;
			if (AuthorityIds::sameSuccessorSubject(successorSubject, subj)
				|| successorSubject.compare(canonicalPeer, Qt::CaseInsensitive) == 0) {
				return session.id;
			}
		}
	}
	for (auto it = peerUserHashByPeer.constBegin(); it != peerUserHashByPeer.constEnd(); ++it) {
		if (AuthorityIds::sameSuccessorSubject(successorSubject, it.value())
			|| AuthorityIds::sameSuccessorSubject(successorSubject,
				QStringLiteral("user:") + it.value())) {
			return it.key();
		}
	}
	return {};
}

bool CollabHostService::Private::resolveTargetPeer(const QString& serviceId,
	const QString& target, PeerId* outPeer, QString* error) const {
	Q_UNUSED(serviceId);
	const QString trimmed = target.trimmed();
	if (trimmed.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не указана цель передачи полномочий.");
		}
		return false;
	}
	QString hexPart = trimmed;
	if (hexPart.startsWith(QLatin1String("peer:"))) {
		hexPart = hexPart.mid(5).trimmed();
	}
	const QByteArray asPeerId = normalizePeerId(hexPart.toLatin1());
	if (!asPeerId.isEmpty()) {
		if (outPeer) {
			*outPeer = asPeerId;
		}
		return true;
	}
	const QString bareHash = AuthorityIds::userHashFromSubject(trimmed);
	if (network) {
		for (const auto& session : network->peers()) {
			if (!session.identity.userHash.isEmpty()
				&& session.identity.userHash.compare(bareHash, Qt::CaseInsensitive) == 0) {
				if (outPeer) {
					*outPeer = session.id;
				}
				return true;
			}
		}
	}
	for (auto it = peerUserHashByPeer.constBegin(); it != peerUserHashByPeer.constEnd(); ++it) {
		if (it.value().compare(bareHash, Qt::CaseInsensitive) == 0
			&& (!network || sessionConnected(it.key()))) {
			if (outPeer) {
				*outPeer = it.key();
			}
			return true;
		}
	}
	if (error) {
		*error = QStringLiteral("Пир для цели '%1' сейчас не подключён.").arg(target);
	}
	return false;
}

void CollabHostService::Private::handleAuthorityMessage(const PeerId& peer,
	const QString& type, const QJsonObject& body) {
	QString error;
	const auto message = AuthorityMessages::fromDecoded(type, body, &error);
	if (!message) {
		return;
	}
	refreshSessionCards();

	if (type == QLatin1String("standby-offer")) {
		handleStandbyOffer(peer, *message);
		return;
	}
	if (type == QLatin1String("standby-response")) {
		handleStandbyResponse(peer, *message);
		return;
	}
	if (type == QLatin1String("standby-apply")) {
		if (!verifyAuthoritySignature(peer, *message)) {
			metricCounter("redcomplex.collab.denied");
			return;
		}
		const auto* runtime = runtimeFor(message->service);
		if (!runtime) {
			return;
		}
		const QByteArray hostKey = normalizePeerId(runtime->hostPeer);
		if (hostKey.isEmpty() || hostKey != normalizePeerId(peer)) {
			return;
		}
		const auto descriptor = ServiceDescriptor::fromJson(message->descriptor, &error);
		if (!descriptor || descriptor->id != message->service) {
			return;
		}
		const auto policy = AccessPolicy::fromJson(message->policy, &error);
		standbyDescriptors.insert(message->service, *descriptor);
		if (policy) {
			standbyPolicies.insert(message->service, *policy);
		}
		if (!message->memberSubjects.isEmpty()) {
			standbyMemberSubjects.insert(message->service, message->memberSubjects);
		}
		rememberServiceDescriptor(message->service, *descriptor);
		QString mode = acceptedStandbyModes.value(message->service);
		if (mode.isEmpty()) {
			mode = QStringLiteral("hot");
		}
		saveStandbyCheckpoint(message->service, mode);
		q->notifyAuthorityChanged(message->service);
		emit q->servicesChanged();
		return;
	}
	if (type == QLatin1String("authority-heartbeat")) {
		if (!verifyAuthoritySignature(peer, *message)
			|| AuthorityIds::peerKey(message->leader) != QString::fromLatin1(normalizePeerId(peer))) {
			metricCounter("redcomplex.collab.denied");
			return;
		}
		const QString serviceId = message->service;
		const QByteArray senderCanonicalPeer = normalizePeerId(peer);
		if (isLocalActiveLeader(serviceId)) {
			const QString incomingLeader = AuthorityIds::peerKey(message->leader);
			const quint64 currentEpoch = currentServiceEpoch(serviceId);
			if (incomingLeader != selfPeerKey() && message->epoch > currentEpoch) {
				// Валидный heartbeat новой эпохи от другого лидера изолирует нашу старую эпоху.
				runtimeFor(serviceId)->isLeader = false;
				if (auto descriptor = localCatalog.service(serviceId)) {
					ServiceDescriptor demoted = *descriptor;
					demoted.authority.epoch = message->epoch;
					demoted.authority.leader = incomingLeader;
					demoted.authority.endpoint = message->endpoints.value(incomingLeader).toString();
					localCatalog.addOrUpdate(demoted);
					rememberServiceDescriptor(serviceId, demoted);
					if (storage) {
						storage->saveService(demoted, nullptr);
					}
				}
				AuthorityState& st = authorityStates[serviceId];
				st.setTimings(authorityTimings);
				st.setEndpoint(message->endpoints.value(incomingLeader).toString());
				st.applyHeartbeat(incomingLeader, message->epoch, message->revision,
					message->members, authorityNowMs());
				st.setStatus(AuthorityStatus::Standby);
				st.setReason(QStringLiteral("timeout"));
				auto& term = termState(serviceId);
				term.knownMembers = st.members();
				term.fastElectionAtMs = 0;
				term.campaignActive = false;
				term.campaign.stopCampaign();
				q->clearLocks(serviceId);
				publishAuthorityState(serviceId);
				emit q->servicesChanged();
			}
			return;
		}
		auto* runtime = runtimeFor(serviceId);
		if (!runtime) {
			if (!lastKnownDescriptors.contains(serviceId)
				&& !standbyDescriptors.contains(serviceId)) {
				return;
			}
			auto created = std::make_shared<ServiceRuntime>();
			created->serviceId = serviceId;
			created->hostPeer = senderCanonicalPeer;
			runtimes.insert(serviceId, created);
			runtime = created.get();
		}
		if (!runtime->isLeader) {
			runtime->hostPeer = senderCanonicalPeer;
		}
		AuthorityState& st = authorityStates[serviceId];
		st.setTimings(authorityTimings);
		st.setService(serviceId);
		const auto desc = knownServiceDescriptor(serviceId);
		if (desc) {
			st.setOwner(authorityOwner(*desc));
			st.setSuccessors(desc->authority.successors);
		}
		const quint64 previousEpoch = st.epoch();
		const qint64 now = authorityNowMs();
		if (!st.applyHeartbeat(message->leader, message->epoch, message->revision,
			message->members, now)) {
			return;
		}
		if (!message->endpoint.isEmpty()) {
			st.setEndpoint(message->endpoint);
		}
		else {
			const QString leaderEp = message->endpoints.value(AuthorityIds::peerKey(message->leader)).toString();
			if (!leaderEp.isEmpty()) {
				st.setEndpoint(leaderEp);
			}
		}
		st.setReason(QString());
		auto& term = termState(serviceId);
		term.knownMembers = st.members();
		for (auto it = message->endpoints.constBegin(); it != message->endpoints.constEnd(); ++it) {
			term.memberEndpoints.insert(it.key(), it.value());
		}
		const quint64 beforeMax = term.voter.snapshot().maxSeenEpoch;
		term.voter.recordObservedEpoch(message->epoch);
		if (term.voter.snapshot().maxSeenEpoch != beforeMax) {
			persistCurrentVoter(serviceId);
		}
		if (message->epoch > previousEpoch) {
			q->clearLocks(serviceId);
		}
		publishAuthorityState(serviceId);
		return;
	}
	if (type == QLatin1String("authority-changed")) {
		handleAuthorityChanged(peer, *message);
		return;
	}
	if (type == QLatin1String("authority-claim")) {
		handleAuthorityClaim(peer, *message);
		return;
	}
	if (type == QLatin1String("authority-ack")) {
		handleAuthorityAck(peer, *message);
		return;
	}
	if (type == QLatin1String("authority-transfer")) {
		if (verifyAuthoritySignature(peer, *message)) {
			handleTransferMessage(peer, *message);
		}
		else {
			metricCounter("redcomplex.collab.denied");
		}
		return;
	}
	if (type == QLatin1String("authority-handback")) {
		if (verifyAuthoritySignature(peer, *message)) {
			handleHandbackMessage(peer, *message);
		}
		else {
			metricCounter("redcomplex.collab.denied");
		}
		return;
	}
}

void CollabHostService::Private::handleStandbyOffer(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	auto* runtime = runtimeFor(message.service);
	if (!runtime || normalizePeerId(runtime->hostPeer) != normalizePeerId(senderPeer)) {
		return;
	}
	const QString mode = message.mode == QLatin1String("cold")
		? QStringLiteral("cold") : QStringLiteral("hot");
	QString policyValue = QStringLiteral("ask");
	if (network && network->globalContext()) {
		policyValue = network->globalContext()->variable(
			QStringLiteral("collab.autoStandby"), QStringLiteral("ask")).toString().trimmed().toLower();
	}
	if (policyValue == QLatin1String("always")) {
		acceptStandbyOffer(message.service, senderPeer, mode, true);
	}
	else if (policyValue == QLatin1String("never")) {
		standbyDescriptors.remove(message.service);
		standbyPolicies.remove(message.service);
		acceptedStandbyModes.remove(message.service);
		if (storage) {
			storage->removeStandbySnapshot(message.service, nullptr);
		}
		sendToChannel(senderPeer, kControlChannel, AuthorityMessages::encodeStandbyResponse(
			message.service, mode, message.epoch, false, QStringLiteral("never")));
		emit q->servicesChanged();
	}
	else {
		StandbyOfferState offer;
		offer.hostPeer = senderPeer;
		offer.mode = mode;
		offer.epoch = message.epoch;
		pendingStandbyOffers.insert(message.service, offer);
		emit q->standbyOffered(message.service, mode);
	}
}

void CollabHostService::Private::acceptStandbyOffer(const QString& serviceId,
	const PeerId& hostPeer, const QString& mode, bool rememberAccepted) {
	pendingStandbyOffers.remove(serviceId);
	if (rememberAccepted) {
		acceptedStandbyModes.insert(serviceId, mode);
	}
	sendToChannel(hostPeer, kControlChannel, AuthorityMessages::encodeStandbyResponse(
		serviceId, mode, currentServiceEpoch(serviceId), true));
	// Клиент-заместитель уже подписан на поток сервиса; запрашиваем актуальные снимки
	// у ведущего дополнительно через sync-request на все локальные документы сервиса.
	if (auto* runtime = runtimeFor(serviceId)) {
		for (auto it = runtime->documents.constBegin(); it != runtime->documents.constEnd(); ++it) {
			sendServicePayload(hostPeer, CollabMessages::encodeSyncRequest(serviceId, it.key(),
				network ? network->localPort() : 0));
		}
	}
	emit q->servicesChanged();
}

void CollabHostService::Private::handleStandbyResponse(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	if (!isLocalActiveLeader(message.service)) {
		return;
	}
	auto& term = termState(message.service);
	const QString mode = message.mode == QLatin1String("cold")
		? QStringLiteral("cold") : QStringLiteral("hot");
	if (message.accepted) {
		term.standbyPeerModes.insert(senderPeer, mode);
	}
	else {
		term.standbyPeerModes.remove(senderPeer);
	}
	if (const auto local = localCatalog.service(message.service)) {
		ServiceDescriptor updated = *local;
		if (!updated.authority.deputies.isEmpty() || !updated.authority.successors.isEmpty()) {
			if (updated.authority.deputies.isEmpty()) {
				updated.authority.syncDeputiesFromSuccessors();
			}
			const QString subj = q->subjectForPeer(senderPeer);
			for (auto& deputy : updated.authority.deputies) {
				if (AuthorityIds::sameSuccessorSubject(deputy.subject, subj)) {
					deputy.accepted = message.accepted;
					deputy.mode = mode;
				}
			}
			updated.authority.syncSuccessorsFromDeputies();
			localCatalog.addOrUpdate(updated);
			rememberServiceDescriptor(message.service, updated);
			if (storage) {
				storage->saveService(updated, nullptr);
			}
		}
	}
	if (message.accepted) {
		sendStandbyApplyTo(senderPeer, message.service);
		if (const auto* rt = runtimeFor(message.service)) {
			for (auto it = rt->documents.constBegin(); it != rt->documents.constEnd(); ++it) {
				if (it.value()) {
					sendServicePayload(senderPeer,
						CollabMessages::encodeSnapshot(*it.value()->text, *it.value()->board,
							message.service, it.key()));
					sendBoardState(senderPeer, message.service, it.key());
				}
			}
		}
	}
	emit q->servicesChanged();
}

void CollabHostService::Private::handleAuthorityClaim(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	if (!verifyAuthoritySignature(senderPeer, message)) {
		metricCounter("redcomplex.collab.denied");
		return;
	}
	const QString candidateKey = AuthorityIds::peerKey(message.candidate);
	if (candidateKey.isEmpty() || candidateKey != QString::fromLatin1(normalizePeerId(senderPeer))
		|| message.epoch == 0 || message.termNonce.trimmed().isEmpty()) {
		return;
	}
	const auto descriptor = knownServiceDescriptor(message.service);
	if (!descriptor) {
		return;
	}
	auto& term = termState(message.service);
	if (term.knownMembers.isEmpty()) {
		term.knownMembers = authorityStates.value(message.service).members();
	}
	const auto card = sessionCardFor(senderPeer);
	const QString userHash = card && !card->userHash.isEmpty() ? card->userHash
		: peerUserHashByPeer.value(senderPeer);
	const QString candidateSubject = userHash.isEmpty()
		? QStringLiteral("peer:") + candidateKey : QStringLiteral("user:") + userHash;
	const QStringList allowed = successorSubjectsFor(*descriptor);
	const AuthorityVoteDecision decision = term.voter.vote(candidateKey, message.epoch,
		message.termNonce, candidateSubject, selfPeerKey(), term.knownMembers, allowed);
	if (decision.accepted) {
		// Синхронная запись голоса ДО отправки ack: перезапуск не снимет уже данный голос.
		persistCurrentVoter(message.service);
	}
	AuthorityMessage ack;
	ack.type = QStringLiteral("authority-ack");
	ack.service = message.service;
	ack.voter = selfPeerKey();
	ack.candidate = candidateKey;
	ack.epoch = message.epoch;
	ack.accepted = decision.accepted;
	ack.reason = decision.reason;
	ack.termNonce = message.termNonce;
	sendSignedAuthority(senderPeer, ack);

	if (term.campaignActive && term.campaign.isRunning()
		&& message.epoch > term.campaign.epoch()) {
		term.campaign.noteHigherEpochClaim(message.epoch, authorityNowMs());
		term.campaignActive = false;
	}
}

void CollabHostService::Private::handleAuthorityAck(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	if (!verifyAuthoritySignature(senderPeer, message)) {
		metricCounter("redcomplex.collab.denied");
		return;
	}
	const QString voterKey = AuthorityIds::peerKey(message.voter);
	if (voterKey.isEmpty() || voterKey != QString::fromLatin1(normalizePeerId(senderPeer))
		|| AuthorityIds::peerKey(message.candidate) != selfPeerKey()) {
		return;
	}
	auto& term = termState(message.service);
	term.campaign.onAck(voterKey, message.epoch, message.termNonce,
		message.accepted, authorityNowMs());
}

void CollabHostService::Private::handleAuthorityChanged(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	if (!verifyAuthoritySignature(senderPeer, message)) {
		metricCounter("redcomplex.collab.denied");
		return;
	}
	const QString leaderKey = AuthorityIds::peerKey(message.leader);
	const QString senderKey = QString::fromLatin1(normalizePeerId(senderPeer));
	if (leaderKey.isEmpty() || leaderKey != senderKey) {
		return;
	}
	if (leaderKey == selfPeerKey()) {
		return;
	}
	const QString serviceId = message.service;
	const bool knownService = runtimeFor(serviceId) || localCatalog.service(serviceId)
		|| lastKnownDescriptors.contains(serviceId) || standbyDescriptors.contains(serviceId);
	if (!knownService) {
		return;
	}
	const quint64 currentEpoch = currentServiceEpoch(serviceId);
	if (message.epoch < currentEpoch) {
		return;
	}

	const bool wasLeader = isLocalActiveLeader(serviceId);
	auto& term = termState(serviceId);
	term.campaignActive = false;
	term.campaign.stopCampaign();
	term.fastElectionAtMs = 0;
	term.nextCycleAllowedMs = 0;
	term.draining = false;
	term.transferActive = false;

	const quint64 previousStateEpoch = authorityStates.value(serviceId).epoch();
	AuthorityState& st = authorityStates[serviceId];
	st.setTimings(authorityTimings);
	st.setService(serviceId);
	st.applyChanged(message.owner, leaderKey, message.epoch, message.reason, authorityNowMs());
	st.setEndpoint(message.endpoint);
	st.setReason(message.reason);

	const quint64 beforeMax = term.voter.snapshot().maxSeenEpoch;
	term.voter.recordObservedEpoch(message.epoch);
	if (term.voter.snapshot().maxSeenEpoch != beforeMax) {
		persistCurrentVoter(serviceId);
	}
	if (message.epoch != previousStateEpoch) {
		q->clearLocks(serviceId);
	}

	if (wasLeader) {
		if (auto* runtime = runtimeFor(serviceId)) {
			runtime->isLeader = false;
			if (auto descriptor = localCatalog.service(serviceId)) {
				ServiceDescriptor demoted = *descriptor;
				demoted.authority.epoch = message.epoch;
				demoted.authority.leader = leaderKey;
				demoted.authority.endpoint = message.endpoint;
				localCatalog.addOrUpdate(demoted);
				rememberServiceDescriptor(serviceId, demoted);
				if (storage) {
					storage->saveService(demoted, nullptr);
				}
			}
		}
		st.setStatus(AuthorityStatus::Standby);
		st.setEndpoint(message.endpoint);
		st.setReason(message.reason);
		publishAuthorityState(serviceId);
		emit q->servicesChanged();
		return;
	}

	ServiceDescriptor changedDescriptor = knownServiceDescriptor(serviceId).value_or(ServiceDescriptor());
	changedDescriptor.id = serviceId;
	if (changedDescriptor.authority.owner.isEmpty()) {
		changedDescriptor.authority.owner = message.owner;
	}
	changedDescriptor.authority.epoch = message.epoch;
	changedDescriptor.authority.leader = leaderKey;
	changedDescriptor.authority.endpoint = message.endpoint;
	rememberServiceDescriptor(serviceId, changedDescriptor);
	startOrUpdateRebind(serviceId, normalizePeerId(senderPeer), message.endpoint,
		message.reason);
}

void CollabHostService::Private::startOrUpdateRebind(const QString& serviceId,
	const PeerId& leaderPeer, const QString& endpoint, const QString& reason) {
	auto& runtimePtr = runtimes[serviceId];
	if (!runtimePtr) {
		runtimePtr = std::make_shared<ServiceRuntime>();
		runtimePtr->serviceId = serviceId;
	}
	auto* runtime = runtimePtr.get();
	runtime->isLeader = false;
	runtime->hostPeer = leaderPeer;

	const auto existing = rebinds.constFind(serviceId);
	const bool sameTarget = existing != rebinds.constEnd()
		&& normalizePeerId(existing->targetLeader) == normalizePeerId(leaderPeer);
	RebindState rebind;
	if (sameTarget) {
		rebind = existing.value();
	}
	else {
		rebind.startedMs = authorityNowMs();
	}
	rebind.targetLeader = leaderPeer;
	if (!endpoint.isEmpty()) {
		rebind.endpoint = endpoint;
	}
	rebind.reason = reason;
	if (rebind.documentIds.isEmpty()) {
		for (auto it = runtime->documents.constBegin(); it != runtime->documents.constEnd(); ++it) {
			rebind.documentIds.append(it.key());
		}
		if (rebind.documentIds.isEmpty()) {
			const auto desc = knownServiceDescriptor(serviceId);
			if (desc && !desc->document.id.isEmpty()) {
				rebind.documentIds.append(desc->document.id);
			}
		}
	}
	rebinds.insert(serviceId, rebind);

	AuthorityState& st = authorityStates[serviceId];
	st.setTimings(authorityTimings);
	st.setStatus(AuthorityStatus::NoLeader);
	st.setReason(reason.isEmpty() ? QStringLiteral("reconnect") : reason);
	publishAuthorityState(serviceId);
	driveRebind(serviceId);
}

void CollabHostService::Private::driveRebind(const QString& serviceId) {
	auto it = rebinds.find(serviceId);
	if (it == rebinds.end()) {
		return;
	}
	auto& rebind = it.value();
	const qint64 now = authorityNowMs();
	auto& term = termState(serviceId);
	if (!sessionConnected(rebind.targetLeader)) {
		if (now - term.lastConnectAttemptMs >= 800) {
			term.lastConnectAttemptMs = now;
			connectPeerEndpoint(rebind.targetLeader, rebind.endpoint);
		}
		if (now - rebind.startedMs > authorityTimings.reconnectTimeoutMs) {
			rebinds.erase(it);
			AuthorityState& st = authorityStates[serviceId];
			st.setStatus(AuthorityStatus::Degraded);
			st.setReason(QStringLiteral("timeout"));
			publishAuthorityState(serviceId);
		}
		return;
	}
	if (auto* runtime = runtimeFor(serviceId)) {
		runtime->hostPeer = rebind.targetLeader;
	}
	if (rebind.lastJoinSentMs == 0 || now - rebind.lastJoinSentMs >= 1000) {
		rebind.lastJoinSentMs = now;
		if (network) {
			for (const QString& docId : rebind.documentIds) {
				sendServicePayload(rebind.targetLeader,
					CollabMessages::encodeSyncRequest(serviceId, docId, network->localPort()));
			}
		}
	}
}

void CollabHostService::Private::noteRebindRights(const PeerId& senderPeer,
	const QString& serviceId) {
	auto it = rebinds.find(serviceId);
	if (it == rebinds.end()
		|| normalizePeerId(it->targetLeader) != normalizePeerId(senderPeer)) {
		return;
	}
	it->rightsReceived = true;
	maybeFinishRebind(serviceId);
}

void CollabHostService::Private::noteRebindState(const PeerId& senderPeer,
	const QString& serviceId) {
	auto it = rebinds.find(serviceId);
	if (it == rebinds.end()
		|| normalizePeerId(it->targetLeader) != normalizePeerId(senderPeer)) {
		return;
	}
	it->stateReceived = true;
	maybeFinishRebind(serviceId);
}

void CollabHostService::Private::maybeFinishRebind(const QString& serviceId) {
	auto it = rebinds.constFind(serviceId);
	if (it == rebinds.constEnd() || !it->rightsReceived || !it->stateReceived) {
		return;
	}
	const QString reason = it->reason;
	{
		auto& rbTerm = termState(serviceId);
		const qint64 startMs = rbTerm.failoverStartedMs > 0
			? rbTerm.failoverStartedMs : it->startedMs;
		recordFailoverDuration(serviceId, startMs);
		rbTerm.failoverStartedMs = 0;
	}
	rebinds.remove(serviceId);
	AuthorityState& st = authorityStates[serviceId];
	st.setStatus(AuthorityStatus::Running);
	st.setReason(reason);
	publishAuthorityState(serviceId);
	emit q->servicesChanged();
	emit q->joinedServicesChanged();
}

void CollabHostService::Private::maybeStartSelfCampaign(const QString& serviceId,
	qint64 nowMs) {
	if (isLocalActiveLeader(serviceId) || rebinds.contains(serviceId)) {
		return;
	}
	auto& term = termState(serviceId);
	if (term.campaignActive || term.nextCycleAllowedMs > nowMs) {
		return;
	}
	const auto descriptor = knownServiceDescriptor(serviceId);
	if (!descriptor) {
		return;
	}
	const QString selfSubject = !selfUserHash().isEmpty() ? selfUserHash() : localSubject();
	QString mode = QStringLiteral("hot");
	int rank = 0;
	if (!isSuccessorSubject(*descriptor, selfSubject, &mode, &rank)) {
		return;
	}
	if (!localHoldsAcceptedReplica(serviceId)) {
		return;
	}
	if (term.knownMembers.isEmpty() || !term.knownMembers.contains(selfPeerKey())) {
		return;
	}

	QVector<AuthoritySuccessor> candidates;
	const QStringList successors = successorSubjectsFor(*descriptor);
	for (const QString& subj : successors) {
		AuthoritySuccessor candidate;
		candidate.subject = subj;
		const QString cMode = deputyModeForSubject(*descriptor, subj);
		candidate.hot = cMode != QLatin1String("cold");
		candidate.connected = true;
		const PeerId resolved = resolveSuccessorPeer(serviceId, subj);
		candidate.id = resolved.isEmpty() ? subj
			: QString::fromLatin1(normalizePeerId(resolved));
		candidates.append(candidate);
	}
	const QVector<AuthoritySuccessor> ordered = AuthorityElection::orderedCandidates(candidates);
	qint64 backoffMs = 0;
	for (int index = 0; index < ordered.size(); ++index) {
		if (AuthorityIds::sameSuccessorSubject(ordered.at(index).subject, selfSubject)
			|| ordered.at(index).id == selfPeerKey()) {
			backoffMs = index * authorityTimings.campaignStaggerMs
				+ (mode == QLatin1String("cold") ? authorityTimings.coldDelayMs : 0);
			break;
		}
	}
	backoffMs = qMax<qint64>(0, backoffMs);

	term.campaign.setTimings(authorityTimings);
	const quint64 baseEpoch = qMax(currentServiceEpoch(serviceId),
		term.voter.snapshot().maxSeenEpoch);
	term.campaignActive = term.campaign.startCampaign(serviceId, selfPeerKey(),
		term.knownMembers, baseEpoch, nowMs, backoffMs);
	term.lastSelfVotedNonce.clear();
	term.lastClaimSendMs = 0;

	AuthorityState& st = authorityStates[serviceId];
	st.setStatus(AuthorityStatus::NoLeader);
	st.setReason(QStringLiteral("election"));
	publishAuthorityState(serviceId);
}

void CollabHostService::Private::advanceElectionForService(const QString& serviceId,
	qint64 nowMs) {
	auto& term = termState(serviceId);
	if (!term.campaignActive) {
		return;
	}
	if (term.campaign.isRunning()) {
		term.campaign.tick(nowMs);
		if (term.campaign.isClaimIssued()) {
			if (term.campaign.termNonce() != term.lastSelfVotedNonce) {
				const QString nonce = term.campaign.termNonce();
				const quint64 claimEpoch = term.campaign.epoch();
				if (!term.voter.recordSelfVote(selfPeerKey(), claimEpoch, nonce)) {
					term.campaign.stopCampaign();
					term.campaignActive = false;
					return;
				}
				term.lastSelfVotedNonce = nonce;
				persistCurrentVoter(serviceId);
				term.lastClaimSendMs = 0;
			}
			if (nowMs - term.lastClaimSendMs >= 200) {
				term.lastClaimSendMs = nowMs;
				sendCurrentClaim(serviceId);
			}
		}
	}
	const bool elected = term.campaign.isElected();
	const bool failed = term.campaign.isNoQuorum();
	if (elected) {
		commitElectedCampaign(serviceId, QStringLiteral("timeout"));
		return;
	}
	if (failed) {
		auto& t = termState(serviceId);
		t.campaignActive = false;
		t.nextCycleAllowedMs = nowMs + authorityTimings.retryCooldownMs;
		AuthorityState& st = authorityStates[serviceId];
		st.setStatus(AuthorityStatus::NoLeader);
		st.setReason(QStringLiteral("no-quorum"));
		publishAuthorityState(serviceId);
	}
}

void CollabHostService::Private::sendCurrentClaim(const QString& serviceId) {
	const auto& term = termState(serviceId);
	if (!term.campaign.isClaimIssued() || term.campaign.termNonce().isEmpty()) {
		return;
	}
	AuthorityMessage msg;
	msg.type = QStringLiteral("authority-claim");
	msg.service = serviceId;
	msg.candidate = selfPeerKey();
	msg.epoch = term.campaign.epoch();
	msg.members = term.campaign.members();
	msg.termNonce = term.campaign.termNonce();
	const QByteArray signature = signAuthority(AuthorityMessages::signatureTranscript(msg));
	if (signature.isEmpty()) {
		return;
	}
	msg.signature = QString::fromLatin1(signature.toHex());
	const QByteArray payload = AuthorityMessages::encode(msg);

	for (const QString& memberKey : term.knownMembers) {
		if (memberKey.isEmpty() || memberKey == selfPeerKey()) {
			continue;
		}
		const PeerId memberPeer = memberKey.toLatin1();
		if (!sessionConnected(memberPeer)) {
			const QString endpoint = term.memberEndpoints.value(memberKey).toString();
			if (!endpoint.isEmpty()) {
				connectPeerEndpoint(memberPeer, endpoint);
			}
		}
		if (sessionConnected(memberPeer)) {
			sendToChannel(memberPeer, kControlChannel, payload);
		}
	}
}

void CollabHostService::Private::recordFailoverDuration(const QString& serviceId,
	qint64 startMs) {
	if (startMs <= 0) {
		return;
	}
	const qint64 durationMs = qMax<qint64>(0, authorityNowMs() - startMs);
	metricGauge("redcomplex.collab.failover.duration_ms",
		static_cast<double>(durationMs));
	metricCounter("redcomplex.collab.failover.duration_sum", durationMs);
	Q_UNUSED(serviceId);
}

void CollabHostService::Private::markAuthorityDegradedForPeer(const PeerId& peer) {

	const QByteArray canonical = normalizePeerId(peer);
	if (canonical.isEmpty()) {
		return;
	}
	const QString senderKey = QString::fromLatin1(canonical);
	const qint64 now = authorityNowMs();
	for (auto it = authorityStates.begin(); it != authorityStates.end(); ++it) {
		const auto* runtime = runtimeFor(it.key());
		if (!runtime || isLocalActiveLeader(it.key())) {
			continue;
		}
		const bool matchesLeader = normalizePeerId(runtime->hostPeer) == canonical
			|| it.value().leader() == senderKey;
		if (!matchesLeader) {
			continue;
		}
		auto& term = termState(it.key());
		if (term.failoverStartedMs <= 0) {
			term.failoverStartedMs = now;
		}
		const qint64 due = now + authorityTimings.disconnectGraceMs;
		if (term.fastElectionAtMs == 0 || due < term.fastElectionAtMs) {
			term.fastElectionAtMs = due;
		}
	}
}

void CollabHostService::Private::tickAuthorityFailures() {
	const qint64 now = authorityNowMs();

	QSet<QString> serviceIds;
	for (auto it = authorityStates.constBegin(); it != authorityStates.constEnd(); ++it) {
		serviceIds.insert(it.key());
	}
	for (auto it = authorityTerms.constBegin(); it != authorityTerms.constEnd(); ++it) {
		serviceIds.insert(it.key());
	}

	for (const QString& serviceId : serviceIds) {
		auto& term = termState(serviceId);
		if (term.transferActive
			&& now - term.transferStartedMs > authorityTimings.transferPrepareTimeoutMs) {
			abortTransfer(serviceId, QStringLiteral("timeout"), true);
		}
		if (term.pendingPrepareEpoch != 0
			&& now - term.pendingPrepareReceivedMs > authorityTimings.transferPrepareTimeoutMs) {
			term.pendingPrepareEpoch = 0;
			term.pendingPrepareKind.clear();
		}
	}

	for (auto it = pendingHandbacks.begin(); it != pendingHandbacks.end();) {
		if (now - it->receivedMs > authorityTimings.handbackOfferTimeoutMs) {
			AuthorityMessage decline;
			decline.type = QStringLiteral("authority-handback");
			decline.service = it.key();
			decline.epoch = it->epoch;
			decline.phase = QStringLiteral("response");
			decline.accepted = false;
			decline.reason = QStringLiteral("timeout");
			sendSignedAuthority(it->requesterPeer, decline);
			it = pendingHandbacks.erase(it);
		}
		else {
			++it;
		}
	}

	for (const QString& serviceId : serviceIds) {
		auto& term = termState(serviceId);
		if (acceptedStandbyModes.contains(serviceId)
			&& network && network->isRunning()
			&& now - term.lastCheckpointMs >= 5000) {
			term.lastCheckpointMs = now;
			saveStandbyCheckpoint(serviceId, acceptedStandbyModes.value(serviceId));
		}
		if (isLocalActiveLeader(serviceId)) {
			continue;
		}
		if (term.campaignActive) {
			advanceElectionForService(serviceId, now);
		}
		if (rebinds.contains(serviceId)) {
			driveRebind(serviceId);
			continue;
		}
		const auto stateIt = authorityStates.constFind(serviceId);
		if (stateIt == authorityStates.constEnd() || stateIt->leader().isEmpty()) {
			continue;
		}
		const bool dueDisconnect = term.fastElectionAtMs > 0 && now >= term.fastElectionAtMs;
		const bool dueTimeout = stateIt->failed(now);
		if (dueDisconnect || dueTimeout) {
			if (term.failoverStartedMs <= 0) {
			term.failoverStartedMs = now;
		}
			term.fastElectionAtMs = 0;
			AuthorityState& mutableState = authorityStates[serviceId];
			mutableState.setStatus(AuthorityStatus::NoLeader);
			mutableState.setReason(QStringLiteral("timeout"));
			q->clearLocks(serviceId);
			publishAuthorityState(serviceId);
		}
		if (authorityStates.value(serviceId).status() == AuthorityStatus::NoLeader) {
			maybeStartSelfCampaign(serviceId, now);
			if (termState(serviceId).campaignActive) {
				advanceElectionForService(serviceId, now);
			}
		}
	}
}

bool CollabHostService::Private::startTwoPhaseTransfer(const QString& serviceId,
	const PeerId& targetPeer, const QString& kind, QString* error) {
	if (!isLocalActiveLeader(serviceId)) {
		if (error) {
			*error = QStringLiteral("Этот узел сейчас не является ведущим сервиса.");
		}
		return false;
	}
	if (targetPeer.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не указан новый ведущий.");
		}
		return false;
	}
	if (!sessionConnected(targetPeer)) {
		if (error) {
			*error = QStringLiteral("Целевой узел передачи сейчас не подключён к этому узлу.");
		}
		return false;
	}
	auto& term = termState(serviceId);
	term.transferActive = true;
	term.draining = true;
	term.transferKind = kind;
	term.transferTargetPeer = QString::fromLatin1(normalizePeerId(targetPeer));
	term.transferBaseEpoch = currentServiceEpoch(serviceId);
	term.transferStartedMs = authorityNowMs();

	AuthorityMessage prepare;
	prepare.type = QStringLiteral("authority-transfer");
	prepare.service = serviceId;
	prepare.target = term.transferTargetPeer;
	prepare.epoch = term.transferBaseEpoch;
	prepare.phase = QStringLiteral("prepare");
	prepare.accepted = true;
	prepare.reason = kind;
	sendSignedAuthority(targetPeer, prepare);
	return true;
}

void CollabHostService::Private::abortTransfer(const QString& serviceId,
	const QString& reason, bool notifyTarget) {
	auto& term = termState(serviceId);
	if (notifyTarget && !term.transferTargetPeer.isEmpty()) {
		AuthorityMessage abortMsg;
		abortMsg.type = QStringLiteral("authority-transfer");
		abortMsg.service = serviceId;
		abortMsg.target = term.transferTargetPeer;
		abortMsg.epoch = term.transferBaseEpoch;
		abortMsg.phase = QStringLiteral("abort");
		abortMsg.accepted = false;
		abortMsg.reason = reason;
		sendSignedAuthority(term.transferTargetPeer.toLatin1(), abortMsg);
	}
	term.transferActive = false;
	term.draining = false;
	term.transferTargetPeer.clear();
	term.transferStartedMs = 0;
	emit q->authorityChanged(serviceId);
}

void CollabHostService::Private::handleTransferMessage(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	const QString serviceId = message.service;
	const QString senderKey = QString::fromLatin1(normalizePeerId(senderPeer));
	const QString targetKey = AuthorityIds::peerKey(message.target);

	if (message.phase == QLatin1String("request")) {
		if (!isLocalActiveLeader(serviceId) || !senderIsServiceOwner(senderPeer, serviceId)) {
			return;
		}
		PeerId targetPeer;
		QString error;
		if (resolveTargetPeer(serviceId, message.target, &targetPeer, &error)) {
			startTwoPhaseTransfer(serviceId, targetPeer, QStringLiteral("transfer"), nullptr);
		}
		return;
	}
	if (message.phase == QLatin1String("prepare")) {
		if (targetKey != selfPeerKey()) {
			return;
		}
		auto& term = termState(serviceId);
		const auto stateIt = authorityStates.constFind(serviceId);
		const QString currentLeader = stateIt != authorityStates.constEnd()
			? stateIt->leader() : QString();
		const auto* runtime = runtimeFor(serviceId);
		const bool fromLeader = (!currentLeader.isEmpty() && currentLeader == senderKey)
			|| (runtime && !runtime->hostPeer.isEmpty()
				&& normalizePeerId(runtime->hostPeer) == normalizePeerId(senderPeer));

		bool ready = fromLeader;
		if (ready) {
			ready = localHoldsAcceptedReplica(serviceId)
				|| q->isServiceJoined(serviceId)
				|| (message.reason == QLatin1String("handback") && runtime
					&& !runtime->documents.isEmpty());
		}
		term.pendingPrepareEpoch = ready ? message.epoch : 0;
		term.pendingPrepareKind = message.reason;
		term.pendingPrepareReceivedMs = authorityNowMs();

		quint64 maxRevision = 0;
		if (runtime) {
			for (const auto& doc : runtime->documents) {
				if (doc) {
					maxRevision = qMax(maxRevision, doc->boardState->revision());
				}
			}
		}
		AuthorityMessage readyMsg;
		readyMsg.type = QStringLiteral("authority-transfer");
		readyMsg.service = serviceId;
		readyMsg.target = selfPeerKey();
		readyMsg.epoch = message.epoch;
		readyMsg.phase = QStringLiteral("ready");
		readyMsg.accepted = ready;
		readyMsg.reason = ready ? message.reason : QStringLiteral("not-ready");
		readyMsg.revision = maxRevision;
		sendSignedAuthority(senderPeer, readyMsg);
		return;
	}
	if (message.phase == QLatin1String("ready")) {
		if (!isLocalActiveLeader(serviceId)) {
			return;
		}
		auto& term = termState(serviceId);
		if (!term.transferActive || message.epoch != term.transferBaseEpoch
			|| targetKey != term.transferTargetPeer || senderKey != targetKey) {
			return;
		}
		if (!message.accepted) {
			abortTransfer(serviceId, QStringLiteral("rejected"), true);
			return;
		}
		const quint64 newEpoch = qMax(term.transferBaseEpoch,
			currentServiceEpoch(serviceId)) + 1;
		const QString kind = term.transferKind.isEmpty()
			? QStringLiteral("transfer") : term.transferKind;
		const QString targetCanonical = term.transferTargetPeer;

		AuthorityMessage commitMsg;
		commitMsg.type = QStringLiteral("authority-transfer");
		commitMsg.service = serviceId;
		commitMsg.target = targetCanonical;
		commitMsg.epoch = term.transferBaseEpoch;
		commitMsg.targetEpoch = newEpoch;
		commitMsg.phase = QStringLiteral("commit");
		commitMsg.accepted = true;
		commitMsg.reason = kind;
		sendSignedAuthority(term.transferTargetPeer.toLatin1(), commitMsg);

		term.transferActive = false;
		term.draining = false;
		term.transferStartedMs = 0;
		if (auto* runtime = runtimeFor(serviceId)) {
			runtime->isLeader = false;
			if (auto descriptor = localCatalog.service(serviceId)) {
				ServiceDescriptor demoted = *descriptor;
				demoted.authority.epoch = newEpoch;
				demoted.authority.leader = targetCanonical;
				if (term.memberEndpoints.contains(targetCanonical)) {
					demoted.authority.endpoint = term.memberEndpoints.value(targetCanonical).toString();
				}
				localCatalog.addOrUpdate(demoted);
				rememberServiceDescriptor(serviceId, demoted);
				if (storage) {
					storage->saveService(demoted, nullptr);
				}
			}
		}
		AuthorityState& st = authorityStates[serviceId];
		st.applyChanged(st.owner(), targetCanonical, newEpoch, kind, authorityNowMs());
		st.setStatus(AuthorityStatus::Standby);
		st.setReason(kind);
		q->clearLocks(serviceId);
		publishAuthorityState(serviceId);
		emit q->servicesChanged();
		return;
	}
	if (message.phase == QLatin1String("commit")) {
		if (targetKey != selfPeerKey()) {
			return;
		}
		auto& term = termState(serviceId);
		if (term.pendingPrepareEpoch == 0 || term.pendingPrepareEpoch != message.epoch) {
			return;
		}
		const auto stateIt = authorityStates.constFind(serviceId);
		const QString currentLeader = stateIt != authorityStates.constEnd()
			? stateIt->leader() : QString();
		const auto* runtime = runtimeFor(serviceId);
		if (!currentLeader.isEmpty() && currentLeader != senderKey
			&& (!runtime || normalizePeerId(runtime->hostPeer) != normalizePeerId(senderPeer))) {
			return;
		}
		term.pendingPrepareEpoch = 0;
		term.pendingPrepareKind.clear();
		QString error;
		promoteLocalToLeader(serviceId, message.targetEpoch,
			message.reason.isEmpty() ? QStringLiteral("transfer") : message.reason,
			false, false, &error);
		return;
	}
	if (message.phase == QLatin1String("abort")) {
		auto& term = termState(serviceId);
		term.pendingPrepareEpoch = 0;
		term.pendingPrepareKind.clear();
		term.transferActive = false;
		term.draining = false;
		emit q->authorityChanged(serviceId);
	}
}

void CollabHostService::Private::handleHandbackMessage(const PeerId& senderPeer,
	const AuthorityMessage& message) {
	const QString serviceId = message.service;
	if (message.phase == QLatin1String("response")) {
		if (!message.accepted) {
			const QString reason = message.reason.isEmpty()
				? QStringLiteral("возврат отклонён текущим ведущим") : message.reason;
			recordAudit(serviceId, QStringLiteral("authority.handback.declined"),
				selfPeerKey(), reason);
			if (network && network->globalContext()
				&& network->globalContext()->commandController()) {
				network->globalContext()->commandController()->print(
					QStringLiteral("Возврат владельца не выполнен: %1").arg(reason));
			}
		}
		emit q->authorityChanged(serviceId);
		return;
	}
	// Запрос возврата от владельца текущему ведущему. Автоматического возврата по connect нет.
	if (!isLocalActiveLeader(serviceId) || !senderIsServiceOwner(senderPeer, serviceId)) {
		return;
	}
	QString policy = QStringLiteral("confirm");
	if (network && network->globalContext()) {
		policy = network->globalContext()->variable(
			QStringLiteral("collab.handbackPolicy"), QStringLiteral("confirm")).toString().trimmed().toLower();
	}
	if (policy == QLatin1String("always")) {
		QString error;
		startTwoPhaseTransfer(serviceId, senderPeer, QStringLiteral("handback"), &error);
		return;
	}
	HandbackOfferState offer;
	offer.requesterPeer = senderPeer;
	offer.epoch = message.epoch;
	offer.receivedMs = authorityNowMs();
	if (const auto card = sessionCardFor(senderPeer)) {
		offer.ownerUserHash = card->userHash;
	}
	pendingHandbacks.insert(serviceId, offer);
	const QString label = offer.ownerUserHash.isEmpty() ? QString::fromLatin1(senderPeer)
		: QStringLiteral("user:") + offer.ownerUserHash;
	recordAudit(serviceId, QStringLiteral("authority.handback.request"), label,
		QStringLiteral("confirm-pending"));
	emit q->handbackRequested(serviceId, label);
	emit q->authorityChanged(serviceId);
}

void CollabHostService::Private::publishAuthorityState(const QString& serviceId) {
	const auto state = q->authority(serviceId);
	if (!state.has_value()) {
		return;
	}
	QString endpoint = state->endpoint();
	if (endpoint.isEmpty()) {
		if (const auto local = localCatalog.service(serviceId)) {
			endpoint = local->authority.endpoint;
		}
		else if (const auto desc = knownServiceDescriptor(serviceId)) {
			endpoint = desc->authority.endpoint;
		}
	}
	QVariantMap map;
	map.insert(QStringLiteral("service"), serviceId);
	map.insert(QStringLiteral("owner"), state->owner());
	map.insert(QStringLiteral("leader"), state->leader());
	map.insert(QStringLiteral("epoch"), QVariant::fromValue<qint64>(state->epoch()));
	map.insert(QStringLiteral("status"), authorityStatusName(state->status()));
	map.insert(QStringLiteral("reason"), state->reason());
	map.insert(QStringLiteral("endpoint"), endpoint);

	const QVariantMap previous = publishedAuthorityMaps.value(serviceId);
	if (previous == map && publishedAuthorityMaps.contains(serviceId)) {
		return;
	}
	publishedAuthorityMaps.insert(serviceId, map);
	if (network && network->globalContext()) {
		network->globalContext()->setVariable(
			QStringLiteral("collab.authority.") + serviceId, map);
	}
	emit q->authorityChanged(serviceId);

	const QString statusText = map.value(QStringLiteral("status")).toString();
	const QString reason = map.value(QStringLiteral("reason")).toString();
	const bool statusChanged = previous.value(QStringLiteral("status")) != map.value(QStringLiteral("status"));
	const bool reasonChanged = previous.value(QStringLiteral("reason")) != map.value(QStringLiteral("reason"));
	if (!statusChanged && !reasonChanged && !previous.isEmpty()) {
		return;
	}
	QString message;
	if (statusText == QLatin1String("no-leader")) {
		message = reason == QLatin1String("no-quorum")
			? QStringLiteral("Сервис %1: нет кворума — нет ведущего, режим только чтения.")
				.arg(serviceId)
			: QStringLiteral("Сервис %1: нет ведущего — режим только чтения, идут выборы…")
				.arg(serviceId);
	}
	else if (statusText == QLatin1String("degraded")) {
		message = QStringLiteral("Сервис %1: %2").arg(serviceId,
			reason.isEmpty() ? QStringLiteral("ведущий недоступен — только чтение.") : reason);
	}
	else if (reason == QLatin1String("transfer")) {
		message = QStringLiteral("Сервис %1: полномочия переданы новому ведущему (эпоха %2).")
			.arg(serviceId).arg(state->epoch());
	}
	else if (reason == QLatin1String("handback")) {
		message = QStringLiteral("Сервис %1: управление возвращено владельцу (эпоха %2).")
			.arg(serviceId).arg(state->epoch());
	}
	if (message.isEmpty()) {
		return;
	}
	if (network && network->globalContext()
		&& network->globalContext()->commandController()) {
		network->globalContext()->commandController()->print(message);
	}
	recordAudit(serviceId, QStringLiteral("authority.changed"), state->owner(),
		QStringLiteral("leader=%1 epoch=%2 status=%3 reason=%4")
			.arg(state->leader()).arg(state->epoch()).arg(statusText, reason));
}

CollabHostService::CollabHostService(CollabNetworkService* network, UsersService* users,
	std::unique_ptr<ICollabStorage> storage, CollabNamesService* names,
	DatabasesService* databases, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this, network, users, std::move(storage),
		names, databases)) {
	d->loadFromStorage();
	d->loadPolicies();
	d->syncLocalRuntimes();
	if (network && network->globalContext()) {
		network->globalContext()->setVariable(QStringLiteral("collab.server"),
			!d->localCatalog.services().isEmpty());
	}

	if (network) {
		connect(network, &QObject::destroyed, this, [this, network] {
			if (d->network == network) {
				d->network = nullptr;
			}
		});
		connect(network, &CollabNetworkService::peerConnected, this,
			&CollabHostService::onPeerConnected);
		connect(network, &CollabNetworkService::peerDisconnected, this,
			&CollabHostService::onPeerDisconnected);
		connect(network, &CollabNetworkService::messageReceived, this,
			&CollabHostService::onMessageReceived);
		connect(network, &CollabNetworkService::statusChanged, this,
			&CollabHostService::onNetworkStatusChanged);
		connect(network, &CollabNetworkService::transportError, this,
			[this](const QString& context, const QString& message) {
				d->recordAudit(QString(), QStringLiteral("connection.error"),
					context, message);
			});
		connect(network, &CollabNetworkService::connectionLog, this,
			[this](const QString& message) {
				d->recordAudit(QString(), QStringLiteral("connection.log"),
					QString(), message);
			});
	}

	ServiceCatalog next;
	for (const auto& descriptor : d->localCatalog.services()) {
		ServiceDescriptor advertised = descriptor;
		advertised.serverName = d->serverNameForCatalog();
		advertised.lobbyParticipants.clear();
		const QString hostName = d->names
			? d->names->canonicalName(d->localSubject(), QString()) : QString();
		advertised.lobbyParticipants.append(
			hostName.isEmpty() ? QStringLiteral("Вы") : hostName);
		const auto runtime = d->runtimes.constFind(descriptor.id);
		if (runtime != d->runtimes.constEnd()) {
			for (const auto& peer : runtime.value()->peers) {
				const QString subject = subjectForPeer(peer);
				QString name = d->names
					? d->names->canonicalName(subject, QString()) : QString();
				if (name.isEmpty()) {
					name = QStringLiteral("peer:%1")
						.arg(QString::fromLatin1(peer.toHex().left(8)));
				}
				advertised.lobbyParticipants.append(name);
			}
		}
		next.addOrUpdate(advertised);
	}
	next.setRevision(qMax(d->localCatalog.revision(),
		d->advertisedCatalog.revision() + 1));
	d->advertisedCatalog = next;

	auto* presenceTimer = new QTimer(this);
	presenceTimer->setInterval(1000);
	connect(presenceTimer, &QTimer::timeout, this,
		[this] { d->expirePresence(); });
	presenceTimer->start();

	auto* lockTimer = new QTimer(this);
	lockTimer->setInterval(1000);
	connect(lockTimer, &QTimer::timeout, this, [this] {
		d->tickLocks();
		d->refreshMetricGauges();
	});
	lockTimer->start();

auto* authorityHeartbeatTimer = new QTimer(this);
authorityHeartbeatTimer->setInterval(d->authorityTimings.heartbeatIntervalMs);
connect(authorityHeartbeatTimer, &QTimer::timeout, this,
	[this] { d->sendAuthorityHeartbeats(); });
authorityHeartbeatTimer->start();
d->heartbeatTimerPtr = authorityHeartbeatTimer;

auto* authorityFailureTimer = new QTimer(this);
authorityFailureTimer->setInterval(200);
connect(authorityFailureTimer, &QTimer::timeout, this,
	[this] { d->tickAuthorityFailures(); d->tickFanout(); });
authorityFailureTimer->start();
	if (network && network->globalContext()) {
		connect(network->globalContext().get(), &CommandContext::variableChanged, this,
			[this](const QString&, const QString& variable) {
				if (variable == QLatin1String(SystemOptions::kCollabFanout)
					|| variable == QLatin1String(SystemOptions::kCollabFanoutWidth)
					|| variable == QLatin1String(SystemOptions::kCollabFanoutThreshold)) {
					d->markFanoutDirty();
				}
				if (variable == QLatin1String(SystemOptions::kCollabFanoutRelayAllowed)
					|| variable == QLatin1String(SystemOptions::kCollabFanout)) {
					for (const QString& joinedId : joinedServices()) {
						d->sendFanoutCapability(joinedId);
					}
				}
			});
	}
d->failureTimerPtr = authorityFailureTimer;
}

CollabHostService::~CollabHostService() {
	d->shuttingDown = true;
	if (d->network) {
		QObject::disconnect(d->network, nullptr, this, nullptr);
	}
}

CollabNetworkService* CollabHostService::network() const {
	return d->network;
}

QVector<ServiceDescriptor> CollabHostService::services() const {
	return d->localCatalog.services();
}

std::optional<ServiceDescriptor> CollabHostService::service(const QString& id) const {
	return d->localCatalog.service(id);
}

std::optional<ServiceDescriptor> CollabHostService::sharedServiceDescriptor(
	const QString& serviceId, const PeerId& hostPeer) const {
	if (serviceId.trimmed().isEmpty()) {
		return std::nullopt;
	}
	const PeerId wantedPeer = normalizePeerId(hostPeer);
	if (!wantedPeer.isEmpty()) {
		const auto it = d->remoteCatalogs.constFind(wantedPeer);
		if (it != d->remoteCatalogs.constEnd()) {
			const auto descriptor = it.value().service(serviceId);
			if (descriptor) {
				return descriptor;
			}
		}
	}
	if (const auto* runtime = d->runtimeFor(serviceId); runtime
		&& !runtime->hosting && !runtime->hostPeer.isEmpty()
		&& (wantedPeer.isEmpty() || normalizePeerId(runtime->hostPeer) == wantedPeer)) {
		const auto it = d->remoteCatalogs.constFind(normalizePeerId(runtime->hostPeer));
		if (it != d->remoteCatalogs.constEnd()) {
			const auto descriptor = it.value().service(serviceId);
			if (descriptor) {
				return descriptor;
			}
		}
	}
	if (const auto local = d->localCatalog.service(serviceId)) {
		return local;
	}
	for (auto it = d->remoteCatalogs.constBegin(); it != d->remoteCatalogs.constEnd(); ++it) {
		const auto descriptor = it.value().service(serviceId);
		if (descriptor) {
			return descriptor;
		}
	}
	return std::nullopt;
}

QVector<LobbyService> CollabHostService::lobby() const {
	QVector<LobbyService> result;
		const QString hostName = d->names
			? d->names->canonicalName(d->localSubject(), QString()) : QString();
	for (const auto& descriptor : d->localCatalog.services()) {
		LobbyService entry;
		entry.descriptor = descriptor;
		entry.local = true;
		entry.descriptor.serverName = serverName();
		entry.descriptor.lobbyParticipants.clear();
		entry.descriptor.lobbyParticipants.append(
			hostName.isEmpty() ? QStringLiteral("Вы") : hostName);
		const auto runtime = d->runtimes.constFind(descriptor.id);
		if (runtime != d->runtimes.constEnd()) {
			for (const auto& peer : runtime.value()->peers) {
				const QString subject = subjectForPeer(peer);
				QString name = d->names
					? d->names->canonicalName(subject, QString()) : QString();
				if (name.isEmpty()) {
					name = QStringLiteral("peer:%1")
						.arg(QString::fromLatin1(peer.toHex().left(8)));
				}
				entry.descriptor.lobbyParticipants.append(name);
			}
		}
		result.append(entry);
	}
	for (auto it = d->remoteCatalogs.constBegin();
		it != d->remoteCatalogs.constEnd(); ++it) {
		for (const auto& descriptor : it.value().services()) {
			LobbyService entry;
			entry.descriptor = descriptor;
			entry.hostPeer = it.key();
			entry.local = false;
			result.append(entry);
		}
	}
	return result;
}

bool CollabHostService::enterLobbyService(const PeerId& hostPeer,
	const QString& serviceId, QString* error) {
	if (hostPeer.isEmpty()) {
		return true;
	}
	return joinService(hostPeer, serviceId, {}, error);
}

bool CollabHostService::ejectAll(const QString& serviceId, QString* error) {
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime || !runtime->hosting) {
		if (error) {
			*error = QStringLiteral("Сервис не hosted локально.");
		}
		return false;
	}
	for (const auto& peer : runtime->peers) {
		const QString subject = subjectForPeer(peer);
		const auto role = serviceRole(serviceId, subject);
		if (role == ServiceRole::Owner || role == ServiceRole::Admin
			|| role == ServiceRole::Moderator) {
			continue;
		}
		AccessMessages::AccessDenied denied;
		denied.service = serviceId;
		denied.key = QStringLiteral("service.join");
		denied.reason = QStringLiteral("Вы исключены из комнаты.");
		d->sendToChannel(peer, kControlChannel,
			AccessMessages::encodeAccessDenied(denied));
	}
	// После eject сбрасываем only guest-подключения; админы/модераторы
	// остаются в runtime, поэтому удаляем не всех, а только их.
	QSet<PeerId> keep;
	for (const auto& peer : runtime->peers) {
		const auto role = serviceRole(serviceId, subjectForPeer(peer));
		if (role == ServiceRole::Owner || role == ServiceRole::Admin
			|| role == ServiceRole::Moderator) {
			keep.insert(peer);
		}
	}
	runtime->peers = keep;
	d->recordAudit(serviceId, QStringLiteral("service.eject-all"), QString(),
		QString());
	rebuildAdvertisedCatalog();
	emit servicesChanged();
	return true;
}

QVector<ServerGuest> CollabHostService::serverGuests() const {
	QVector<ServerGuest> result;
	if (d->localCatalog.services().isEmpty()) {
		return result;
	}
	for (const auto& guest : d->serverGuestList) {
		if (!d->lobbyApproved.contains(guest.peer)) {
			result.append(guest);
		}
	}
	return result;
}

bool CollabHostService::approveServerGuest(const PeerId& peer, QString* error) {
	if (d->localCatalog.services().isEmpty()) {
		if (error) {
			*error = QStringLiteral("У узла нет серверных комнат.");
		}
		return false;
	}
	if (!d->serverGuestList.contains(peer)) {
		if (error) {
			*error = QStringLiteral("Подключение не найдено.");
		}
		return false;
	}
	d->lobbyApproved.insert(peer);
	PeerAccessRecord accessRecord;
	accessRecord.subject = subjectForPeer(peer);
	accessRecord.displayName = d->serverGuestList.value(peer).displayName;
	accessRecord.decision = QStringLiteral("approved");
	accessRecord.updatedAt = QDateTime::currentMSecsSinceEpoch();
	d->peerAccess.insert(accessRecord.subject, accessRecord);
	if (d->storage) {
		d->storage->savePeerAccess(accessRecord, nullptr);
	}
	emit peerAccessChanged();
	d->serverGuestList.remove(peer);
	// Серверное одобрение — это допуск в лобби и во все hosted-комнаты.
	// Иначе host не включает гостя в runtime->peers и его сообщения/доска
	// уходят только в одну сторону.
	const QString subject = subjectForPeer(peer);
	for (auto it = d->runtimes.begin(); it != d->runtimes.end(); ++it) {
		auto* runtime = it.value().get();
		if (!runtime || !runtime->hosting) {
			continue;
		}
		if (!d->isTrustedSubject(it.key(), subject)) {
			d->roles[it.key()].insert(subject, ServiceRole::Guest);
			if (d->storage) {
				d->storage->saveRole(it.key(), subject, ServiceRole::Guest, nullptr);
			}
		}
		d->pendingGuests[it.key()].remove(peer);
		runtime->peers.insert(peer);
		for (auto document = runtime->documents.constBegin();
			document != runtime->documents.constEnd(); ++document) {
			if (!d->canPeerView(peer, it.key(), document.key())) {
				continue;
			}
			d->sendServicePayload(peer, CollabMessages::encodeSnapshot(
				*document.value()->text, *document.value()->board,
				it.key(), document.key()));
			d->sendBoardState(peer, it.key(), document.key());
		}
		d->sendChatHistory(peer, it.key());
	}
	rebuildAdvertisedCatalog();
	if (d->network) {
		QJsonObject object;
		object.insert(QStringLiteral("v"), 1);
		object.insert(QStringLiteral("type"), QStringLiteral("lobby-approved"));
		d->network->send(peer, kControlChannel,
			QJsonDocument(object).toJson(QJsonDocument::Compact), nullptr);
	}
	emit serverGuestsChanged();
	emit lobbyAccessGranted(peer);
	return true;
}

bool CollabHostService::denyServerGuest(const PeerId& peer,
	const QString& reason, QString* error) {
	if (d->localCatalog.services().isEmpty()) {
		if (error) {
			*error = QStringLiteral("У узла нет серверных комнат.");
		}
		return false;
	}
	if (!d->serverGuestList.contains(peer)) {
		if (error) {
			*error = QStringLiteral("Подключение не найдено.");
		}
		return false;
	}
	d->serverGuestList.remove(peer);
	AccessMessages::AccessDenied denied;
	denied.key = QStringLiteral("lobby.join");
	denied.reason = reason.isEmpty() ? QStringLiteral("Доступ отклонён.") : reason;
	d->sendToChannel(peer, kControlChannel,
		AccessMessages::encodeAccessDenied(denied));
	emit serverGuestsChanged();
	return true;
}

bool CollabHostService::isLobbyApproved(const PeerId& peer) const {
	return d->lobbyApproved.contains(peer);
}

QVector<PeerAccessRecord> CollabHostService::peerAccessRecords() const {
	QVector<PeerAccessRecord> result;
	result.reserve(d->peerAccess.size());
	for (const auto& record : d->peerAccess) {
		result.append(record);
	}
	std::sort(result.begin(), result.end(),
		[](const PeerAccessRecord& left, const PeerAccessRecord& right) {
			return left.updatedAt > right.updatedAt;
		});
	return result;
}

bool CollabHostService::setPeerAccessDecision(const QString& subject,
	const QString& decision, QString* error) {
	if (subject.trimmed().isEmpty()
		|| (decision != QStringLiteral("approved")
			&& decision != QStringLiteral("revoked")
			&& decision != QStringLiteral("banned"))) {
		if (error) {
			*error = QStringLiteral("Некорректное решение доступа.");
		}
		return false;
	}
	PeerAccessRecord record;
	record.subject = subject;
	record.decision = decision;
	record.updatedAt = QDateTime::currentMSecsSinceEpoch();
	const auto existing = d->peerAccess.constFind(subject);
	if (existing != d->peerAccess.constEnd()) {
		record.displayName = existing->displayName;
	}
	if (record.displayName.isEmpty() && d->names) {
		record.displayName = d->names->displayName(subject);
	}
	d->peerAccess.insert(subject, record);
	if (d->storage && !d->storage->savePeerAccess(record, error)) {
		return false;
	}
	if (decision == QStringLiteral("approved") && d->network) {
		// Общий допуск в лобби для этого субъекта на GNS-узле сразу же, не только
		// при следующем подключении (синхронизировано с TCP-сервером комнат).
		for (const auto& session : d->network->peers()) {
			if (subjectForPeer(session.id) != subject) {
				continue;
			}
			const bool wasApproved = d->lobbyApproved.contains(session.id);
			d->lobbyApproved.insert(session.id);
			d->serverGuestList.remove(session.id);
			if (!wasApproved) {
				QJsonObject approved;
				approved.insert(QStringLiteral("v"), 1);
				approved.insert(QStringLiteral("type"), QStringLiteral("lobby-approved"));
				d->network->send(session.id, kControlChannel,
					QJsonDocument(approved).toJson(QJsonDocument::Compact), nullptr);
			}
		}
	}
	if (decision == QStringLiteral("revoked")
		|| decision == QStringLiteral("banned")) {
		for (const auto& session : d->network ? d->network->peers()
			: QVector<PeerSessionInfo>()) {
			if (subjectForPeer(session.id) != subject) {
				continue;
			}
			d->lobbyApproved.remove(session.id);
			d->serverGuestList.remove(session.id);
			if (d->network) {
				d->network->disconnectPeer(session.id,
					DisconnectReason::RemoteRequest);
			}
		}
	}
	d->recordAudit(QString(), QStringLiteral("access.%1").arg(decision),
		subject, QString());
	emit peerAccessChanged();
	emit serverGuestsChanged();
	return true;
}

ServiceCatalog CollabHostService::catalog() const {
	return d->localCatalog;
}

ServiceCatalog CollabHostService::advertisedCatalog() const {
	return d->advertisedCatalog;
}

quint64 CollabHostService::catalogRevision() const {
	return d->localCatalog.revision();
}

QString CollabHostService::lastError() const {
	return d->lastError;
}

CollabNamesService* CollabHostService::names() const {
	return d->names;
}

QString CollabHostService::subjectForPeer(const PeerId& peer) const {
	const QString userHash = d->peerUsers.value(peer);
	if (d->names) {
		return d->names->subjectFor(peer, userHash);
	}
	return userHash.isEmpty()
		? QStringLiteral("peer:%1").arg(QString::fromLatin1(peer.toHex()))
		: QStringLiteral("user:%1").arg(userHash);
}

bool CollabHostService::createService(const ServiceDescriptor& descriptor,
	QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	QString validationError;
	if (!descriptor.validate(&validationError)) {
		d->lastError = validationError;
		if (error) {
			*error = validationError;
		}
		return false;
	}
	if (d->localCatalog.service(descriptor.id)) {
		const QString message = QStringLiteral("Сервис %1 уже существует.").arg(descriptor.id);
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	}

	ServiceDescriptor stored = descriptor;
	if (stored.authority.owner.isEmpty()) {
		stored.authority.owner = stored.owner;
	}
	stored.policyRevision = 0;
	if (d->storage && !d->storage->saveService(stored, error)) {
		d->lastError = error ? *error : QStringLiteral("Не удалось сохранить сервис.");
		return false;
	}

	d->localCatalog.addOrUpdate(stored);
	d->policies.insert(stored.id, AccessPolicy{});
	d->syncLocalRuntimes();
	rebuildAdvertisedCatalog();
	emit servicesChanged();
	return true;
}

bool CollabHostService::updateService(const ServiceDescriptor& descriptor,
	QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	const auto existing = d->localCatalog.service(descriptor.id);
	if (!existing) {
		const QString message = QStringLiteral("Сервис %1 не найден.").arg(descriptor.id);
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	}

	QString validationError;
	if (!descriptor.validate(&validationError)) {
		d->lastError = validationError;
		if (error) {
			*error = validationError;
		}
		return false;
	}
	ServiceDescriptor updated = descriptor;
	if (d->policies.contains(updated.id)) {
		updated.policyRevision = d->policyRevisionFor(updated.id);
	}
	if (existing->toJson() == updated.toJson()) {
		return true;
	}
	if (updated.revision <= existing->revision) {
		updated.revision = existing->revision + 1;
	}
	if (d->storage && !d->storage->saveService(updated, error)) {
		d->lastError = error ? *error : QStringLiteral("Не удалось сохранить сервис.");
		return false;
	}

	d->localCatalog.addOrUpdate(updated);
	d->syncLocalRuntimes();
	rebuildAdvertisedCatalog();
	emit servicesChanged();
	return true;
}

bool CollabHostService::removeService(const QString& id, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	if (!d->localCatalog.service(id)) {
		const QString message = QStringLiteral("Сервис %1 не найден.").arg(id);
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	}
	if (d->storage && !d->storage->removeService(id, error)) {
		d->lastError = error ? *error : QStringLiteral("Не удалось удалить сервис.");
		return false;
	}
	d->localCatalog.remove(id);
	d->policies.remove(id);
	d->roles.remove(id);
	d->guestRights.remove(id);
	d->standbyDescriptors.remove(id);
	d->standbyPolicies.remove(id);
	d->removeServicePresence(id);
	clearLocks(id);
	d->syncLocalRuntimes();
	rebuildAdvertisedCatalog();
	emit servicesChanged();
	return true;
}

bool CollabHostService::setEnabled(const QString& id, bool enabled, QString* error) {
	const auto existing = d->localCatalog.service(id);
	if (!existing) {
		const QString message = QStringLiteral("Сервис %1 не найден.").arg(id);
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	}
	if (existing->enabled == enabled) {
		return true;
	}
	ServiceDescriptor updated = *existing;
	updated.enabled = enabled;
	return updateService(updated, error);
}

bool CollabHostService::shareDocument(const QString& documentClass,
	const QString& documentId, const QString& title, const QString& name,
	const QString& storageKind, const QString& storageRef, QString* id,
	QString* error) {
	if (!d->users || d->users->currentUserHash().isEmpty()) {
		const QString message = QStringLiteral("Сначала войдите в профиль: нужен владелец сервиса.");
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	}

	ServiceDescriptor descriptor;
	descriptor.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	descriptor.kind = QStringLiteral("document-room");
	descriptor.name = name.trimmed().isEmpty() ? title : name;
	descriptor.enabled = true;
	descriptor.owner = d->users->currentUserHash();
	descriptor.portMode = ServicePortMode::Inherit;
	descriptor.visibility = ServiceVisibility::Listed;
	descriptor.authority.owner = descriptor.owner;

	ServiceDocument document;
	document.id = documentId;
	document.documentClass = documentClass;
	document.title = title;
	document.storageKind = storageKind;
	document.storageRef = storageRef;
	descriptor.document = document;

	if (!createService(descriptor, error)) {
		return false;
	}
	if (id) {
		*id = descriptor.id;
	}
	return true;
}

bool CollabHostService::joinService(const PeerId& peer, const QString& serviceId,
	const QString& documentId, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	if (!d->network || !d->network->isRunning()) {
		return fail(QStringLiteral("Сетевой режим выключен."));
	}
	bool connected = false;
	for (const auto& connectedPeer : d->network->peers()) {
		if (connectedPeer.id == peer) {
			connected = true;
			break;
		}
	}
	if (!connected) {
		return fail(QStringLiteral("Пир не подключён."));
	}
if (d->isLocalActiveLeader(serviceId)) {
	return fail(QStringLiteral("Это собственный активный сервис узла."));
}
	const auto remote = d->remoteCatalogs.constFind(peer);
	if (remote == d->remoteCatalogs.constEnd()) {
		return fail(QStringLiteral("Каталог пира ещё не получен."));
	}
	const auto descriptor = remote->service(serviceId);
	if (!descriptor) {
		return fail(QStringLiteral("Сервис не найден в каталоге пира."));
	}
	if (!descriptor->enabled) {
		return fail(QStringLiteral("Сервис временно недоступен."));
	}
	QString targetDocument = documentId;
	if (targetDocument.isEmpty()) {
		targetDocument = descriptor->document.id;
	}
	if (targetDocument.isEmpty()) {
		return fail(QStringLiteral("У сервиса нет документов."));
	}
	const bool documentFound = descriptor->document.id == targetDocument;
	if (!documentFound) {
		return fail(QStringLiteral("Документ не найден в описании сервиса."));
	}
d->rememberServiceDescriptor(serviceId, *descriptor);

	auto& runtime = d->runtimes[serviceId];
	if (!runtime) {
		runtime = std::make_shared<Private::ServiceRuntime>();
		runtime->serviceId = serviceId;
	}
	if (runtime->hosting && runtime->isLeader) {
		return fail(QStringLiteral("Это собственный активный сервис узла."));
	}
	if (!runtime->hostPeer.isEmpty() && runtime->hostPeer != peer
		&& !d->rebinds.contains(serviceId)) {
		return fail(QStringLiteral("Сервис уже подключён к другому пиру."));
	}
	runtime->hostPeer = peer;
	d->guestRights.remove(serviceId);
	if (!runtime->documents.contains(targetDocument)) {
		runtime->documents.insert(targetDocument,
			std::make_shared<Private::DocumentRuntime>(this, serviceId, targetDocument));
	}
	AuthorityState& guestState = d->authorityStates[serviceId];
	guestState.setTimings(d->authorityTimings);
	guestState.setService(serviceId);
	guestState.setOwner(d->authorityOwner(*descriptor));
	guestState.setSuccessors(descriptor->authority.successors);
	QStringList initialMembers;
	initialMembers.append(QString::fromLatin1(normalizePeerId(peer)));
	initialMembers.append(d->selfPeerKey());
	guestState.applyHeartbeat(QString::fromLatin1(normalizePeerId(peer)),
		descriptor->authority.epoch, descriptor->revision, initialMembers,
		d->authorityNowMs());
	auto& term = d->termState(serviceId);
	term.knownMembers = initialMembers;
	term.knownMembers.sort();

	d->sendServicePayload(peer,
		CollabMessages::encodeSyncRequest(serviceId, targetDocument,
			d->network->localPort()));
	// Вход уже ушёл на том же упорядоченном канале: хост обработает его раньше
	// авторских состояний и примет синхронизацию своих сообщений автора.
	d->sendOwnChatStatesToHost(serviceId);
	d->sendFanoutCapability(serviceId);
	emit joinedServicesChanged();
	return true;
}

bool CollabHostService::isServiceHostedLocally(const QString& serviceId) const {
	return d->isLocalActiveLeader(serviceId);
}

bool CollabHostService::leaveService(const QString& serviceId) {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime || runtime->hosting) {
		return false;
	}
	if (d->network && d->network->isRunning()
		&& !runtime->hostPeer.isEmpty()) {
		QJsonObject leave;
		leave.insert(QStringLiteral("v"), 1);
		leave.insert(QStringLiteral("type"), QStringLiteral("service-leave"));
		leave.insert(QStringLiteral("service"), serviceId);
		d->network->send(runtime->hostPeer, kControlChannel,
			QJsonDocument(leave).toJson(QJsonDocument::Compact), nullptr);
	}
	d->runtimes.remove(serviceId);
	d->guestRights.remove(serviceId);
	d->standbyDescriptors.remove(serviceId);
	d->standbyPolicies.remove(serviceId);
	d->removeServicePresence(serviceId);
	d->resetLocalFanout(serviceId);
	d->fanoutStates.remove(serviceId);
	clearLocks(serviceId);
	emit joinedServicesChanged();
	return true;
}

bool CollabHostService::isServiceJoined(const QString& serviceId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	return runtime && !runtime->hosting;
}

QVector<QString> CollabHostService::joinedServices() const {
	QVector<QString> result;
	for (auto it = d->runtimes.constBegin(); it != d->runtimes.constEnd(); ++it) {
		if (!it.value()->hosting) {
			result.append(it.value()->serviceId);
		}
	}
	return result;
}

PeerId CollabHostService::serviceHostPeer(const QString& serviceId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime || runtime->hosting) {
		return {};
	}
	return runtime->hostPeer;
}

TextReplica* CollabHostService::textReplica(const QString& serviceId,
	const QString& documentId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return nullptr;
	}
	const auto document = runtime->documents.constFind(documentId);
	if (document == runtime->documents.constEnd()) {
		return nullptr;
	}
	return document.value()->text.get();
}

WhiteboardReplica* CollabHostService::boardReplica(const QString& serviceId,
	const QString& documentId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return nullptr;
	}
	const auto document = runtime->documents.constFind(documentId);
	if (document == runtime->documents.constEnd()) {
		return nullptr;
	}
	return document.value()->board.get();
}

bool CollabHostService::insertText(const QString& serviceId,
	const QString& documentId, int index, const QString& value, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		return fail(QStringLiteral("Документ сервиса не найден."));
	}
	auto* text = document.value()->text.get();
	if (index < 0 || index > text->length()) {
		return fail(QStringLiteral("Индекс вставки вне текста."));
	}
	if (!runtime->hosting && runtime->hostPeer.isEmpty()) {
		return fail(QStringLiteral("Сервис не подключён к хозяину."));
	}
	const auto characters = text->insertLocal(index, value);
	for (const auto& character : characters) {
		const QByteArray payload = CollabMessages::encodeTextInsert(
			character, serviceId, documentId);
		if (d->isLocalActiveLeader(serviceId)) {
			d->fanout(*runtime, payload);
		}
		else {
			d->sendServicePayload(runtime->hostPeer, payload);
		}
	}
	return true;
}

bool CollabHostService::removeText(const QString& serviceId,
	const QString& documentId, int index, int count, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		return fail(QStringLiteral("Документ сервиса не найден."));
	}
	auto* text = document.value()->text.get();
	if (index < 0 || count < 0 || index + count > text->length()) {
		return fail(QStringLiteral("Диапазон удаления вне текста."));
	}
	if (!runtime->hosting && runtime->hostPeer.isEmpty()) {
		return fail(QStringLiteral("Сервис не подключён к хозяину."));
	}
	const auto ids = text->removeLocal(index, count);
	for (const auto& id : ids) {
		const QByteArray payload = CollabMessages::encodeTextDelete(
			id, serviceId, documentId);
		if (d->isLocalActiveLeader(serviceId)) {
			d->fanout(*runtime, payload);
		}
		else {
			d->sendServicePayload(runtime->hostPeer, payload);
		}
	}
	return true;
}

bool CollabHostService::addBoardShape(const QString& serviceId,
	const QString& documentId, const QString& type, const QVector<QPointF>& points,
	const QString& color, double width, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		return fail(QStringLiteral("Документ сервиса не найден."));
	}
	if (!runtime->hosting && runtime->hostPeer.isEmpty()) {
		return fail(QStringLiteral("Сервис не подключён к хозяину."));
	}
	const CollabShape shape = document.value()->board->addLocal(
		type, points, color, width);
	const QByteArray payload = CollabMessages::encodeBoardUpsert(
		shape, serviceId, documentId);
	if (d->isLocalActiveLeader(serviceId)) {
		d->fanout(*runtime, payload);
	}
	else {
		d->sendServicePayload(runtime->hostPeer, payload);
	}
	return true;
}

bool CollabHostService::removeBoardShape(const QString& serviceId,
	const QString& documentId, const QString& shapeId, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		return fail(QStringLiteral("Документ сервиса не найден."));
	}
	if (!runtime->hosting && runtime->hostPeer.isEmpty()) {
		return fail(QStringLiteral("Сервис не подключён к хозяину."));
	}
	if (!document.value()->board->removeLocal(shapeId)) {
		return fail(QStringLiteral("Фигура не найдена."));
	}
	const QByteArray payload = CollabMessages::encodeBoardRemove(
		shapeId, serviceId, documentId);
	if (d->isLocalActiveLeader(serviceId)) {
		d->fanout(*runtime, payload);
	}
	else {
		d->sendServicePayload(runtime->hostPeer, payload);
	}
	return true;
}

AccessPolicy CollabHostService::accessPolicy(const QString& serviceId) const {
	return d->policies.value(serviceId);
}

QVector<RightDeclaration> CollabHostService::accessDeclarations(
	const QString& serviceId) const {
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return {};
	}
	return d->declarationsForDescriptor(*descriptor);
}

bool CollabHostService::setAccessRule(const QString& serviceId,
	const AccessRule& rule, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return fail(QStringLiteral("Сервис %1 не найден.").arg(serviceId));
	}
	const auto declarations = d->declarationsForDescriptor(*descriptor);
	AccessPolicy policy = d->policies.value(serviceId);
	QString localError;
	if (!policy.setRule(rule, declarations, &localError)) {
		return fail(localError);
	}
	policy.setRevision(policy.revision() + 1);
	if (d->storage && !d->storage->saveAccessPolicy(serviceId, policy, error)) {
		return fail(error ? *error : QStringLiteral("Не удалось сохранить политику доступа."));
	}
	d->policies.insert(serviceId, policy);

	ServiceDescriptor updated = *descriptor;
	updated.policyRevision = policy.revision();
	if (!updateService(updated, error)) {
		return false;
	}
	d->broadcastAccess(serviceId, true);
	emit accessChanged(serviceId);
	d->recordAudit(serviceId, QStringLiteral("access.set"),
		QStringLiteral("%1|%2|%3").arg(rule.subject, rule.scope, rule.key),
		QString::fromUtf8(QJsonDocument(QJsonArray{ rule.value }).toJson(
			QJsonDocument::Compact)));
	return true;
}

bool CollabHostService::removeAccessRule(const QString& serviceId,
	const QString& subject, const QString& scope, const QString& key,
	QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return fail(QStringLiteral("Сервис %1 не найден.").arg(serviceId));
	}
	AccessPolicy policy = d->policies.value(serviceId);
	if (!policy.removeRule(subject, scope, key)) {
		return fail(QStringLiteral("Правило доступа не найдено."));
	}
	policy.setRevision(policy.revision() + 1);
	if (d->storage && !d->storage->saveAccessPolicy(serviceId, policy, error)) {
		return fail(error ? *error : QStringLiteral("Не удалось сохранить политику доступа."));
	}
	d->policies.insert(serviceId, policy);

	ServiceDescriptor updated = *descriptor;
	updated.policyRevision = policy.revision();
	if (!updateService(updated, error)) {
		return false;
	}
	d->broadcastAccess(serviceId, true);
	emit accessChanged(serviceId);
	d->recordAudit(serviceId, QStringLiteral("access.remove"),
		QStringLiteral("%1|%2|%3").arg(subject, scope, key), QString());
	return true;
}

std::optional<EffectiveRights> CollabHostService::effectiveRights(
	const QString& serviceId) const {
	const auto local = d->localCatalog.service(serviceId);
	if (local) {
		const QString subject = (d->users && !d->users->currentUserHash().isEmpty())
			? d->users->currentUserHash() : local->owner;
		return d->rightsForSubject(serviceId, subject);
	}
	const auto cached = d->guestRights.constFind(serviceId);
	if (cached == d->guestRights.constEnd()) {
		return std::nullopt;
	}
	return *cached;
}

std::optional<EffectiveRights> CollabHostService::effectiveRightsForSubject(
	const QString& serviceId, const QString& subject, const QString& documentId,
	const QString& itemId) const {
	return d->rightsForSubject(serviceId, subject, documentId, itemId);
}

bool CollabHostService::can(const QString& serviceId, const QString& key,
	const QString& itemId) const {
	const auto rights = effectiveRights(serviceId);
	if (!rights) {
		return false;
	}
	return d->allowedByRights(*rights, key, itemId);
}

bool CollabHostService::canBoardCard(const QString& serviceId,
	const QString& documentId, const QString& itemId, const QString& key,
	const QString& subject) const {
	const QString target = subject.isEmpty() ? d->localSubject() : subject;
	const auto rights = d->rightsForSubject(serviceId, target, documentId, itemId);
	if (rights) {
		return d->allowedByRights(*rights, key, itemId);
	}
	// На гостевом узле локальной политики ACL нет: используем права из
	// access-effective/access-updated (значения и item-исключения).
	const auto cached = effectiveRights(serviceId);
	if (!cached) {
		return false;
	}
	return d->allowedByRights(*cached, key, itemId);
}

bool CollabHostService::setBoardAdministrator(const QString& serviceId,
	const QString& subject, bool administrator, QString* error) {
	if (subject.trimmed().isEmpty()) {
		d->lastError = QStringLiteral("Не задан администратор доски.");
		if (error) {
			*error = d->lastError;
		}
		return false;
	}
	AccessRule rule;
	rule.subject = subject.trimmed();
	rule.scope = QStringLiteral("service");
	rule.key = QStringLiteral("board.admin");
	rule.value = administrator ? QStringLiteral("allow") : QStringLiteral("deny");
	return setAccessRule(serviceId, rule, error);
}

bool CollabHostService::isBoardAdministrator(const QString& serviceId,
	const QString& subject) const {
	const auto rights = subject.isEmpty()
		? effectiveRights(serviceId)
		: effectiveRightsForSubject(serviceId, subject);
	return rights && rights->allowed(QStringLiteral("board.admin"));
}

bool CollabHostService::setServiceRole(const QString& serviceId,
	const QString& subject, ServiceRole role, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		d->lastError = QStringLiteral("Сервис %1 не найден.").arg(serviceId);
		if (error) {
			*error = d->lastError;
		}
		return false;
	}
	const QString target = subject.trimmed();
	if (target.isEmpty()) {
		d->lastError = QStringLiteral("Не задан субъект роли.");
		if (error) {
			*error = d->lastError;
		}
		return false;
	}
	if (role == ServiceRole::Owner) {
		d->lastError = QStringLiteral("Владелец задаётся только дескриптором сервиса.");
		if (error) {
			*error = d->lastError;
		}
		return false;
	}
	if (d->storage && !d->storage->saveRole(serviceId, target, role, error)) {
		d->lastError = error ? *error : QStringLiteral("Не удалось сохранить роль.");
		return false;
	}
	d->roles[serviceId].insert(target, role);
	if (role == ServiceRole::Admin) {
		const auto descriptor = d->localCatalog.service(serviceId);
		if (descriptor && descriptor->authority.successors.isEmpty()) {
			addSuccessor(serviceId, target, 0, nullptr);
		}
	}
	d->recordAudit(serviceId, QStringLiteral("role.set"), target,
		serviceRoleName(role));
	emit rolesChanged(serviceId);
	return true;
}

ServiceRole CollabHostService::serviceRole(const QString& serviceId,
	const QString& subject) const {
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return ServiceRole::Member;
	}
	const QString target = subject.isEmpty() ? d->localSubject() : subject;
	if (d->isOwnerSubject(*descriptor, target)) {
		return ServiceRole::Owner;
	}
	return d->roles.value(serviceId).value(target, ServiceRole::Member);
}

QHash<QString, ServiceRole> CollabHostService::serviceRoles(
	const QString& serviceId) const {
	QHash<QString, ServiceRole> result = d->roles.value(serviceId);
	const auto descriptor = d->localCatalog.service(serviceId);
	if (descriptor && !descriptor->owner.isEmpty()) {
		result.insert(descriptor->owner, ServiceRole::Owner);
	}
	return result;
}

QVector<AuditEntry> CollabHostService::audit(const QString& serviceId,
	int limit) const {
	QVector<AuditEntry> entries;
	if (!d->storage) {
		return entries;
	}
	QString error;
	if (!d->storage->loadAudit(serviceId, limit, &entries, &error)) {
		qWarning() << "CollabHostService: audit read failed:" << error;
	}
	return entries;
}

QVector<AuditEntry> CollabHostService::auditServer(int limit) const {
	QVector<AuditEntry> entries;
	if (!d->storage || limit <= 0) {
		return entries;
	}
	entries.append(audit(QString(), limit));
	for (const auto& descriptor : d->localCatalog.services()) {
		entries.append(audit(descriptor.id, limit));
	}
	std::sort(entries.begin(), entries.end(),
		[](const AuditEntry& left, const AuditEntry& right) {
			return left.timestampMs > right.timestampMs;
		});
	if (entries.size() > limit) {
		entries.resize(limit);
	}
	return entries;
}

void CollabHostService::recordAuditEntry(const AuditEntry& entry) {
	if (!d->storage || d->shuttingDown) {
		return;
	}
	AuditEntry copy = entry;
	if (copy.timestampMs <= 0) {
		copy.timestampMs = QDateTime::currentMSecsSinceEpoch();
	}
	if (copy.actor.isEmpty()) {
		copy.actor = d->localSubject();
	}
	QString error;
	if (!d->storage->appendAudit(copy, &error)) {
		qWarning() << "CollabHostService: audit write failed:" << error;
	}
	emit auditAppended();
}

bool CollabHostService::createInvite(const QString& serviceId, ServiceRole role,
	int ttlSeconds, int maxUses, QString* token, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	if (token) {
		token->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	if (!d->users || !d->users->identityCard()) {
		return fail(QStringLiteral("Для приглашения нужен авторизованный профиль."));
	}
	if (!d->localCatalog.service(serviceId)) {
		return fail(QStringLiteral("Сервис %1 не найден.").arg(serviceId));
	}
	if (role == ServiceRole::Owner) {
		return fail(QStringLiteral("Приглашение владельца запрещено."));
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	InvitePayload payload;
	payload.serviceId = serviceId;
	payload.role = serviceRoleName(role);
	payload.jti = QUuid::createUuid().toString(QUuid::WithoutBraces);
	payload.issuedAtMs = now;
	payload.expiresAtMs = now
		+ static_cast<qint64>(qBound(60, ttlSeconds, 7 * 24 * 3600)) * 1000;
	payload.maxUses = qBound(1, maxUses, 100);
	const auto card = d->users->identityCard();
	const QByteArray encoded = createInviteToken(payload, *card,
		[this](const QByteArray& bytes) {
			return d->users ? d->users->signMessage(bytes) : QByteArray();
		});
	if (encoded.isEmpty()) {
		return fail(QStringLiteral("Не удалось подписать приглашение."));
	}
	InviteRecord record;
	record.jti = payload.jti;
	record.serviceId = serviceId;
	record.role = payload.role;
	record.issuer = card->userHash;
	record.issuedAtMs = payload.issuedAtMs;
	record.expiresAtMs = payload.expiresAtMs;
	record.maxUses = payload.maxUses;
	record.token = QString::fromLatin1(encoded);
	if (d->storage && !d->storage->saveInvite(record, error)) {
		return fail(error ? *error : QStringLiteral("Не удалось сохранить приглашение."));
	}
	d->recordAudit(serviceId, QStringLiteral("invite.create"), payload.jti,
		payload.role);
	emit invitesChanged(payload.serviceId);
	if (token) {
		*token = QString::fromLatin1(encoded);
	}
	return true;
}

bool CollabHostService::verifyInvite(const QString& token, InvitePayload* payload,
	QString* error) const {
	QString localError;
	const auto parsed = parseInviteToken(token.toLatin1(), &localError);
	if (!parsed) {
		if (error) {
			*error = localError;
		}
		return false;
	}
	if (!verifyInviteToken(*parsed, QDateTime::currentMSecsSinceEpoch(),
		&localError)) {
		if (error) {
			*error = localError;
		}
		return false;
	}
	if (!d->localCatalog.service(parsed->payload.serviceId)) {
		if (error) {
			*error = QStringLiteral("Сервис приглашения не найден.");
		}
		return false;
	}
	QVector<InviteRecord> records;
	QString storageError;
	if (d->storage && d->storage->loadInvites(parsed->payload.serviceId,
		&records, &storageError)) {
		const auto record = std::find_if(records.cbegin(), records.cend(),
			[&parsed](const InviteRecord& entry) {
				return entry.jti == parsed->payload.jti;
			});
		if (record == records.cend() || record->revoked
			|| record->uses >= record->maxUses) {
			if (error) {
				*error = QStringLiteral("Приглашение отозвано или исчерпано.");
			}
			return false;
		}
	}
	if (payload) {
		*payload = parsed->payload;
	}
	return true;
}

QVector<InviteRecord> CollabHostService::invites(const QString& serviceId) const {
	QVector<InviteRecord> records;
	if (d->storage) {
		QString error;
		d->storage->loadInvites(serviceId, &records, &error);
	}
	return records;
}

QVector<InviteUse> CollabHostService::inviteUses(const QString& serviceId) const {
	QVector<InviteUse> uses;
	if (d->storage) {
		QString error;
		d->storage->loadInviteUses(serviceId, &uses, &error);
	}
	return uses;
}

bool CollabHostService::revokeInvite(const QString& jti, QString* error) {
	if (!d->storage) {
		if (error) {
			*error = QStringLiteral("Хранилище недоступно.");
		}
		return false;
	}
	QString serviceId;
	for (const auto& record : invites()) {
		if (record.jti == jti) {
			serviceId = record.serviceId;
			break;
		}
	}
	if (!d->storage->revokeInvite(jti, error)) {
		return false;
	}
	emit invitesChanged(serviceId);
	return true;
}

bool CollabHostService::redeemInvite(const PeerId& peer, const QString& token,
	QString* error) {
	InvitePayload payload;
	if (!verifyInvite(token, &payload, error)) {
		return false;
	}
	const auto role = serviceRoleFromName(payload.role);
	if (!role || *role == ServiceRole::Owner) {
		if (error) {
			*error = QStringLiteral("Недопустимая роль приглашения.");
		}
		return false;
	}
	const QString subject = subjectForPeer(peer);
	if (d->storage && !d->storage->consumeInvite(payload.jti, subject,
		QDateTime::currentMSecsSinceEpoch(), error)) {
		return false;
	}
	if (d->storage && !d->storage->saveRole(payload.serviceId, subject,
		*role, error)) {
		return false;
	}
	d->roles[payload.serviceId].insert(subject, *role);
	d->recordAudit(payload.serviceId, QStringLiteral("invite.redeem"),
		subject, payload.jti);
	emit rolesChanged(payload.serviceId);
	emit invitesChanged(payload.serviceId);
	return true;
}

bool CollabHostService::sendInvite(const PeerId& peer, const QString& token,
	QString* error) {
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	return d->network->send(peer, kControlChannel,
		InviteMessages::encodeRedeem(QString(), token), error);
}

bool CollabHostService::acceptInvite(const QString& address, const QString& token,
	QString* error) {
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	PeerId target;
	QHostAddress targetHost;
	quint16 targetPort = 0;
	const bool parsedTarget = parseInviteAddress(address, &targetHost, &targetPort);
	const auto connected = d->network->peers();
	for (const auto& session : connected) {
		if (parsedTarget && session.port == targetPort
			&& sameInviteAddress(session.address, targetHost)) {
			target = session.id;
			break;
		}
	}
	if (target.isEmpty() && !parsedTarget && !connected.isEmpty()) {
		target = connected.first().id;
	}
	else {
		QEventLoop loop;
		QTimer timer;
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		QObject::connect(d->network, &CollabNetworkService::peerConnected,
			&loop, [&](const PeerSessionInfo& session) {
				target = session.id;
				loop.quit();
			});
		timer.start(5000);
		if (!d->network->connectTo(address, QString(), error)) {
			return false;
		}
		loop.exec();
	}
	if (target.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не удалось подключиться к серверу приглашения.");
		}
		return false;
	}
	bool accepted = false;
	QString denied;
	QEventLoop wait;
	QTimer waitTimer;
	waitTimer.setSingleShot(true);
	QObject::connect(&waitTimer, &QTimer::timeout, &wait, &QEventLoop::quit);
	const auto acceptedConnection = QObject::connect(this,
		&CollabHostService::inviteRedeemed, &wait,
		[&](const QString&, const QString&) {
			accepted = true;
			wait.quit();
		});
	const auto deniedConnection = QObject::connect(this,
		&CollabHostService::inviteDenied, &wait,
		[&](const QString&, const QString& reason) {
			denied = reason;
			wait.quit();
		});
	if (!sendInvite(target, token, error)) {
		QObject::disconnect(acceptedConnection);
		QObject::disconnect(deniedConnection);
		return false;
	}
	waitTimer.start(5000);
	wait.exec();
	QObject::disconnect(acceptedConnection);
	QObject::disconnect(deniedConnection);
	if (!accepted) {
		if (error) {
			*error = denied.isEmpty()
				? QStringLiteral("Приглашение не подтверждено.") : denied;
		}
		return false;
	}
	return true;
}

void CollabHostService::acceptInviteAsync(const QString& address,
	const QString& token, std::function<void(bool, const QString&)> callback) {
	if (!callback) {
		return;
	}
	if (!d->network) {
		callback(false, QStringLiteral("Сетевой режим недоступен."));
		return;
	}
	QHostAddress targetHost;
	quint16 targetPort = 0;
	if (!parseInviteAddress(address, &targetHost, &targetPort)) {
		callback(false, QStringLiteral("Адрес сервера должен быть в формате host:port."));
		return;
	}
	const QString cleanToken = token.trimmed();
	QString error;
	const auto parsedToken = parseInviteToken(cleanToken.toLatin1(), &error);
	if (!parsedToken) {
		callback(false, error);
		return;
	}
	const QString expectedServiceId = parsedToken->payload.serviceId;

	if (!d->network->isRunning() && !d->network->setEnabled(true, &error)) {
		callback(false, error.isEmpty()
			? QStringLiteral("Не удалось включить сетевой режим.") : error);
		return;
	}

	struct State {
		int phase = 0;
		bool finished = false;
		PeerId targetPeer;
	};
	auto state = std::make_shared<State>();

	auto* jobContext = new QObject(this);
	auto* timer = new QTimer(jobContext);
	timer->setSingleShot(true);
	timer->setInterval(5000);

	auto finish = [state, jobContext, timer, callback](bool ok,
		const QString& message) {
		if (state->finished) {
			return;
		}
		state->finished = true;
		timer->stop();
		jobContext->deleteLater();
		callback(ok, message);
	};

	auto startRedeem = [this, state, cleanToken, timer, finish]() {
		if (state->finished || state->targetPeer.isEmpty()) {
			return;
		}
		QString sendError;
		if (!sendInvite(state->targetPeer, cleanToken, &sendError)) {
			finish(false, sendError);
			return;
		}
		timer->start();
	};

	const auto matchesSession = [targetHost, targetPort](const PeerSessionInfo& session) {
		return session.port == targetPort
			&& sameInviteAddress(session.address, targetHost);
	};

	QObject::connect(d->network.data(), &CollabNetworkService::peerConnected,
		jobContext, [state, matchesSession, startRedeem](const PeerSessionInfo& session) {
			if (state->finished || state->phase != 0 || !matchesSession(session)) {
				return;
			}
			state->targetPeer = session.id;
			state->phase = 1;
			startRedeem();
		});

	QObject::connect(this, &CollabHostService::inviteRedeemResponse, jobContext,
		[state, expectedServiceId, finish](const PeerId& peer, const QString& serviceId,
			bool accepted, const QString&, const QString& reason) {
			if (state->finished || state->phase != 1 || peer != state->targetPeer
				|| serviceId != expectedServiceId) {
				return;
			}
			finish(accepted, accepted ? QString()
				: (reason.isEmpty() ? QStringLiteral("Приглашение отклонено.") : reason));
		});

	QObject::connect(timer, &QTimer::timeout, jobContext, [state, finish] {
		finish(false, state->phase == 0
			? QStringLiteral("Не удалось подключиться к серверу приглашения.")
			: QStringLiteral("Приглашение не подтверждено сервером."));
	});

	PeerId existingPeer;
	for (const auto& session : d->network->peers()) {
		if (matchesSession(session)) {
			existingPeer = session.id;
			break;
		}
	}
	if (!existingPeer.isEmpty()) {
		state->targetPeer = existingPeer;
		state->phase = 1;
		startRedeem();
	}
	else if (!d->network->connectTo(targetHost, targetPort, QString(), &error)) {
		finish(false, error);
	}
	timer->start();
}

QVector<PendingGuest> CollabHostService::pendingGuests(
	const QString& serviceId) const {
	QVector<PendingGuest> result;
	const auto guests = d->pendingGuests.constFind(serviceId);
	if (guests == d->pendingGuests.constEnd()) {
		return result;
	}
	for (const auto& guest : guests.value()) {
		result.append(guest);
	}
	return result;
}

bool CollabHostService::approveGuest(const QString& serviceId,
	const PeerId& peer, ServiceRole role, QString* error) {
	auto guests = d->pendingGuests.find(serviceId);
	if (guests == d->pendingGuests.end() || !guests.value().contains(peer)) {
		if (error) {
			*error = QStringLiteral("Гость не найден в очереди.");
		}
		return false;
	}
	const PendingGuest guest = guests.value().value(peer);
	if (d->storage && !d->storage->saveRole(serviceId, guest.subject, role, error)) {
		return false;
	}
	d->roles[serviceId].insert(guest.subject, role);
	guests.value().remove(peer);
	d->recordAudit(serviceId, QStringLiteral("guest.approve"), guest.subject,
		serviceRoleName(role));
	emit rolesChanged(serviceId);
	emit guestChanged(serviceId);
	return true;
}

bool CollabHostService::denyGuest(const QString& serviceId, const PeerId& peer,
	const QString& reason, QString* error) {
	auto guests = d->pendingGuests.find(serviceId);
	if (guests == d->pendingGuests.end() || !guests.value().contains(peer)) {
		if (error) {
			*error = QStringLiteral("Гость не найден в очереди.");
		}
		return false;
	}
	const PendingGuest guest = guests.value().take(peer);
	d->recordAudit(serviceId, QStringLiteral("guest.deny"), guest.subject, reason);
	d->sendAccessDenied(peer, serviceId, QStringLiteral("service.join"), QString(),
		reason.isEmpty() ? QStringLiteral("Доступ отклонён.") : reason);
	emit guestChanged(serviceId);
	return true;
}

bool CollabHostService::setTrustMode(const QString& serviceId,
	ServiceTrustMode mode, QString* error) {
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		if (error) {
			*error = QStringLiteral("Сервис не найден.");
		}
		return false;
	}
	ServiceDescriptor updated = *descriptor;
	updated.trustMode = mode;
	if (!updateService(updated, error)) {
		return false;
	}
	d->recordAudit(serviceId, QStringLiteral("trust.mode"), serviceTrustModeName(mode),
		QString());
	return true;
}

bool CollabHostService::sendChat(const QString& serviceId, const QString& text,
	QString* error) {
	const QString body = text.trimmed();
	if (body.isEmpty() || body.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Сообщение чата пустое или слишком длинное.");
		}
		return false;
	}
	const auto runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		if (error) {
			*error = QStringLiteral("Сервис не открыт.");
		}
		return false;
	}
	if (!d->isServiceWritable(serviceId)) {
		if (error) {
			*error = QStringLiteral("Чат только для чтения: идёт смена ведущего или ведущий недоступен.");
		}
		return false;
	}
	const auto rights = effectiveRights(serviceId);
	if (rights && !rights->allowed(QStringLiteral("chat.send"), true)) {
		if (error) {
			*error = QStringLiteral("Нет права писать в чат этой комнаты.");
		}
		return false;
	}
	ChatMessage message;
	message.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	message.serviceId = serviceId;
	message.storageId = d->chatStorageId(serviceId);
	message.author = d->localSubject();
	message.authorName = d->users && d->users->identityCard()
		? d->users->identityCard()->displayName : QString();
	message.text = body;
	message.timestampMs = QDateTime::currentMSecsSinceEpoch();
	const QJsonArray attachments = d->messageAttachments(body);
	if (!attachments.isEmpty()) {
		message.attachments = attachments;
		message.kind = isStickerOnlyText(body)
			? QStringLiteral("sticker") : QStringLiteral("media");
	}
	// Цвет назначает ведущий: у гостя номер в палитре проставит сервер,
	// иначе при переподключении цвет разошёлся бы с профилем узла.
	if (d->isLocalActiveLeader(serviceId)) {
		message.color = d->participantColor(message.author);
		if (auto* journal = d->chatJournalFor(serviceId)) {
			if (!journal->append(message, error)) {
				return false;
			}
		}
		ChatMessage wire = message;
		wire.fromAuthor = true;
		for (const auto& peer : runtime->peers) {
			d->sendToChannel(peer, kControlChannel, ChatMessages::encode(wire));
			d->pushSmallImagesForMessage(peer, message);
		}
		emit chatMessageReceived(serviceId, message);
		return true;
	}
	if (runtime->hostPeer.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нет ведущего для чата.");
		}
		return false;
	}
	const bool sent = d->network && d->network->send(runtime->hostPeer,
		kControlChannel, ChatMessages::encode(message), error);
	if (sent) {
		d->pushSmallImagesForMessage(runtime->hostPeer, message);
	}
	return sent;
}

bool CollabHostService::ingestLocalBridgedChat(const QString& serviceId,
	const ChatMessage& message, bool broadcastLive, QString* error) {
	if (error) {
		error->clear();
	}
	const auto runtime = d->runtimeFor(serviceId);
	if (!runtime || !d->isLocalActiveLeader(serviceId) || message.id.isEmpty()
		|| message.deleted || message.text.trimmed().isEmpty()
		|| message.text.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Сервис не является активным локальным ведущим чата или сообщение некорректно.");
		}
		return false;
	}
	ChatJournal* journal = d->chatJournalFor(serviceId);
	if (!journal) {
		if (error) {
			*error = QStringLiteral("Журнал чата недоступен.");
		}
		return false;
	}
	if (journal->message(message.id).has_value()) {
		return true;
	}
	const QString authorSubject = RoomBoardRules::canonicalSubject(message.author);
	if (authorSubject == QLatin1String("all")) {
		if (error) {
			*error = QStringLiteral("Не указан субъект автора сообщения моста.");
		}
		return false;
	}
	if (broadcastLive) {
		const auto descriptor = d->localCatalog.service(serviceId);
		const QString docId = descriptor ? descriptor->document.id : QString();
		const auto rights = d->rightsForSubject(serviceId, authorSubject, docId);
		if (rights && !rights->allowed(QStringLiteral("chat.send"), true)) {
			if (error) {
				*error = QStringLiteral("Нет права писать в чат этой комнаты.");
			}
			return false;
		}
	}
	ChatMessage normalized = message;
	normalized.serviceId = serviceId;
	normalized.storageId = d->chatStorageId(serviceId);
	normalized.author = authorSubject;
	if (normalized.authorName.trimmed().isEmpty()) {
		normalized.authorName = d->names
			? d->names->canonicalName(authorSubject, authorSubject) : authorSubject;
	}
	if (normalized.timestampMs <= 0) {
		normalized.timestampMs = QDateTime::currentMSecsSinceEpoch();
	}
	normalized.color = d->participantColor(authorSubject);
	normalized.version = 1;
	normalized.fromAuthor = true;
	normalized.sync = false;
	normalized.deleted = false;
	normalized.serverSeq = 0;
	bool changed = false;
	if (!journal->receiveState(normalized, true, false, &changed, error)) {
		return false;
	}
	if (!changed || !broadcastLive) {
		return true;
	}
	const QByteArray encoded = ChatMessages::encode(normalized);
	for (const auto& target : runtime->peers) {
		d->sendToChannel(target, kControlChannel, encoded);
	}
	const auto storedOpt = journal->message(message.id);
	ChatMessage stored = storedOpt ? *storedOpt : normalized;
	stored.fromAuthor = false;
	emit chatMessageReceived(serviceId, stored);
	return true;
}

bool CollabHostService::sendBridgedChatToLeader(const QString& serviceId,
	const ChatMessage& message, const QString& originPeerHex, QString* error) {
	if (error) {
		error->clear();
	}
	const auto runtime = d->runtimeFor(serviceId);
	if (!runtime || runtime->hosting || runtime->hostPeer.isEmpty()
		|| !d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Узел не подключён к ведущему удалённого сервиса (сеть узла выключена или сервис не открыт).");
		}
		return false;
	}
	ChatMessage normalized = message;
	normalized.serviceId = serviceId;
	normalized.author = RoomBoardRules::canonicalSubject(message.author);
	normalized.fromAuthor = true;
	normalized.sync = false;
	normalized.deleted = false;
	normalized.version = 1;
	normalized.serverSeq = 0;
	QJsonObject object = QJsonDocument::fromJson(
		ChatMessages::encode(normalized)).object();
	QJsonObject bridgeMeta;
	bridgeMeta.insert(QStringLiteral("subject"), normalized.author);
	bridgeMeta.insert(QStringLiteral("authorName"), normalized.authorName);
	bridgeMeta.insert(QStringLiteral("peer"), originPeerHex);
	object.insert(QStringLiteral("bridge"), bridgeMeta);
	return d->network->send(runtime->hostPeer, kControlChannel,
		QJsonDocument(object).toJson(QJsonDocument::Compact), error);
}

bool CollabHostService::sendBridgeMessage(const PeerId& target,
	const QJsonObject& body, QString* error) {
	if (error) {
		error->clear();
	}
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сеть узла выключена.");
		}
		return false;
	}
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), 1);
	if (object.value(QStringLiteral("type")).toString().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Сообщение моста без типа.");
		}
		return false;
	}
	return d->network->send(target, kControlChannel,
		QJsonDocument(object).toJson(QJsonDocument::Compact), error);
}

bool CollabHostService::sendGuestChat(const PeerId& peer, const QString& text,
	QString* error) {
	const QString body = text.trimmed();
	if (body.isEmpty() || body.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Сообщение пустое или слишком длинное.");
		}
		return false;
	}
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	ChatMessage message;
	message.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	message.serviceId = QString::fromLatin1(kGuestChatService);
	message.author = d->localSubject();
	message.authorName = d->users && d->users->identityCard()
		? d->users->identityCard()->displayName : QString();
	message.text = body;
	message.timestampMs = QDateTime::currentMSecsSinceEpoch();
	return d->network->send(peer, kControlChannel,
		ChatMessages::encode(message), error);
}

bool CollabHostService::sendReplicaOperation(const PeerId& peer,
	const ReplicaOp& op, QString* error) {
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	QJsonObject object = op.toJson();
	object.insert(QStringLiteral("v"), 1);
	QString serviceId;
	if (op.streamId.startsWith(QStringLiteral("board:"))) {
		serviceId = op.streamId.mid(QStringLiteral("board:").size());
	}
	QJsonObject envelope;
	envelope.insert(QStringLiteral("v"), 1);
envelope.insert(QStringLiteral("type"), QStringLiteral("replica-op"));
	envelope.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(d->currentServiceEpoch(serviceId))));
	envelope.insert(QStringLiteral("op"), object);
	d->recordDebugEvent(peer, QJsonDocument(envelope).toJson(
		QJsonDocument::Compact), QStringLiteral("out"), serviceId);
	return d->network->send(peer, kControlChannel,
		QJsonDocument(envelope).toJson(QJsonDocument::Compact), error);
}

void CollabHostService::relayBoardReplicaOperation(const QString& serviceId,
	const QString& documentId, const ReplicaOp& op, const PeerId& exclude) {
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime || !runtime->hosting) {
		return;
	}
	const QString docId = documentId.isEmpty()
		? d->primaryDocumentId(serviceId) : documentId;
	for (const auto& peer : runtime->peers) {
		if (peer == exclude || !d->canPeerView(peer, serviceId, docId)) {
			continue;
		}
		const ReplicaOp projected = d->projectReplicaOpForPeer(peer, serviceId,
			docId, op);
		sendReplicaOperation(peer, projected, nullptr);
	}
}

bool CollabHostService::refreshPeerBoardView(const PeerId& peer,
	const QString& serviceId, const QString& documentId) {
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime || !runtime->hosting
		|| !d->canPeerView(peer, serviceId, documentId)) {
		return false;
	}
	d->sendBoardState(peer, serviceId, documentId);
	return true;
}

bool CollabHostService::broadcastReplicaOperation(const QString& serviceId,
	const ReplicaOp& op, const PeerId& exclude, QString* error) {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		if (error) {
			*error = QStringLiteral("Сервис не найден.");
		}
		return false;
	}
	bool sent = false;
	if (!runtime->hosting && !runtime->hostPeer.isEmpty()) {
		return sendReplicaOperation(runtime->hostPeer, op, error);
	}
	if (runtime->peers.isEmpty()) {
		return true;
	}
	for (const auto& peer : runtime->peers) {
		if (peer == exclude) {
			continue;
		}
		if (sendReplicaOperation(peer, op, error)) {
			sent = true;
		}
	}
	return sent;
}

bool CollabHostService::sendReplicaSyncResponse(const PeerId& peer,
	const ReplicaSyncResponse& response, QString* error) {
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	QJsonObject object = response.toJson();
	object.insert(QStringLiteral("v"), 1);
	object.insert(QStringLiteral("type"), QStringLiteral("replica-sync-response"));
	return d->network->send(peer, kControlChannel,
		QJsonDocument(object).toJson(QJsonDocument::Compact), error);
}

bool CollabHostService::sendReplicaSyncRequest(const PeerId& peer,
	const ReplicaSyncRequest& request, QString* error) {
	if (!d->network || !d->network->isRunning()) {
		if (error) {
			*error = QStringLiteral("Сетевой режим выключен.");
		}
		return false;
	}
	QJsonObject object = request.toJson();
	object.insert(QStringLiteral("v"), 1);
	object.insert(QStringLiteral("type"), QStringLiteral("replica-sync-request"));
	return d->network->send(peer, kControlChannel,
		QJsonDocument(object).toJson(QJsonDocument::Compact), error);
}

bool CollabHostService::hasLocalServices() const {
	return !d->localCatalog.services().isEmpty();
}

QString CollabHostService::serverName() const {
	if (d->network && d->network->globalContext()) {
		const QString configured = d->network->globalContext()->variable(
			QStringLiteral("collab.server.name")).toString().trimmed();
		if (!configured.isEmpty()) {
			return configured;
		}
	}
	const QString own = d->localSubject();
	return own.isEmpty() ? QStringLiteral("Сервер") : own;
}

void CollabHostService::setServerName(const QString& name) {
	if (!d->network || !d->network->globalContext()) {
		return;
	}
	const QString value = name.trimmed();
	d->network->globalContext()->setVariable(
		QStringLiteral("collab.server.name"), value);
	rebuildAdvertisedCatalog();
	emit servicesChanged();
}

QString CollabHostService::chatDatabasePath(const QString& chatId) const {
	if (const auto descriptor = d->localCatalog.service(chatId)) {
		if (descriptor->document.storageKind == QStringLiteral("file")
			&& !descriptor->document.storageRef.isEmpty()) {
			return QFileInfo(descriptor->document.storageRef).absoluteFilePath();
		}
	}
	QString base;
	if (d->network && d->network->globalContext()) {
		auto* controller = d->network->globalContext()->commandController();
		if (controller && controller->resources()) {
			const auto directory = controller->resources()->Directories.get(
				QStringLiteral("path.databases"));
			if (directory) {
				base = directory->absolutePath();
			}
		}
	}
	if (base.isEmpty()) {
		base = QDir(QStandardPaths::writableLocation(
			QStandardPaths::AppLocalDataLocation)).filePath(
				QStringLiteral("data"));
	}
	QDir directory(QDir(base).filePath(QStringLiteral("chats")));
	if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
		return {};
	}
	QString name = chatId;
	name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")),
		QStringLiteral("_"));
	if (name.isEmpty()) {
		name = QStringLiteral("chat");
	}
	return directory.filePath(name + QStringLiteral(".db"));
}

QVector<ChatMessage> CollabHostService::chatHistory(const QString& serviceId,
	int limit) const {
	if (auto* journal = d->chatJournalFor(serviceId)) {
		const auto journalHistory = journal->history(limit);
		if (!journalHistory.isEmpty()) {
			return journalHistory;
		}
	}
	return {};
}

QVector<ChatMessage> CollabHostService::localChatHistory(const QString& chatId,
	int limit) const {
	if (auto* journal = d->chatJournalFor(chatId)) {
		const auto journalHistory = journal->history(limit);
		if (!journalHistory.isEmpty()) {
			return journalHistory;
		}
	}
	return {};
}

bool CollabHostService::appendLocalChat(const QString& chatId,
	const QString& text, QString* error) {
	const QString body = text.trimmed();
	if (body.isEmpty() || body.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Сообщение чата пустое или слишком длинное.");
		}
		return false;
	}
	ChatMessage message;
	message.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	message.serviceId = chatId;
	message.storageId = chatId;
	message.author = d->localSubject();
	message.authorName = d->users && d->users->identityCard()
		? d->users->identityCard()->displayName : QString();
	message.text = body;
	message.timestampMs = QDateTime::currentMSecsSinceEpoch();
	message.color = d->participantColor(message.author);
	const QJsonArray attachments = d->messageAttachments(body);
	if (!attachments.isEmpty()) {
		message.attachments = attachments;
		message.kind = isStickerOnlyText(body)
			? QStringLiteral("sticker") : QStringLiteral("media");
	}
	if (auto* journal = d->chatJournalFor(chatId)) {
		if (!journal->append(message, error)) {
			return false;
		}
	}
	emit chatMessageReceived(chatId, message);
	return true;
}

bool CollabHostService::editChatMessage(const QString& roomId,
	const QString& messageId, const QString& text, QString* error) {
	if (roomId.isEmpty() || messageId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Сообщение не задано.");
		}
		return false;
	}
	const QString body = text.trimmed();
	if (body.isEmpty() || body.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Сообщение чата пустое или слишком длинное.");
		}
		return false;
	}
	auto* journal = d->chatJournalFor(roomId);
	const auto existing = journal ? journal->message(messageId) : std::nullopt;
	if (!existing || existing->deleted) {
		if (error) {
			*error = QStringLiteral("Сообщение не найдено или уже удалено.");
		}
		return false;
	}
	if (existing->author != d->localSubject() || d->localSubject().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нельзя редактировать чужое сообщение.");
		}
		return false;
	}

	ChatMessage updated = *existing;
	updated.text = body;
	updated.attachments = d->messageAttachments(body);
	updated.kind = updated.attachments.isEmpty() ? QStringLiteral("text")
		: (isStickerOnlyText(body) ? QStringLiteral("sticker")
			: QStringLiteral("media"));
	updated.deleted = false;
	updated.version = existing->version + 1;
	updated.fromAuthor = false;
	updated.sync = false;

	const auto runtime = d->runtimeFor(roomId);
	if (!runtime) {
		if (!journal->edit(updated, error)) {
			return false;
		}
		emit chatMessageReceived(roomId, *journal->message(messageId));
		return true;
	}
	if (d->isLocalActiveLeader(roomId)) {
		if (!journal->edit(updated, error)) {
			return false;
		}
		ChatMessage wire = *journal->message(messageId);
		wire.fromAuthor = true;
		wire.sync = false;
		for (const auto& peer : runtime->peers) {
			d->sendToChannel(peer, kControlChannel, ChatMessages::encodeUpdate(wire));
		}
		emit chatMessageReceived(roomId, *journal->message(messageId));
		return true;
	}

	if (!d->network || runtime->hostPeer.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нет соединения с ведущим для правки сообщения.");
		}
		return false;
	}
	return d->network->send(runtime->hostPeer, kControlChannel,
		ChatMessages::encodeUpdate(updated), error);
}

bool CollabHostService::deleteChatMessage(const QString& roomId,
	const QString& messageId, QString* error) {
	if (roomId.isEmpty() || messageId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Сообщение не задано.");
		}
		return false;
	}
	auto* journal = d->chatJournalFor(roomId);
	const auto existing = journal ? journal->message(messageId) : std::nullopt;
	if (!existing || existing->deleted) {
		if (error) {
			*error = QStringLiteral("Сообщение не найдено или уже удалено.");
		}
		return false;
	}
	if (existing->author != d->localSubject() || d->localSubject().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нельзя удалить чужое сообщение.");
		}
		return false;
	}

	ChatMessage updated = *existing;
	updated.deleted = true;
	updated.text.clear();
	updated.attachments = QJsonArray();
	updated.kind = QStringLiteral("text");
	updated.version = existing->version + 1;
	updated.fromAuthor = false;
	updated.sync = false;

	const auto runtime = d->runtimeFor(roomId);
	if (!runtime) {
		if (!journal->remove(messageId, error)) {
			return false;
		}
		emit chatMessageRemoved(roomId, messageId);
		return true;
	}
	if (d->isLocalActiveLeader(roomId)) {
		if (!journal->remove(messageId, error)) {
			return false;
		}
		ChatMessage wire = updated;
		wire.fromAuthor = true;
		wire.sync = false;
		for (const auto& peer : runtime->peers) {
			d->sendToChannel(peer, kControlChannel, ChatMessages::encodeUpdate(wire));
		}
		emit chatMessageRemoved(roomId, messageId);
		return true;
	}

	if (!d->network || runtime->hostPeer.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нет соединения с ведущим для удаления сообщения.");
		}
		return false;
	}
	return d->network->send(runtime->hostPeer, kControlChannel,
		ChatMessages::encodeUpdate(updated), error);
}

CollabMediaStore* CollabHostService::mediaStore() const {
	return d->ensureMediaStore();
}

void CollabHostService::setMediaStore(CollabMediaStore* store) {
	d->mediaStore = store;
	d->attachMediaStoreSignals(store);
}

void CollabHostService::setStickerPackService(StickerPackService* service) {
	d->stickerPacks = service;
}

bool CollabHostService::sendMediaToPeer(const PeerId& peer, const QString& hash,
	QString* error) {
	const QString key = hash.toLower();
	if (!CollabMediaStore::isHexHash(key)) {
		if (error) {
			*error = QStringLiteral("Некорректный хеш медиа.");
		}
		return false;
	}
	return d->pushMediaToPeer(peer, key, error);
}

bool CollabHostService::requestMedia(const QString& hash,
	const QString& serviceId, QString* error) {
	const QString key = hash.toLower();
	if (!CollabMediaStore::isHexHash(key)) {
		if (error) {
			*error = QStringLiteral("Некорректный хеш медиа.");
		}
		return false;
	}
	auto* store = d->ensureMediaStore();
	if (store && store->has(key)) {
		d->missingChatMedia.remove(key);
		d->missingChatMediaSince.remove(key);
		return true;
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto last = d->lastMediaRequests.constFind(key);
	if (last != d->lastMediaRequests.constEnd()
		&& last.value() + kMediaRequestThrottleMs > now) {
		return true;
	}
	d->lastMediaRequests.insert(key, now);

	QVector<PeerId> targets;
	QSet<PeerId> seen;
	if (!serviceId.isEmpty()) {
		if (auto* runtime = d->runtimeFor(serviceId)) {
			if (!runtime->hosting && !runtime->hostPeer.isEmpty()
				&& !seen.contains(runtime->hostPeer)) {
				seen.insert(runtime->hostPeer);
				targets.append(runtime->hostPeer);
			}
			for (const auto& peer : runtime->peers) {
				if (!seen.contains(peer)) {
					seen.insert(peer);
					targets.append(peer);
				}
			}
		}
	}
	if (targets.isEmpty() && d->network) {
		for (const auto& session : d->network->peers()) {
			if (!seen.contains(session.id)) {
				seen.insert(session.id);
				targets.append(session.id);
			}
		}
	}
	if (targets.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Нет пиров для запроса медиа.");
		}
		return false;
	}

	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("media-request"));
	request.insert(QStringLiteral("hash"), key);
	int sent = 0;
	for (const auto& peer : targets) {
		if (d->sendMediaEnvelope(peer, request)) {
			sent++;
		}
	}
	if (sent == 0 && error) {
		*error = QStringLiteral("Не удалось отправить запрос медиа.");
	}
	if (sent > 0) {
		if (!d->missingChatMedia.contains(key)) {
			d->missingChatMediaSince.insert(key, now);
		}
		d->missingChatMedia.insert(key, serviceId);
	}
	return sent > 0;
}

bool CollabHostService::canEditAllRules(const QString& serviceId,
	const QString& subject) const {
	return roleCanEditAllRules(serviceRole(serviceId, subject));
}

bool CollabHostService::canModerate(const QString& serviceId,
	const QString& subject) const {
	return roleCanModerate(serviceRole(serviceId, subject));
}

bool CollabHostService::sendPresence(const QString& serviceId,
	const QString& documentId, const CollabPresence& presence, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	if (!d->network || !d->network->isRunning()) {
		return fail(QStringLiteral("Сетевой режим выключен."));
	}
	if (!d->canLocalView(serviceId, documentId)) {
		return fail(QStringLiteral("Нет права на просмотр."));
	}
	const QString key = Private::presenceKey(serviceId, documentId);
	CollabPresence wire = presence;
	wire.doc = documentId;
	wire.name.clear();
	wire.color.clear();
	wire.peerId = QString::fromLatin1(normalizePeerId(d->network->localPeerId()));
	wire.visible = presence.visible
		&& d->optionBool(SystemOptions::kCollabPresenceShow, true);
	wire.seq = ++d->localPresenceSeq[key];
	d->presences[key].insert(normalizePeerId(d->network->localPeerId()),
		Private::PresenceEntry{ wire, QDateTime::currentMSecsSinceEpoch() });
	emit presenceChanged(serviceId, documentId);

	if (d->isLocalActiveLeader(serviceId)) {
		d->relayPresence(serviceId, documentId, wire, d->network->localPeerId());
	}
	else if (d->isLocalFanoutTreeActive(serviceId)) {
		auto& st = d->fanoutStates[serviceId];
		const QString parentHex = st.router.localParent();
		PeerId targetPeer = runtime->hostPeer;
		if (!parentHex.isEmpty() && parentHex != d->selfPeerKey()) {
			const PeerId parentBytes = normalizePeerId(parentHex.toLatin1());
			if (d->sessionConnected(parentBytes)) {
				targetPeer = parentBytes;
			}
		}
		const QByteArray origin = normalizePeerId(d->network->localPeerId());
		const QByteArray sealed = d->network->sealGroupForOrigin(
			kCollabPresenceChannel, origin,
			CollabMessages::encodePresence(wire, serviceId, documentId));
		const QByteArray frame = FanoutFrameCodec::encode(serviceId, origin,
			wire.seq, false, 0, sealed);
		if (!sealed.isEmpty() && !frame.isEmpty() && !targetPeer.isEmpty()) {
			st.router.acceptFrame(origin, kCollabPresenceChannel, wire.seq,
				d->authorityNowMs(), true);
			d->network->send(targetPeer, kCollabPresenceChannel, frame, nullptr);
		}
	}
	else if (!runtime->hostPeer.isEmpty()) {
		d->sendToChannel(runtime->hostPeer, kCollabPresenceChannel,
			CollabMessages::encodePresence(wire, serviceId, documentId));
	}
	d->metricCounter("redcomplex.collab.presence.messages");
	return true;
}

QVector<CollabPresence> CollabHostService::presence(const QString& serviceId,
	const QString& documentId) const {
	QVector<CollabPresence> result;
	const auto entries = d->presences.constFind(
		Private::presenceKey(serviceId, documentId));
	if (entries == d->presences.constEnd()) {
		return result;
	}
	for (const auto& entry : entries.value()) {
		result.append(entry.presence);
	}
	return result;
}

bool CollabHostService::isPeerObserver(const QString& serviceId,
	const PeerId& peer) const {
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return false;
	}
	const QString documentId = descriptor->document.id;
	return !d->canPeerEdit(peer, serviceId, documentId);
}

QString CollabHostService::localPresencePeerId() const {
	return QString::fromLatin1(normalizePeerId(
		d->network ? d->network->localPeerId() : QByteArray()));
}

bool CollabHostService::acquireLock(const QString& serviceId,
	const QString& documentId, const QString& itemId, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	if (!d->network || !d->network->isRunning()) {
		return fail(QStringLiteral("Сетевой режим выключен."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	const QString key = Private::lockItemKey(documentId, itemId);
	const QString sequenceKey = serviceId + QLatin1Char('\n') + key;
	const quint64 seq = ++d->localLockSeq[sequenceKey];
	if (!runtime->hosting) {
		if (runtime->hostPeer.isEmpty()) {
			return fail(QStringLiteral("Сервис не подключён к хозяину."));
		}
		d->sendToChannel(runtime->hostPeer, kCollabDocumentChannel,
			LockMessages::encodeRequest(serviceId, documentId, itemId, seq));
		return true;
	}

	const QString holder = d->localHolder();
	const auto outcome = d->lockRegistry.acquire(serviceId, key, holder, seq,
		QDateTime::currentMSecsSinceEpoch());
	if (outcome.status != LockStatus::Granted) {
		const QString holderName = outcome.lease.holder.isEmpty()
			? QString() : lockHolderName(outcome.lease);
		emit lockDenied(serviceId, documentId, itemId, outcome.lease.holder,
			outcome.remainingMs, QStringLiteral("Объект уже редактируется."));
		return fail(QStringLiteral("Объект редактирует %1 (осталось %2 мс).")
			.arg(holderName.isEmpty() ? QStringLiteral("другой участник") : holderName)
			.arg(outcome.remainingMs));
	}
	d->sendLockToPeers(serviceId, LockMessages::encodeGranted(serviceId,
		documentId, itemId, holder, outcome.lease.seq, outcome.remainingMs));
	emit locksChanged(serviceId, documentId);
	return true;
}

bool CollabHostService::releaseLock(const QString& serviceId,
	const QString& documentId, const QString& itemId, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	const QString key = Private::lockItemKey(documentId, itemId);
	const QString holder = d->localHolder();
	if (!runtime->hosting) {
		if (runtime->hostPeer.isEmpty()) {
			return fail(QStringLiteral("Сервис не подключён к хозяину."));
		}
		d->sendToChannel(runtime->hostPeer, kCollabDocumentChannel,
			LockMessages::encodeReleased(serviceId, documentId, itemId, holder));
		return true;
	}
	const auto outcome = d->lockRegistry.release(serviceId, key, holder);
	if (outcome.status != LockStatus::Released) {
		return fail(QStringLiteral("Блокировка не принадлежит этому узлу."));
	}
	d->sendLockToPeers(serviceId, LockMessages::encodeReleased(serviceId,
		documentId, itemId, holder));
	emit locksChanged(serviceId, documentId);
	return true;
}

bool CollabHostService::stealLock(const QString& serviceId,
	const QString& documentId, const QString& itemId, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	if (!d->network || !d->network->isRunning()) {
		return fail(QStringLiteral("Сетевой режим выключен."));
	}
	if (!can(serviceId, QStringLiteral("board.lock.steal"))) {
		return fail(QStringLiteral("Нет права на отбор блокировки."));
	}
	const QString key = Private::lockItemKey(documentId, itemId);
	const QString sequenceKey = serviceId + QLatin1Char('\n') + key;
	const quint64 seq = ++d->localLockSeq[sequenceKey];
	if (!runtime->hosting) {
		if (runtime->hostPeer.isEmpty()) {
			return fail(QStringLiteral("Сервис не подключён к хозяину."));
		}
		d->sendToChannel(runtime->hostPeer, kCollabDocumentChannel,
			LockMessages::encodeSteal(serviceId, documentId, itemId, seq));
		return true;
	}
	const QString holder = d->localHolder();
	const auto outcome = d->lockRegistry.steal(serviceId, key, holder, seq,
		QDateTime::currentMSecsSinceEpoch());
	if (!outcome.previousHolder.isEmpty() && outcome.previousHolder != holder) {
		d->sendLockToPeers(serviceId, LockMessages::encodeReleased(serviceId,
			documentId, itemId, outcome.previousHolder));
	}
	d->sendLockToPeers(serviceId, LockMessages::encodeGranted(serviceId,
		documentId, itemId, holder, outcome.lease.seq, outcome.remainingMs));
	emit locksChanged(serviceId, documentId);
	return true;
}

std::optional<LockLease> CollabHostService::lock(const QString& serviceId,
	const QString& documentId, const QString& itemId) const {
	return d->lockRegistry.lease(serviceId, Private::lockItemKey(documentId, itemId),
		QDateTime::currentMSecsSinceEpoch());
}

QVector<LockLease> CollabHostService::locks() const {
	return d->lockRegistry.leases(QDateTime::currentMSecsSinceEpoch());
}

bool CollabHostService::isLockHeldByOther(const QString& serviceId,
	const QString& documentId, const QString& itemId) const {
	const auto lease = lock(serviceId, documentId, itemId);
	return lease && lease->holder != d->localHolder();
}

void CollabHostService::clearLocks(const QString& serviceId) {
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto leases = d->lockRegistry.leases(now);
	d->lockRegistry.clear(serviceId);
	for (const auto& lease : leases) {
		if (!serviceId.isEmpty() && lease.service != serviceId) {
			continue;
		}
		const QString documentId = Private::lockDocument(lease.item);
		const QString itemId = Private::lockItem(lease.item);
		const auto* runtime = d->runtimeFor(lease.service);
		if (runtime && runtime->hosting) {
			d->sendLockToPeers(lease.service, LockMessages::encodeReleased(
				lease.service, documentId, itemId, lease.holder));
		}
		emit locksChanged(lease.service, documentId);
	}
}

QString CollabHostService::lockHolderName(const LockLease& lease) const {
	if (lease.holder == d->localHolder() && d->users
		&& !d->users->currentDisplayName().isEmpty()) {
		return d->users->currentDisplayName();
	}
	const PeerId peerId = QByteArray::fromHex(lease.holder.toLatin1());
	const QString subject = subjectForPeer(peerId);
	if (d->names) {
		return d->names->displayName(subject);
	}
	return QStringLiteral("Участник %1").arg(lease.holder.left(4));
}

QString CollabHostService::localSubject() const {
	return d->localSubject();
}

std::optional<AuthorityState> CollabHostService::authority(
	const QString& serviceId) const {
	auto existing = d->authorityStates.constFind(serviceId);
	if (existing != d->authorityStates.constEnd()) {
		AuthorityState state = existing.value();
		if (const auto local = d->localCatalog.service(serviceId)) {
			state.setOwner(d->authorityOwner(*local));
			state.setSuccessors(local->authority.successors);
			if (!local->enabled && state.status() == AuthorityStatus::Running) {
				state.setStatus(AuthorityStatus::Standby);
			}
		}
		return state;
	}
	if (const auto local = d->localCatalog.service(serviceId)) {
		AuthorityState state(d->authorityTimings);
		state.setService(serviceId);
		state.setOwner(d->authorityOwner(*local));
		state.setSuccessors(local->authority.successors);
		const auto* runtime = d->runtimeFor(serviceId);
		const bool leaderHere = runtime && runtime->isLeader;
		state.setLeader(leaderHere ? d->selfPeerKey() : local->authority.leader,
			local->authority.epoch);
		state.setStatus(leaderHere && local->enabled
			? AuthorityStatus::Running : AuthorityStatus::Standby);
		d->authorityStates.insert(serviceId, state);
		return state;
	}
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return std::nullopt;
	}
	AuthorityState state(d->authorityTimings);
	state.setService(serviceId);
	if (const auto desc = d->knownServiceDescriptor(serviceId)) {
		state.setOwner(d->authorityOwner(*desc));
		state.setSuccessors(desc->authority.successors);
		state.setLeader(desc->authority.leader.isEmpty()
			? QString::fromLatin1(normalizePeerId(runtime->hostPeer)) : desc->authority.leader,
			desc->authority.epoch);
	}
	else {
		state.setLeader(QString::fromLatin1(normalizePeerId(runtime->hostPeer)), 0);
	}
	state.setStatus(AuthorityStatus::Running);
	d->authorityStates.insert(serviceId, state);
	return state;
}

void CollabHostService::setAuthorityTimings(const AuthorityTimings& timings) {
	d->authorityTimings = timings;
	for (auto it = d->authorityStates.begin(); it != d->authorityStates.end(); ++it) {
		it.value().setTimings(timings);
	}
	for (auto it = d->authorityTerms.begin(); it != d->authorityTerms.end(); ++it) {
		it.value().campaign.setTimings(timings);
	}
	if (d->heartbeatTimerPtr) {
		d->heartbeatTimerPtr->setInterval(qMax(100, static_cast<int>(timings.heartbeatIntervalMs)));
	}
}

AuthorityTimings CollabHostService::authorityTimings() const {
	return d->authorityTimings;
}

bool CollabHostService::isServiceWritable(const QString& serviceId) const {
	return d->isServiceWritable(serviceId);
}

bool CollabHostService::addSuccessor(const QString& serviceId,
	const QString& subject, int priority, QString* error) {
	return addSuccessor(serviceId, subject, priority, QStringLiteral("hot"), error);
}

bool CollabHostService::addSuccessor(const QString& serviceId,
	const QString& subject, int priority, const QString& mode, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		return fail(QStringLiteral("Сервис %1 не найден.").arg(serviceId));
	}
	const QString trimmed = subject.trimmed();
	if (trimmed.isEmpty()) {
		return fail(QStringLiteral("Не задан заместитель."));
	}
	QString normalizedMode = mode.trimmed().toLower();
	if (normalizedMode.isEmpty()) {
		normalizedMode = QStringLiteral("hot");
	}
	if (normalizedMode != QLatin1String("hot") && normalizedMode != QLatin1String("cold")) {
		return fail(QStringLiteral("Режим заместителя должен быть hot или cold."));
	}
	ServiceDescriptor updated = *descriptor;
	if (updated.authority.deputies.isEmpty() && !updated.authority.successors.isEmpty()) {
		updated.authority.syncDeputiesFromSuccessors();
	}
	QVector<ServiceSuccessor> deputies;
	for (const auto& deputy : updated.authority.deputies) {
		if (!AuthorityIds::sameSuccessorSubject(deputy.subject, trimmed)) {
			deputies.append(deputy);
		}
	}
	const int insertAt = qBound(0, priority, deputies.size());
	deputies.insert(insertAt, { trimmed, normalizedMode, insertAt, false });
	updated.authority.deputies = deputies;
	updated.authority.syncSuccessorsFromDeputies();
	if (!updateService(updated, error)) {
		return false;
	}
	const auto state = d->authorityStates.find(serviceId);
	if (state != d->authorityStates.end()) {
		state.value().setSuccessors(updated.authority.successors);
	}
	if (d->isLocalActiveLeader(serviceId)) {
		const PeerId targetPeer = d->resolveSuccessorPeer(serviceId, trimmed);
		if (!targetPeer.isEmpty()) {
			d->sendToChannel(targetPeer, kControlChannel, AuthorityMessages::encodeStandbyOffer(
				serviceId, normalizedMode, updated.authority.epoch));
		}
	}
	emit authorityChanged(serviceId);
	return true;
}

bool CollabHostService::removeSuccessor(const QString& serviceId,
	const QString& subject, QString* error) {
	const auto descriptor = d->localCatalog.service(serviceId);
	if (!descriptor) {
		if (error) {
			*error = QStringLiteral("Сервис не найден.");
		}
		return false;
	}
	ServiceDescriptor updated = *descriptor;
	if (updated.authority.deputies.isEmpty() && !updated.authority.successors.isEmpty()) {
		updated.authority.syncDeputiesFromSuccessors();
	}
	QVector<ServiceSuccessor> deputies;
	for (const auto& deputy : updated.authority.deputies) {
		if (!AuthorityIds::sameSuccessorSubject(deputy.subject, subject)) {
			deputies.append(deputy);
		}
	}
	updated.authority.deputies = deputies;
	updated.authority.syncSuccessorsFromDeputies();
	if (!updateService(updated, error)) {
		return false;
	}
	emit authorityChanged(serviceId);
	return true;
}

bool CollabHostService::promoteStandby(const QString& serviceId, QString* error,
	bool force) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	if (runtime->hosting && runtime->isLeader) {
		return fail(QStringLiteral("Сервис уже ведётся этим узлом."));
	}
	const auto standby = d->standbyDescriptors.constFind(serviceId);
	if (standby == d->standbyDescriptors.constEnd()) {
		return fail(QStringLiteral("Нет согласованной резервной копии сервиса."));
	}
	const auto state = authority(serviceId);
	const bool leaderUnreachable = runtime->hostPeer.isEmpty()
		|| !d->sessionConnected(runtime->hostPeer)
		|| !state.has_value() || state->status() != AuthorityStatus::Running
		|| (state.has_value() && state->failed(d->authorityNowMs()));
	if (!force && !leaderUnreachable) {
		return fail(QStringLiteral("Текущий ведущий доступен — ручной promote запрещён (нужен force=true)."));
	}
	QString mode = d->acceptedStandbyModes.value(serviceId, QStringLiteral("hot"));
	StandbySnapshotRecord storedSnapshot;
	const bool hasStored = d->storage
		&& d->storage->loadStandbySnapshot(serviceId, &storedSnapshot, nullptr)
		&& !storedSnapshot.state.isEmpty();
	const bool coldWithoutSnapshot = mode == QLatin1String("cold") && !hasStored;
	const bool useStoredSnapshot = hasStored
		&& (mode == QLatin1String("cold") || runtime->documents.isEmpty());
	const quint64 voterMax = d->termState(serviceId).voter.snapshot().maxSeenEpoch;
	const quint64 baseEpoch = state.has_value()
		? qMax(qMax(state->epoch(), standby->authority.epoch), voterMax)
		: qMax(standby->authority.epoch, voterMax);
	const quint64 newEpoch = qMax<quint64>(1, baseEpoch) + 1;
	return d->promoteLocalToLeader(serviceId, newEpoch, QStringLiteral("timeout"),
		useStoredSnapshot, coldWithoutSnapshot, error);
}

bool CollabHostService::transferAuthority(const QString& serviceId,
	const QString& target, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	PeerId targetPeer;
	QString resolveError;
	if (!d->resolveTargetPeer(serviceId, target, &targetPeer, &resolveError)) {
		return fail(resolveError);
	}
	if (!d->sessionConnected(targetPeer)) {
		return fail(QStringLiteral("Целевой узел передачи сейчас не подключён."));
	}
	const auto desc = d->knownServiceDescriptor(serviceId);
	if (!desc) {
		return fail(QStringLiteral("Дескриптор сервиса не найден."));
	}
	QString mode;
	const QString targetKeyStr = QString::fromLatin1(normalizePeerId(targetPeer));
	bool successorTarget = d->isSuccessorSubject(*desc,
		QStringLiteral("peer:") + targetKeyStr, &mode);
	if (const auto card = d->sessionCardFor(targetPeer)) {
		if (!card->userHash.isEmpty()
			&& d->isSuccessorSubject(*desc, QStringLiteral("user:") + card->userHash)) {
			successorTarget = true;
		}
	}
	if (!successorTarget) {
		return fail(QStringLiteral("Цель transfer не входит в список заместителей сервиса."));
	}
	if (d->isLocalActiveLeader(serviceId)) {
		if (!d->startTwoPhaseTransfer(serviceId, targetPeer,
			QStringLiteral("transfer"), &resolveError)) {
			return fail(resolveError);
		}
		return true;
	}
	const QString owner = desc->authority.owner.isEmpty() ? desc->owner : desc->authority.owner;
	const bool localIsOwner = (d->localSubject() == owner)
		|| (!d->selfUserHash().isEmpty()
			&& d->selfUserHash().compare(AuthorityIds::userHashFromSubject(owner),
				Qt::CaseInsensitive) == 0);
	if (!localIsOwner) {
		return fail(QStringLiteral("Передать полномочия может владелец или текущий ведущий."));
	}
	const auto* runtime = d->runtimeFor(serviceId);
	const PeerId leaderPeer = runtime ? runtime->hostPeer : PeerId();
	if (leaderPeer.isEmpty()) {
		return fail(QStringLiteral("Текущий ведущий не найден."));
	}
	AuthorityMessage request;
	request.type = QStringLiteral("authority-transfer");
	request.service = serviceId;
	request.target = targetKeyStr;
	request.epoch = d->currentServiceEpoch(serviceId);
	request.phase = QStringLiteral("request");
	request.accepted = true;
	request.owner = d->selfUserHash();
	d->sendSignedAuthority(leaderPeer, request);
	return true;
}

bool CollabHostService::requestHandback(const QString& serviceId, QString* error) {
	const auto* runtime = d->runtimeFor(serviceId);
	PeerId leaderPeer = runtime ? runtime->hostPeer : PeerId();
	if (leaderPeer.isEmpty() && d->network) {
		const QString leaderStr = d->authorityStates.value(serviceId).leader();
		if (!leaderStr.isEmpty()) {
			leaderPeer = leaderStr.toLatin1();
		}
	}
	if (leaderPeer.isEmpty() || !d->sessionConnected(leaderPeer)) {
		if (error) {
			*error = QStringLiteral("Нет сессии с текущим ведущим для запроса возврата.");
		}
		return false;
	}
	AuthorityMessage request;
	request.type = QStringLiteral("authority-handback");
	request.service = serviceId;
	request.epoch = d->currentServiceEpoch(serviceId);
	request.phase = QStringLiteral("request");
	request.accepted = true;
	request.target = d->selfPeerKey();
	request.owner = d->selfUserHash();
	d->sendSignedAuthority(leaderPeer, request);
	return true;
}

bool CollabHostService::respondToHandback(const QString& serviceId, bool accept,
	QString* error) {
	if (!d->isLocalActiveLeader(serviceId)) {
		if (error) {
			*error = QStringLiteral("Этот узел сейчас не ведущий сервиса.");
		}
		return false;
	}
	if (!d->pendingHandbacks.contains(serviceId)) {
		if (error) {
			*error = QStringLiteral("Нет ожидающего запроса на возврат владельца.");
		}
		return false;
	}
	const auto offer = d->pendingHandbacks.take(serviceId);
	if (!accept) {
		AuthorityMessage decline;
		decline.type = QStringLiteral("authority-handback");
		decline.service = serviceId;
		decline.epoch = offer.epoch;
		decline.phase = QStringLiteral("response");
		decline.accepted = false;
		decline.reason = QStringLiteral("declined");
		d->sendSignedAuthority(offer.requesterPeer, decline);
		emit authorityChanged(serviceId);
		return true;
	}
	return d->startTwoPhaseTransfer(serviceId, offer.requesterPeer,
		QStringLiteral("handback"), error);
}

bool CollabHostService::respondToStandbyOffer(const QString& serviceId, bool accept,
	bool always, QString* error) {
	if (!d->pendingStandbyOffers.contains(serviceId)) {
		if (error) {
			*error = QStringLiteral("Нет ожидающего предложения заместителя.");
		}
		return false;
	}
	const auto offer = d->pendingStandbyOffers.value(serviceId);
	if (always && d->network && d->network->globalContext()) {
		d->network->globalContext()->setVariable(QStringLiteral("collab.autoStandby"),
			QStringLiteral("always"));
	}
	if (accept) {
		d->acceptStandbyOffer(serviceId, offer.hostPeer, offer.mode, true);
	}
	else {
		d->pendingStandbyOffers.remove(serviceId);
		d->sendToChannel(offer.hostPeer, kControlChannel,
			AuthorityMessages::encodeStandbyResponse(serviceId, offer.mode,
				offer.epoch, false, QStringLiteral("declined")));
		emit servicesChanged();
	}
	return true;
}

QVariantMap CollabHostService::pendingStandbyOffer(const QString& serviceId) const {
	QVariantMap map;
	if (!d->pendingStandbyOffers.contains(serviceId)) {
		return map;
	}
	const auto& offer = d->pendingStandbyOffers.value(serviceId);
	map.insert(QStringLiteral("hostPeer"), QString::fromLatin1(offer.hostPeer));
	map.insert(QStringLiteral("mode"), offer.mode);
	map.insert(QStringLiteral("epoch"), QVariant::fromValue<qint64>(offer.epoch));
	return map;
}

QVariantMap CollabHostService::pendingHandbackInfo(const QString& serviceId) const {
	QVariantMap map;
	if (!d->pendingHandbacks.contains(serviceId)) {
		return map;
	}
	const auto& offer = d->pendingHandbacks.value(serviceId);
	map.insert(QStringLiteral("requesterPeer"), QString::fromLatin1(offer.requesterPeer));
	map.insert(QStringLiteral("ownerUserHash"), offer.ownerUserHash);
	map.insert(QStringLiteral("epoch"), QVariant::fromValue<qint64>(offer.epoch));
	return map;
}

bool CollabHostService::hasStandbyCopy(const QString& serviceId) const {
	return d->standbyDescriptors.contains(serviceId);
}

AccessPolicy CollabHostService::standbyPolicy(const QString& serviceId) const {
	return d->standbyPolicies.value(serviceId);
}

bool CollabHostService::setBoardState(const QString& serviceId,
	const QString& documentId, const QJsonObject& state, QString* error) {
	d->lastError.clear();
	if (error) {
		error->clear();
	}
	auto fail = [this, error](const QString& message) {
		d->lastError = message;
		if (error) {
			*error = message;
		}
		return false;
	};
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return fail(QStringLiteral("Сервис не найден или не подключён."));
	}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		return fail(QStringLiteral("Документ сервиса не найден."));
	}
if (!d->isServiceWritable(serviceId)) {
	return fail(QStringLiteral("Сервис сейчас только для чтения: нет ведущего или идёт смена власти."));
}
if (!d->canLocalEdit(serviceId, documentId)) {
	return fail(QStringLiteral("Нет права на редактирование."));
}
	if (state.isEmpty()) {
		return fail(QStringLiteral("Пустое состояние доски."));
	}
	if (!runtime->hosting && runtime->hostPeer.isEmpty()) {
		return fail(QStringLiteral("Сервис не подключён к хозяину."));
	}
	auto* replica = document.value()->boardState.get();
	const quint64 revision = replica->revision() + 1;
	const QString author = d->localHolder();
	if (!replica->applyLocal(state, revision, author)) {
		return fail(QStringLiteral("Не удалось применить состояние доски."));
	}
QByteArray payload = BoardMessages::encodeState(serviceId, documentId,
	revision, author, state);
QJsonObject stateJson = QJsonDocument::fromJson(payload).object();
stateJson.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(d->currentServiceEpoch(serviceId))));
payload = QJsonDocument(stateJson).toJson(QJsonDocument::Compact);
	if (d->isLocalActiveLeader(serviceId)) {
		for (const auto& peer : runtime->peers) {
			if (d->canPeerView(peer, serviceId, documentId)) {
				d->sendBoardState(peer, serviceId, documentId);
			}
		}
	}
	else if (!runtime->hostPeer.isEmpty()) {
		d->sendToChannel(runtime->hostPeer, kCollabDocumentChannel, payload);
	}
	emit boardStateChanged(serviceId, documentId);
	return true;
}

bool CollabHostService::storeBoardSnapshot(const QString& serviceId,
	const QString& documentId, const QJsonObject& state, QString* error) {
	if (error) {
		error->clear();
	}
	auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		if (error) {
			*error = QStringLiteral("Сервис не найден.");
		}
		return false;
	}
	const auto document = runtime->documents.find(documentId);
	if (document == runtime->documents.end()) {
		if (error) {
			*error = QStringLiteral("Документ сервиса не найден.");
		}
		return false;
	}
	auto* replica = document.value()->boardState.get();
	const quint64 revision = replica->revision() + 1;
	if (!replica->applyLocal(state, revision, d->localHolder())) {
		if (error) {
			*error = QStringLiteral("Не удалось сохранить снимок доски.");
		}
		return false;
	}
	return true;
}

QJsonObject CollabHostService::boardState(const QString& serviceId,
	const QString& documentId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return {};
	}
	const auto document = runtime->documents.constFind(documentId);
	if (document == runtime->documents.constEnd()) {
		return {};
	}
	return document.value()->boardState->state();
}

quint64 CollabHostService::boardStateRevision(const QString& serviceId,
	const QString& documentId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return 0;
	}
	const auto document = runtime->documents.constFind(documentId);
	if (document == runtime->documents.constEnd()) {
		return 0;
	}
	return document.value()->boardState->revision();
}

quint64 CollabHostService::boardRevision(const QString& serviceId,
	const QString& documentId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return 0;
	}
	const auto document = runtime->documents.constFind(documentId);
	if (document == runtime->documents.constEnd()) {
		return 0;
	}
	return document.value()->boardState->revision();
}

std::optional<ServiceCatalog> CollabHostService::remoteCatalog(const PeerId& peer) const {
	const auto it = d->remoteCatalogs.constFind(peer);
	if (it == d->remoteCatalogs.constEnd()) {
		return std::nullopt;
	}
	return *it;
}

QVector<PeerId> CollabHostService::peersWithCatalog() const {
	QVector<PeerId> peers;
	for (auto it = d->remoteCatalogs.constBegin(); it != d->remoteCatalogs.constEnd(); ++it) {
		peers.append(it.key());
	}
	return peers;
}

void CollabHostService::requestCatalog(const PeerId& peer) {
	const auto cached = d->remoteCatalogs.constFind(peer);
	const quint64 knownRevision = cached == d->remoteCatalogs.constEnd()
		? 0 : cached->revision();
	sendToPeer(peer, CatalogMessages::encodeCatalogRequest(knownRevision));
}

void CollabHostService::onPeerConnected(const PeerSessionInfo& session) {
	d->refreshSessionCards();
	d->sessionCards.insert(session.id, session.identity);
	d->recordAudit(QString(), QStringLiteral("connection.open"),
		QString::fromLatin1(session.id),
		QStringLiteral("name=%1; userHash=%2; features=%3")
			.arg(session.displayName, session.identity.userHash,
				session.features.join(QLatin1Char(','))));
	if (!session.identity.userHash.isEmpty()) {
		d->peerUsers.insert(session.id, session.identity.userHash);
	}
	else {
		d->peerUsers.remove(session.id);
	}
	if (d->names) {
		d->names->registerPeer(session.id, session.identity.userHash,
			session.identity.displayName);
	}
	const QString peerSubject = subjectForPeer(session.id);
	const auto access = d->peerAccess.constFind(peerSubject);
	if (access != d->peerAccess.constEnd()) {
		if (access->decision == QStringLiteral("banned")) {
			if (d->network) {
				d->network->disconnectPeer(session.id,
					DisconnectReason::RemoteRequest);
			}
			d->recordAudit(QString(), QStringLiteral("connection.banned"),
				QString::fromLatin1(session.id), peerSubject);
			return;
		}
		if (access->decision == QStringLiteral("approved")) {
			d->lobbyApproved.insert(session.id);
			if (d->network) {
				QJsonObject approved;
				approved.insert(QStringLiteral("v"), 1);
				approved.insert(QStringLiteral("type"),
					QStringLiteral("lobby-approved"));
				d->network->send(session.id, kControlChannel,
					QJsonDocument(approved).toJson(QJsonDocument::Compact),
					nullptr);
			}
			d->recordAudit(QString(), QStringLiteral("connection.auto-approved"),
				QString::fromLatin1(session.id), peerSubject);
		}
	}
	// Гостевая комната — серверная: клиент без hosted-сервисов не должен
	// показывать у себя подключения и «принимать» их.
	if (!d->localCatalog.services().isEmpty()) {
		if (d->lobbyApproved.contains(session.id)) {
			requestCatalog(session.id);
			rebuildAdvertisedCatalog();
			return;
		}
		ServerGuest guest;
		guest.peer = session.id;
		guest.subject = subjectForPeer(session.id);
		guest.displayName = session.displayName.isEmpty()
			? guest.subject : session.displayName;
		guest.requestedAtMs = QDateTime::currentMSecsSinceEpoch();
		d->serverGuestList.insert(session.id, guest);
		emit serverGuestsChanged();
	}
	requestCatalog(session.id);
	for (const auto& runtime : d->runtimes) {
		if (runtime && !runtime->hosting && !d->isLocalActiveLeader(runtime->serviceId)) {
			d->sendFanoutCapability(runtime->serviceId, session.id);
		}
	}
	d->markFanoutDirty();
	if (!d->localCatalog.services().isEmpty()) {
		rebuildAdvertisedCatalog();
	}

	for (const auto& descriptor : d->localCatalog.services()) {
		if (!d->isLocalActiveLeader(descriptor.id)) {
			continue;
		}
		d->sendAuthorityHeartbeat(descriptor.id, session.id);
		AuthorityMessage changed;
		changed.type = QStringLiteral("authority-changed");
		changed.service = descriptor.id;
		changed.owner = d->authorityOwner(descriptor);
		changed.leader = d->selfPeerKey();
		changed.endpoint = d->localEndpointText();
		changed.epoch = qMax(descriptor.authority.epoch, d->currentServiceEpoch(descriptor.id));
		changed.revision = descriptor.revision;
		changed.reason = d->authorityStates.value(descriptor.id).reason();
		changed.termNonce = QUuid::createUuid().toString(QUuid::WithoutBraces).left(16);
		d->sendSignedAuthority(session.id, changed);
	}
	const QList<QString> rebindKeys = d->rebinds.keys();
	for (const QString& rebindService : rebindKeys) {
		if (d->rebinds.contains(rebindService)
			&& normalizePeerId(d->rebinds.value(rebindService).targetLeader) == normalizePeerId(session.id)) {
			d->driveRebind(rebindService);
		}
	}
}

void CollabHostService::onPeerDisconnected(const PeerId& peer, DisconnectReason reason) {
	d->recordAudit(QString(), QStringLiteral("connection.close"),
		QString::fromLatin1(peer),
		QStringLiteral("reason=%1 (%2)")
			.arg(static_cast<int>(reason))
			.arg(disconnectReasonName(reason)));
	d->removePeer(peer);
	d->handleFanoutPeerDisconnected(peer);
	d->removePeerPresence(peer);
	d->removeLocksForHolder(QString::fromLatin1(peer.toHex()));
	d->markAuthorityDegradedForPeer(peer);
	d->peerUsers.remove(peer);
	d->serverGuestList.remove(peer);
	d->lobbyApproved.remove(peer);
	emit serverGuestsChanged();
	if (d->remoteCatalogs.remove(peer) > 0) {
		emit remoteCatalogChanged(peer);
	}
	if (!d->localCatalog.services().isEmpty()) {
		rebuildAdvertisedCatalog();
	}
}

void CollabHostService::onMessageReceived(const PeerId& peer, ChannelId channel,
	const QByteArray& payload) {
	d->recordDebugEvent(peer, payload, QStringLiteral("in"));
	if (channel == kCollabDocumentChannel) {
		onServiceMessage(peer, payload);
		return;
	}
	if (channel == kCollabPresenceChannel) {
		if (FanoutFrameCodec::isFanoutFrame(payload)) {
			d->handleFanoutFrame(peer, payload);
		}
		else {
			onPresenceMessage(peer, payload);
		}
		return;
	}
	if (channel != kControlChannel && channel != kAssetsChannel) {
		return;
	}
	if (channel == kControlChannel) {
		const auto headerDoc = QJsonDocument::fromJson(payload);
		if (headerDoc.isObject()
			&& headerDoc.object().value(QStringLiteral("type")).toString()
				.startsWith(QLatin1String("fanout-"))) {
			const auto fanout = decodeFanoutMessage(payload);
			if (fanout) {
				d->handleFanoutMessage(peer, *fanout);
			}
			return;
		}
	}
	QString error;
	const auto message = CollabMessages::decode(payload, &error);
	if (!message) {
		return;
	}
	if (message->type == QStringLiteral("media-request")
		|| message->type == QStringLiteral("media-chunk")) {
		d->handleMediaMessage(peer, message->type, message->body);
		return;
	}
	if (message->type == QStringLiteral("service-leave")) {
		const QString serviceId = message->body.value(
			QStringLiteral("service")).toString();
		if (auto* runtime = d->runtimeFor(serviceId);
			runtime && runtime->hosting) {
			runtime->peers.remove(peer);
			d->markFanoutDirty(serviceId);
			rebuildAdvertisedCatalog();
			emit serverGuestsChanged();
		}
		return;
	}

	if (message->type == QStringLiteral("access-effective")
		|| message->type == QStringLiteral("access-updated")) {
		QString serviceId;
		const auto rights = message->type == QStringLiteral("access-effective")
			? AccessMessages::decodeAccessEffective(message->body, &serviceId, &error)
			: AccessMessages::decodeAccessUpdated(message->body, &serviceId, &error);
		if (!rights) {
			qWarning() << "CollabHostService: bad access message from" << peer << error;
			return;
		}
d->guestRights.insert(serviceId, *rights);
emit accessChanged(serviceId);
d->noteRebindRights(peer, serviceId);
return;
	}
	if (message->type == QStringLiteral("access-denied")) {
		const auto denied = AccessMessages::decodeAccessDenied(message->body, &error);
		if (!denied) {
			qWarning() << "CollabHostService: bad access denial from" << peer << error;
			return;
		}
		emit accessDenied(denied->service, denied->key, denied->reason);
		return;
	}

	if (message->type == QStringLiteral("lobby-approved")) {
		d->lobbyApproved.insert(peer);
		emit lobbyAccessGranted(peer);
		return;
	}
	if (message->type == QStringLiteral("chat-bridge-access-request")) {
		d->handleBridgeAccessRequest(peer, message->body);
		return;
	}
	if (message->type.startsWith(QLatin1String("chat-bridge-"))) {
		emit bridgeMessageReceived(peer, message->type, message->body);
		return;
	}

	if (message->type.startsWith(QStringLiteral("invite-"))) {
		d->handleInviteMessage(peer, message->type, message->body);
		return;
	}
	if (message->type == QStringLiteral("replica-op")) {
		const ReplicaOp op = ReplicaOp::fromJson(message->body.value(
			QStringLiteral("op")).toObject());
		if (op.streamId.startsWith(QStringLiteral("board:")) && !op.type.isEmpty()) {
			const QString boardServiceId = op.streamId.mid(6);
			auto* boardRuntime = d->runtimeFor(boardServiceId);
if (boardRuntime && d->isLocalActiveLeader(boardServiceId)) {
	const quint64 opEpoch = static_cast<quint64>(
		message->body.value(QStringLiteral("epoch")).toInteger(0));
	if ((opEpoch != 0 && opEpoch != d->currentServiceEpoch(boardServiceId))
		|| d->termState(boardServiceId).draining) {
		d->metricCounter("redcomplex.collab.denied");
		d->sendAccessDenied(peer, boardServiceId, QStringLiteral("authority.epoch"),
			d->primaryDocumentId(boardServiceId),
			QStringLiteral("Устаревшая эпоха ведущего — переподключитесь."));
		return;
	}
	const QString docId = d->primaryDocumentId(boardServiceId);
				QString deniedKey = QStringLiteral("board.card.content.edit");
				if (!d->canPeerView(peer, boardServiceId, docId)
					|| !d->canPeerPerformBoardOp(peer, boardServiceId, docId,
						op.type, op.payload, &deniedKey)) {
					d->metricCounter("redcomplex.collab.denied");
					d->recordAudit(boardServiceId, QStringLiteral("board.op.denied"),
						QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer)),
						deniedKey);
					d->sendAccessDenied(peer, boardServiceId, deniedKey, docId,
						QStringLiteral("Нет права на эту операцию доски."));
					return;
				}
				// Состояние сервера обновляется и без открытого окна документа.
				if (auto docRuntime = boardRuntime->documents.value(docId)) {
					BoardCrdtState nextState(docRuntime->boardState->state());
					if (nextState.apply(op)) {
						docRuntime->boardState->applyLocal(nextState.snapshot(),
							docRuntime->boardState->revision() + 1,
							QStringLiteral("host"));
					}
				}
				relayBoardReplicaOperation(boardServiceId, docId, op, peer);
		}
		else if (boardRuntime && boardRuntime->hosting && !boardRuntime->isLeader) {
			d->metricCounter("redcomplex.collab.denied");
			d->sendAccessDenied(peer, boardServiceId, QStringLiteral("authority.epoch"),
				d->primaryDocumentId(boardServiceId),
				QStringLiteral("Этот узел больше не является ведущим сервиса."));
			return;
		}
	}
	emit replicaOperationReceived(peer, op);
		return;
	}
	if (message->type == QStringLiteral("replica-sync-request")) {
		emit replicaSyncRequested(peer,
			ReplicaSyncRequest::fromJson(message->body));
		return;
	}
	if (message->type == QStringLiteral("replica-sync-response")) {
		emit replicaSyncResponseReceived(peer,
			ReplicaSyncResponse::fromJson(message->body));
		return;
	}
	if (message->type == QStringLiteral("chat-message")) {
		d->handleChatMessage(peer, message->body);
		return;
	}
	if (message->type == QStringLiteral("chat-update")) {
		d->handleChatUpdate(peer, message->body);
		return;
	}

	if (message->type.startsWith(QStringLiteral("authority-"))
		|| message->type.startsWith(QStringLiteral("standby-"))) {
		d->handleAuthorityMessage(peer, message->type, message->body);
		return;
	}

	if (message->type == QStringLiteral("catalog-request")) {
		sendCatalogResponse(peer);
		return;
	}
	if (message->type == QStringLiteral("catalog-response")) {
		const auto catalog = CatalogMessages::decodeCatalogResponse(message->body, &error);
		if (!catalog) {
			qWarning() << "CollabHostService: bad catalog from" << peer << error;
			return;
		}
		d->remoteCatalogs.insert(peer, *catalog);
		emit remoteCatalogChanged(peer);
		return;
	}
	if (message->type == QStringLiteral("catalog-changed")) {
		// Изменение каталога применяем повторным запросом полного каталога:
		// так пир гарантированно получит актуальную ревизию.
		requestCatalog(peer);
	}
}

void CollabHostService::onNetworkStatusChanged() {
	if (!d->network || d->network->isRunning()) {
		return;
	}
	const auto peers = d->remoteCatalogs.keys();
	d->remoteCatalogs.clear();
	for (const auto& peer : peers) {
		emit remoteCatalogChanged(peer);
	}
	d->clearGuestRuntimes();
	d->standbyDescriptors.clear();
	d->standbyPolicies.clear();
	const auto presenceKeys = d->clearPresences();
	for (const auto& key : presenceKeys) {
		emit presenceChanged(Private::presenceService(key),
			Private::presenceDocument(key));
	}
	const auto lockLeases = d->lockRegistry.leases(QDateTime::currentMSecsSinceEpoch());
	d->lockRegistry.clear();
	for (const auto& lease : lockLeases) {
		emit locksChanged(lease.service, Private::lockDocument(lease.item));
	}
}

void CollabHostService::onServiceMessage(const PeerId& peer, const QByteArray& payload) {
	d->handleServiceMessage(peer, payload);
}

void CollabHostService::onPresenceMessage(const PeerId& peer, const QByteArray& payload) {
	d->handlePresenceMessage(peer, payload);
}

void CollabHostService::syncLocalRuntimes() {
	d->syncLocalRuntimes();
}

void CollabHostService::notifyServiceDocumentChanged(const QString& serviceId,
	const QString& documentId) {
	emit serviceDocumentChanged(serviceId, documentId);
}

void CollabHostService::notifyJoinedServicesChanged() {
	emit joinedServicesChanged();
}

void CollabHostService::notifyPresenceChanged(const QString& serviceId,
	const QString& documentId) {
	emit presenceChanged(serviceId, documentId);
}

void CollabHostService::notifyLocksChanged(const QString& serviceId,
	const QString& documentId) {
	emit locksChanged(serviceId, documentId);
}

void CollabHostService::notifyAuthorityChanged(const QString& serviceId) {
	d->publishAuthorityState(serviceId);
}

void CollabHostService::notifyBoardStateChanged(const QString& serviceId,
	const QString& documentId) {
	emit boardStateChanged(serviceId, documentId);
}

void CollabHostService::rebuildAdvertisedCatalog() {
	if (d->shuttingDown) {
		return;
	}
	if (d->network && d->network->globalContext()) {
		d->network->globalContext()->setVariable(QStringLiteral("collab.server"),
			!d->localCatalog.services().isEmpty());
	}
	const ServiceCatalog previous = d->advertisedCatalog;
	ServiceCatalog next;
	for (const auto& descriptor : d->localCatalog.services()) {
		ServiceDescriptor advertised = descriptor;
		advertised.serverName = d->serverNameForCatalog();
		advertised.lobbyParticipants.clear();
		const QString hostName = d->names
			? d->names->canonicalName(d->localSubject(), QString()) : QString();
		advertised.lobbyParticipants.append(
			hostName.isEmpty() ? QStringLiteral("Вы") : hostName);
		const auto runtime = d->runtimes.constFind(descriptor.id);
		if (runtime != d->runtimes.constEnd()) {
			for (const auto& peer : runtime.value()->peers) {
				const QString subject = subjectForPeer(peer);
				QString name = d->names
					? d->names->canonicalName(subject, QString()) : QString();
				if (name.isEmpty()) {
					name = QStringLiteral("peer:%1")
						.arg(QString::fromLatin1(peer.toHex().left(8)));
				}
				advertised.lobbyParticipants.append(name);
			}
		}
		next.addOrUpdate(advertised);
	}
	next.setRevision(qMax(d->localCatalog.revision(),
		d->advertisedCatalog.revision() + 1));
	d->advertisedCatalog = next;

	if (!d->network || !d->network->isRunning()) {
		return;
	}

	ServiceCatalogChange change;
	change.previousRevision = previous.revision();
	change.revision = next.revision();
	QSet<QString> oldIds;
	for (const auto& descriptor : previous.services()) {
		oldIds.insert(descriptor.id);
	}
	QSet<QString> newIds;
	for (const auto& descriptor : next.services()) {
		newIds.insert(descriptor.id);
		const auto old = previous.service(descriptor.id);
		if (!old) {
			change.added.append(descriptor.id);
		}
		else if (old->toJson() != descriptor.toJson()) {
			change.updated.append(descriptor.id);
		}
	}
	for (const auto& id : oldIds) {
		if (!newIds.contains(id)) {
			change.removed.append(id);
		}
	}
	if (!change.isEmpty()) {
		sendCatalogChangedToPeers(change);
	}
}

void CollabHostService::sendToPeer(const PeerId& peer, const QByteArray& payload) {
	if (!d->network) {
		return;
	}
	QString error;
	if (!d->network->send(peer, kControlChannel, payload, &error)) {
		qWarning() << "CollabHostService: cannot send catalog to" << peer << error;
	}
}

void CollabHostService::sendCatalogResponse(const PeerId& peer) {
	sendToPeer(peer, CatalogMessages::encodeCatalogResponse(d->advertisedCatalog));
}

void CollabHostService::sendCatalogChangedToPeers(const ServiceCatalogChange& change) {
	if (!d->network || !d->network->isRunning()) {
		return;
	}
	const QByteArray payload = CatalogMessages::encodeCatalogChanged(change);
	for (const auto& peer : d->network->peers()) {
		sendToPeer(peer.id, payload);
	}
}
