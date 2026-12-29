#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/chat_journal.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/storage/board_database_storage.h"
#include "Content/CollabModule/storage/collab_replica_storage.h"
#include "Content/CollabModule/storage/collab_media_store.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Collab/access/access_messages.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/authority/authority_messages.h"
#include "Libs/Collab/board/board_messages.h"
#include "Libs/Collab/board/board_replica.h"
#include "Libs/Collab/invite/invite_messages.h"
#include "Libs/Collab/locks/lock_messages.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/parser/markdown/markdown.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Resources/resources.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Diag/metrics/metrics_service.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPair>
#include <QPointer>

#include <algorithm>

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QEventLoop>
#include <QSet>
#include <QStandardPaths>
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
		PeerId hostPeer;
		QHash<QString, std::shared_ptr<DocumentRuntime>> documents;
		QSet<PeerId> peers;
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
		// Ветки ретрансляции появятся вместе с суперпирами/relay-tree.
		metricGauge("redcomplex.collab.fanout.relays", 0);
		metricGauge("redcomplex.collab.fanout.copies", 0);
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
		EffectiveRights rights;
		rights.revision = policy.revision();
		rights.epoch = descriptor.authority.epoch;
		for (const auto& declaration : declarations) {
			rights.values.insert(declaration.key,
				declaration.type == RightType::Bool
					? QVariant(true) : declaration.defaultValue);
		}
		return rights;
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
		const QString effectiveSubject = subject.trimmed().isEmpty()
			? QStringLiteral("all") : subject;
		const AccessPolicy policy = policies.value(serviceId);
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		const QString documentClass = document ? document->documentClass : QString();
		const QString documentKey = document ? document->id : documentId;
		const QVector<RightDeclaration> declarations =
			DocumentRights::declarationsFor(documentClass);
		if (isOwnerSubject(*descriptor, effectiveSubject)) {
			return ownerRights(*descriptor, policy, declarations);
		}
		if (!itemId.isEmpty()) {
			return policy.effective(effectiveSubject, declarations, documentClass,
				documentKey, itemId);
		}
		return policy.effectiveForDocument(effectiveSubject, declarations,
			documentClass, documentKey);
	}

	QString bareSubject(const QString& subject) const {
		return subject.startsWith(QStringLiteral("user:"))
			? subject.mid(5) : subject;
	}

	bool isOwnerSubject(const ServiceDescriptor& descriptor,
		const QString& subject) const {
		if (descriptor.owner.isEmpty()) {
			return false;
		}
		return descriptor.owner == subject
			|| descriptor.owner == bareSubject(subject);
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
		if (!itemId.isEmpty()) {
			const QVariant item = rights.itemValue(itemId, key, QVariant());
			if (item.isValid()) {
				return item.toBool();
			}
		}
		return rights.allowed(key, false);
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
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		const QString key = DocumentRights::editKey(
			document ? document->documentClass : QString());
		const QString subject = peerUsers.value(peer);
		const auto rights = rightsForSubject(serviceId,
			subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
		return rights && allowedByRights(*rights, key, QString());
	}

	bool canPeerView(const PeerId& peer, const QString& serviceId,
		const QString& documentId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		const QString key = DocumentRights::viewKey(
			document ? document->documentClass : QString());
		const QString subject = peerUsers.value(peer);
		const auto rights = rightsForSubject(serviceId,
			subject.isEmpty() ? QStringLiteral("all") : subject, documentId);
		return rights && allowedByRights(*rights, key, QString());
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
			incoming.peerId = QString::fromLatin1(peer.toHex());
			incoming.name.clear();
			incoming.color.clear();
			incoming.doc = documentId;
			entries.insert(peer, PresenceEntry{ incoming, now });
			metricCounter("redcomplex.collab.presence.messages");
			q->notifyPresenceChanged(serviceId, documentId);
			relayPresence(serviceId, documentId, incoming, peer);
		}
		else {
			PeerId origin = QByteArray::fromHex(incoming.peerId.toLatin1());
			if (origin.isEmpty()) {
				origin = peer;
			}
			const auto existing = entries.constFind(origin);
			if (existing != entries.constEnd() && incoming.seq != 0
				&& incoming.seq <= existing.value().presence.seq) {
				metricCounter("redcomplex.collab.presence.dropped");
				return;
			}
			incoming.peerId = QString::fromLatin1(origin.toHex());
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

	bool canPeerEditItem(const PeerId& peer, const QString& serviceId,
		const QString& documentId, const QString& itemId) const {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return false;
		}
		const ServiceDocument* document = findDocument(*descriptor, documentId);
		const QString key = DocumentRights::editKey(
			document ? document->documentClass : QString());
		const QString subject = peerUsers.value(peer);
		const auto rights = rightsForSubject(serviceId,
			subject.isEmpty() ? QStringLiteral("all") : subject, documentId, itemId);
		return rights && allowedByRights(*rights, key, itemId);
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
				if (!canPeerEditItem(peer, message->service, message->document,
					message->item)) {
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

	void sendAuthorityHeartbeat(const QString& serviceId,
		const PeerId& onlyPeer = {}) {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor || !network || !network->isRunning()) {
			return;
		}
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime || !runtime->hosting) {
			return;
		}
		const QString leader = localHolder();
		QStringList members;
		members.append(leader);
		for (const auto& peer : runtime->peers) {
			members.append(QString::fromLatin1(peer.toHex()));
		}
		const quint64 epoch = descriptor->authority.epoch;
		const quint64 revision = descriptor->revision;
		const QByteArray payload = AuthorityMessages::encodeHeartbeat(serviceId,
			leader, epoch, revision, members);
		if (onlyPeer.isEmpty()) {
			for (const auto& peer : runtime->peers) {
				sendToChannel(peer, kControlChannel, payload);
			}
		}
		else {
			sendToChannel(onlyPeer, kControlChannel, payload);
		}
		AuthorityState& state = authorityStates[serviceId];
		state.setService(serviceId);
		state.setOwner(authorityOwner(*descriptor));
		state.setSuccessors(descriptor->authority.successors);
		state.applyHeartbeat(leader, epoch, revision, members,
			QDateTime::currentMSecsSinceEpoch());
	}

	void sendAuthorityHeartbeats() {
		for (const auto& descriptor : localCatalog.services()) {
			sendAuthorityHeartbeat(descriptor.id);
		}
	}

	void sendStandbyApply(const PeerId& peer, const QString& serviceId) {
		const auto descriptor = localCatalog.service(serviceId);
		if (!descriptor) {
			return;
		}
		sendToChannel(peer, kControlChannel, AuthorityMessages::encodeStandbyApply(
			serviceId, descriptor->toJson(), policies.value(serviceId).toJson()));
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
		const auto& replica = *document.value()->boardState;
		if (replica.isEmpty()) {
			// Документ доски мог быть открыт до привязки к сервису. Тогда
			// отдаём сохранённый файл сервиса как начальный снимок.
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
						sendToChannel(peer, kCollabDocumentChannel,
							BoardMessages::encodeState(serviceId, documentId, 1,
								QStringLiteral("storage"), state));
						return;
					}
				}
			}
			return;
		}
		sendToChannel(peer, kCollabDocumentChannel, BoardMessages::encodeState(
			serviceId, documentId, replica.revision(), replica.author(),
			replica.state()));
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
		if (runtime->hosting
			&& !canPeerEdit(peer, message->service, message->document)) {
			return;
		}
		auto document = runtime->documents.find(message->document);
		if (document == runtime->documents.end()) {
			if (runtime->hosting) {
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
		if (runtime->hosting) {
			fanout(*runtime, BoardMessages::encodeState(message->service,
				message->document, message->revision, message->author,
				message->state), peer);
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

	bool shouldPromote(const QString& serviceId) const {
		const auto state = authorityStates.constFind(serviceId);
		if (state == authorityStates.constEnd()) {
			return false;
		}
		const QStringList successors = state.value().successors();
		return !successors.isEmpty() && successors.first() == localSubject();
	}

	void schedulePromotion(const QString& serviceId) {
		if (!shouldPromote(serviceId)) {
			return;
		}
		QTimer::singleShot(0, q, [q = q, serviceId] {
			QString error;
			if (!q->promoteStandby(serviceId, &error)) {
				qWarning() << "CollabHostService: standby promotion failed for"
					<< serviceId << error;
			}
		});
	}

	void markAuthorityDegradedForPeer(const PeerId& peer) {
		for (auto it = authorityStates.begin(); it != authorityStates.end(); ++it) {
			const auto* runtime = runtimeFor(it.key());
			if (runtime && !runtime->hosting && runtime->hostPeer == peer) {
				it.value().setStatus(AuthorityStatus::Degraded);
				q->notifyAuthorityChanged(it.key());
				schedulePromotion(it.key());
			}
		}
	}

	void tickAuthorityFailures() {
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		for (auto it = authorityStates.begin(); it != authorityStates.end(); ++it) {
			const auto* runtime = runtimeFor(it.key());
			if (!runtime || runtime->hosting) {
				continue;
			}
			if (it.value().failed(now)
				&& it.value().status() != AuthorityStatus::Degraded) {
				it.value().setStatus(AuthorityStatus::Degraded);
				q->notifyAuthorityChanged(it.key());
				schedulePromotion(it.key());
			}
		}
	}

	void sendAuthorityAck(const PeerId& peer, const QString& serviceId,
		const QString& candidate, quint64 epoch, bool accepted,
		const QString& reason) {
		sendToChannel(peer, kControlChannel, AuthorityMessages::encodeAck(
			serviceId, localHolder(), candidate, epoch, accepted, reason));
	}

	void handleAuthorityMessage(const PeerId& peer, const QString& type,
		const QJsonObject& body) {
		QString error;
		const auto message = AuthorityMessages::fromDecoded(type, body, &error);
		if (!message) {
			return;
		}
		ServiceRuntime* runtime = runtimeFor(message->service);
		if (!runtime) {
			return;
		}
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		if (type == QStringLiteral("standby-apply")) {
			const auto descriptor = ServiceDescriptor::fromJson(
				message->descriptor, &error);
			if (!descriptor || descriptor->id != message->service) {
				return;
			}
			const auto policy = AccessPolicy::fromJson(message->policy, &error);
			standbyDescriptors.insert(message->service, *descriptor);
			if (policy) {
				standbyPolicies.insert(message->service, *policy);
			}
			q->notifyAuthorityChanged(message->service);
			return;
		}
		if (type == QStringLiteral("authority-heartbeat")) {
			if (runtime->hosting) {
				return;
			}
			AuthorityState& state = authorityStates[message->service];
			state.setService(message->service);
			const auto remote = remoteCatalogs.constFind(runtime->hostPeer);
			if (remote != remoteCatalogs.constEnd()) {
				const auto descriptor = remote->service(message->service);
				if (descriptor) {
					state.setOwner(authorityOwner(*descriptor));
					state.setSuccessors(descriptor->authority.successors);
				}
			}
			const quint64 previousEpoch = state.epoch();
			if (state.applyHeartbeat(message->leader, message->epoch,
				message->revision, message->members, now)) {
				if (message->epoch > previousEpoch) {
					q->clearLocks(message->service);
				}
				q->notifyAuthorityChanged(message->service);
			}
			return;
		}
		if (type == QStringLiteral("authority-changed")) {
			if (runtime->hosting) {
				return;
			}
			AuthorityState& state = authorityStates[message->service];
			state.setService(message->service);
			const quint64 previousEpoch = state.epoch();
			if (state.applyChanged(message->owner, message->leader,
				message->epoch, message->reason, now)) {
				if (message->epoch > previousEpoch) {
					q->clearLocks(message->service);
				}
				q->notifyAuthorityChanged(message->service);
			}
			return;
		}
		if (type == QStringLiteral("authority-claim")) {
			AuthorityState& state = authorityStates[message->service];
			bool accepted = state.acceptEpoch(message->epoch);
			if (accepted && !message->members.isEmpty()
				&& !message->members.contains(localHolder())) {
				accepted = false;
			}
			sendAuthorityAck(peer, message->service, message->candidate,
				message->epoch, accepted,
				accepted ? QString()
					: QStringLiteral("Эпоха или состав не подтверждены."));
		}
	}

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
		sendToChannel(peer, kCollabDocumentChannel, payload);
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
		const auto* runtime = runtimeFor(serviceId);
		if (!runtime) {
			return;
		}
		for (const auto& peer : runtime->peers) {
			sendAccessToPeer(peer, serviceId, updated);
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
			if (!runtime->hosting || documentId.isEmpty()) {
				return;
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
				&& !lobbyApproved.contains(peer)) {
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
			sendChatHistory(peer, serviceId);
			q->rebuildAdvertisedCatalog();
			sendAuthorityHeartbeat(serviceId, peer);
			sendStandbyApply(peer, serviceId);
			return;
		}

		if (message->type == QStringLiteral("snapshot")) {
			if (runtime->hosting || documentId.isEmpty()) {
				return;
			}
			auto* document = documentRuntime(*runtime, documentId);
			QString snapshotError;
			document->text->applySnapshot(
				message->body.value(QStringLiteral("text")).toObject(), &snapshotError);
			document->board->applySnapshot(
				message->body.value(QStringLiteral("board")).toObject(), &snapshotError);
			return;
		}

		const bool isOperation = message->type == QStringLiteral("text-insert")
			|| message->type == QStringLiteral("text-delete")
			|| message->type == QStringLiteral("board-upsert")
			|| message->type == QStringLiteral("board-remove");
		if (!isOperation || documentId.isEmpty()) {
			return;
		}
		if (runtime->hosting && !canPeerEdit(peer, serviceId, documentId)) {
			sendAccessDenied(peer, serviceId, editKeyFor(serviceId, documentId),
				documentId, QStringLiteral("Нет права на редактирование."));
			return;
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

		if (runtime->hosting) {
			fanout(*runtime, payload, peer);
		}
	}
};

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
	authorityHeartbeatTimer->setInterval(2000);
	connect(authorityHeartbeatTimer, &QTimer::timeout, this,
		[this] { d->sendAuthorityHeartbeats(); });
	authorityHeartbeatTimer->start();

	auto* authorityFailureTimer = new QTimer(this);
	authorityFailureTimer->setInterval(1000);
	connect(authorityFailureTimer, &QTimer::timeout, this,
		[this] { d->tickAuthorityFailures(); });
	authorityFailureTimer->start();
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
	if (d->localCatalog.service(serviceId)) {
		return fail(QStringLiteral("Это собственный сервис узла."));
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
	d->standbyDescriptors.insert(serviceId, *descriptor);

	auto& runtime = d->runtimes[serviceId];
	if (!runtime) {
		runtime = std::make_shared<Private::ServiceRuntime>();
		runtime->serviceId = serviceId;
	}
	if (runtime->hosting) {
		return fail(QStringLiteral("Это собственный сервис узла."));
	}
	if (!runtime->hostPeer.isEmpty() && runtime->hostPeer != peer) {
		return fail(QStringLiteral("Сервис уже подключён к другому пиру."));
	}
	runtime->hostPeer = peer;
	d->guestRights.remove(serviceId);
	if (!runtime->documents.contains(targetDocument)) {
		runtime->documents.insert(targetDocument,
			std::make_shared<Private::DocumentRuntime>(this, serviceId, targetDocument));
	}

	d->sendServicePayload(peer,
		CollabMessages::encodeSyncRequest(serviceId, targetDocument));
	// Вход уже ушёл на том же упорядоченном канале: хост обработает его раньше
	// авторских состояний и примет синхронизацию своих сообщений автора.
	d->sendOwnChatStatesToHost(serviceId);
	emit joinedServicesChanged();
	return true;
}

bool CollabHostService::isServiceHostedLocally(const QString& serviceId) const {
	const auto* runtime = d->runtimeFor(serviceId);
	return runtime && runtime->hosting;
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
		if (runtime->hosting) {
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
		if (runtime->hosting) {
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
	if (runtime->hosting) {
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
	if (runtime->hosting) {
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
	if (!rights) {
		return false;
	}
	return d->allowedByRights(*rights, key, itemId);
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
	if (runtime->hosting) {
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
	envelope.insert(QStringLiteral("op"), object);
	d->recordDebugEvent(peer, QJsonDocument(envelope).toJson(
		QJsonDocument::Compact), QStringLiteral("out"), serviceId);
	return d->network->send(peer, kControlChannel,
		QJsonDocument(envelope).toJson(QJsonDocument::Compact), error);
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
	if (runtime->hosting) {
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
	if (runtime->hosting) {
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
	wire.peerId = QString::fromLatin1(d->network->localPeerId().toHex());
	wire.visible = presence.visible
		&& d->optionBool(SystemOptions::kCollabPresenceShow, true);
	wire.seq = ++d->localPresenceSeq[key];
	d->presences[key].insert(d->network->localPeerId(),
		Private::PresenceEntry{ wire, QDateTime::currentMSecsSinceEpoch() });
	emit presenceChanged(serviceId, documentId);

	if (runtime->hosting) {
		d->relayPresence(serviceId, documentId, wire, d->network->localPeerId());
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
	const auto local = d->localCatalog.service(serviceId);
	if (local) {
		AuthorityState& state = d->authorityStates[serviceId];
		state.setService(serviceId);
		state.setOwner(local->authority.owner.isEmpty()
			? local->owner : local->authority.owner);
		state.setSuccessors(local->authority.successors);
		const QString leader = d->network
			? QString::fromLatin1(d->network->localPeerId().toHex()) : QString();
		if (state.leader().isEmpty()
			|| state.epoch() < local->authority.epoch) {
			state.setLeader(leader, local->authority.epoch);
		}
		state.setStatus(local->enabled
			? AuthorityStatus::Running : AuthorityStatus::Standby);
		return state;
	}
	const auto* runtime = d->runtimeFor(serviceId);
	if (!runtime) {
		return std::nullopt;
	}
	const auto remote = d->remoteCatalogs.constFind(runtime->hostPeer);
	if (remote == d->remoteCatalogs.constEnd()) {
		return std::nullopt;
	}
	const auto descriptor = remote->service(serviceId);
	if (!descriptor) {
		return std::nullopt;
	}
	const auto existing = d->authorityStates.constFind(serviceId);
	if (existing != d->authorityStates.constEnd()) {
		AuthorityState state = existing.value();
		state.setOwner(descriptor->authority.owner.isEmpty()
			? descriptor->owner : descriptor->authority.owner);
		state.setSuccessors(descriptor->authority.successors);
		d->authorityStates.insert(serviceId, state);
		return state;
	}
	AuthorityState state;
	state.setService(serviceId);
	state.setOwner(descriptor->authority.owner.isEmpty()
		? descriptor->owner : descriptor->authority.owner);
	state.setSuccessors(descriptor->authority.successors);
	state.setLeader(QString::fromLatin1(runtime->hostPeer.toHex()),
		descriptor->authority.epoch);
	state.setStatus(AuthorityStatus::Running);
	d->authorityStates.insert(serviceId, state);
	return state;
}

bool CollabHostService::addSuccessor(const QString& serviceId,
	const QString& subject, int priority, QString* error) {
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
	ServiceDescriptor updated = *descriptor;
	QStringList successors = updated.authority.successors;
	successors.removeAll(trimmed);
	successors.insert(qBound(0, priority, successors.size()), trimmed);
	updated.authority.successors = successors;
	if (!updateService(updated, error)) {
		return false;
	}
	const auto state = d->authorityStates.find(serviceId);
	if (state != d->authorityStates.end()) {
		state.value().setSuccessors(successors);
		emit authorityChanged(serviceId);
	}
	return true;
}

bool CollabHostService::promoteStandby(const QString& serviceId, QString* error) {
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
	if (runtime->hosting) {
		return fail(QStringLiteral("Сервис уже ведётся этим узлом."));
	}
	const auto standby = d->standbyDescriptors.constFind(serviceId);
	if (standby == d->standbyDescriptors.constEnd()) {
		return fail(QStringLiteral("Нет резервной копии сервиса."));
	}

	ServiceDescriptor promoted = standby.value();
	const AccessPolicy standbyPolicy = d->standbyPolicies.value(serviceId);
	promoted.authority.epoch = standby->authority.epoch + 1;
	promoted.revision = standby->revision + 1;
	promoted.policyRevision = standbyPolicy.revision();
	promoted.enabled = true;
	if (d->storage && !d->storage->saveService(promoted, error)) {
		return fail(error ? *error : QStringLiteral("Не удалось сохранить резервную копию."));
	}
	if (d->storage && !d->storage->saveAccessPolicy(serviceId, standbyPolicy, error)) {
		return fail(error ? *error : QStringLiteral("Не удалось сохранить политику резерва."));
	}
	d->localCatalog.addOrUpdate(promoted);
	d->policies.insert(serviceId, standbyPolicy);
	d->standbyPolicies.remove(serviceId);
	runtime->hosting = true;
	runtime->hostPeer.clear();
	d->standbyDescriptors.remove(serviceId);
	d->syncLocalRuntimes();
	rebuildAdvertisedCatalog();

	AuthorityState& state = d->authorityStates[serviceId];
	state.setService(serviceId);
	state.setOwner(promoted.authority.owner.isEmpty()
		? promoted.owner : promoted.authority.owner);
	state.setSuccessors(promoted.authority.successors);
	state.setLeader(d->localHolder(), promoted.authority.epoch);
	state.setStatus(AuthorityStatus::Running);
	state.applyHeartbeat(d->localHolder(), promoted.authority.epoch,
		promoted.revision, {}, QDateTime::currentMSecsSinceEpoch());

	clearLocks(serviceId);
	d->metricCounter("redcomplex.collab.failover.count");
	emit authorityChanged(serviceId);
	emit servicesChanged();
	return true;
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
	const QByteArray payload = BoardMessages::encodeState(serviceId, documentId,
		revision, author, state);
	if (runtime->hosting) {
		d->fanout(*runtime, payload);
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
	if (!d->localCatalog.services().isEmpty()) {
		rebuildAdvertisedCatalog();
	}
}

void CollabHostService::onPeerDisconnected(const PeerId& peer, DisconnectReason reason) {
	d->recordAudit(QString(), QStringLiteral("connection.close"),
		QString::fromLatin1(peer),
		QStringLiteral("reason=%1 (%2)")
			.arg(static_cast<int>(reason))
			.arg(disconnectReasonName(reason)));
	d->removePeer(peer);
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
		onPresenceMessage(peer, payload);
		return;
	}
	if (channel != kControlChannel && channel != kAssetsChannel) {
		return;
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

	if (message->type.startsWith(QStringLiteral("invite-"))) {
		d->handleInviteMessage(peer, message->type, message->body);
		return;
	}
	if (message->type == QStringLiteral("replica-op")) {
		emit replicaOperationReceived(peer,
			ReplicaOp::fromJson(message->body.value(
				QStringLiteral("op")).toObject()));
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
	emit authorityChanged(serviceId);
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
