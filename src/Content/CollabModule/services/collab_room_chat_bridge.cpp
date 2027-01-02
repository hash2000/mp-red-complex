#include "Content/CollabModule/services/collab_room_chat_bridge.h"

#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/room/collab_room_core.h"
#include "Libs/CollabNet/collab_network_service.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QDebug>
#include <QUuid>

#include <algorithm>

namespace {

constexpr ChannelId kBridgeControlChannel = 0;
constexpr qint64 kRightsCacheTtlMs = 30000;
constexpr qint64 kRightsRequestTimeoutMs = 6500;
constexpr qint64 kHistoryPullTimeoutMs = 8000;
constexpr qsizetype kHistoryPageWireBudget = 45000;

QString peerHexKey(const PeerId& peer) {
	const QByteArray canonical = normalizePeerId(peer);
	return QString::fromLatin1(canonical.isEmpty() ? peer.toLower() : canonical);
}

bool samePeer(const PeerId& a, const PeerId& b) {
	return peerHexKey(a) == peerHexKey(b) && !peerHexKey(a).isEmpty();
}

} // namespace

struct CollabRoomChatBridge::Private {
	CollabRoomChatBridge* q = nullptr;
	CollabRoomChatBridgeDeps deps;
	QPointer<CollabHostService> hostGuard;
	bool active = false;
	QElapsedTimer clock;

	struct CachedRights {
		EffectiveRights rights;
		qint64 expiresAtMs = 0;
	};
	QHash<QString, CachedRights> rightsCache;

	struct StashedTcp {
		PeerId peer;
		ChannelId channel = kBridgeControlChannel;
		QByteArray payload;
		qint64 queuedAtMs = 0;
	};

	struct PendingRightsBatch {
		QString requestId;
		PeerId peer;
		PeerId leaderPeer;
		QString serviceId;
		QString subject;
		QVector<StashedTcp> items;
		qint64 deadlineMs = 0;
	};
	QHash<QString, PendingRightsBatch> batchesById;
	QHash<QString, QString> batchIdByPeerRoom;

	struct HistoryPull {
		PeerId leaderPeer;
		qint64 cursor = 0;
		int pages = 0;
		qint64 deadlineMs = 0;
	};
	QHash<QString, HistoryPull> historyPulls;
	QHash<QString, QString> historyRequestIds;
	QSet<QString> pulledRoomLeaders;
	QHash<QString, QVector<StashedTcp>> syncWaitingForHistory;

	QSet<QString> backfilledLocalRooms;
	QVector<QMetaObject::Connection> connections;
	qint64 lastMaintenanceMs = 0;

	Private(CollabRoomChatBridge* owner, const CollabRoomChatBridgeDeps& d)
		: q(owner), deps(d), hostGuard(d.host) {
		clock.start();
	}

	CollabHostService* host() const {
		return hostGuard ? deps.host : nullptr;
	}

	qint64 nowMs() const {
		return clock.elapsed();
	}

	static bool isBridgeCommandType(const QString& type) {
		return type == QLatin1String("chat-join")
			|| type == QLatin1String("chat-sync-request")
			|| type == QLatin1String("chat-message");
	}

	void sendTcpError(const PeerId& peer, const QString& serviceId,
		const QString& code, const QString& reason, bool retryable,
		const QString& messageId = QString()) const {
		if (!deps.sendTcpControl || serviceId.isEmpty()) {
			return;
		}
		const QByteArray frame = ChatSyncMessages::encodeChatError(serviceId, code,
			reason, retryable, messageId);
		deps.sendTcpControl(peer, frame);
	}

	void sendErrorForStashed(const StashedTcp& item, const QString& code,
		const QString& reason) const {
		const QJsonObject obj = QJsonDocument::fromJson(item.payload).object();
		const QString type = obj.value(QStringLiteral("type")).toString();
		const QString serviceId = obj.value(QStringLiteral("service")).toString(
			obj.value(QStringLiteral("serviceId")).toString());
		const QString messageId = obj.value(QStringLiteral("id")).toString();
		bool retryable = false;
		QString effectiveMessageId;
		if (type == QLatin1String("chat-message")) {
			retryable = true;
			effectiveMessageId = messageId;
		}
		else if (type == QLatin1String("chat-sync-request")) {
			retryable = true;
		}
		sendTcpError(item.peer, serviceId, code, reason, retryable, effectiveMessageId);
	}

	void sendBridgeUnavailable(const PeerId& peer, const QString& type,
		const QString& serviceId, const QJsonObject& body,
		const QString& customReason = QString()) const {
		const QString reason = customReason.isEmpty()
			? QStringLiteral("Мост к ведущему чата недоступен: проверьте, что сеть узла (GNS) включена и подключена к серверу сети.")
			: customReason;
		if (type == QLatin1String("chat-message")) {
			sendTcpError(peer, serviceId, QStringLiteral("bridge-unavailable"),
				reason, true, body.value(QStringLiteral("id")).toString());
		}
		else {
			const bool retryable = type == QLatin1String("chat-sync-request");
			sendTcpError(peer, serviceId, QStringLiteral("bridge-unavailable"),
				reason, retryable);
		}
	}

	bool isNetworkPeerConnected(const PeerId& peer) const {
		if (peer.isEmpty() || !host() || !host()->network()
			|| !host()->network()->isRunning()) {
			return false;
		}
		for (const PeerSessionInfo& session : host()->network()->peers()) {
			if (samePeer(session.id, peer)) {
				return true;
			}
		}
		return false;
	}

	PeerId resolveLeaderPeer(const QString& serviceId) const {
		if (!host()) {
			return {};
		}
		const PeerId joinedHost = host()->serviceHostPeer(serviceId);
		if (!joinedHost.isEmpty()) {
			return joinedHost;
		}
		PeerId fallback;
		for (const LobbyService& entry : host()->lobby()) {
			if (entry.local || entry.descriptor.id != serviceId
				|| !entry.descriptor.enabled || entry.hostPeer.isEmpty()) {
				continue;
			}
			if (isNetworkPeerConnected(entry.hostPeer)) {
				return entry.hostPeer;
			}
			if (fallback.isEmpty()) {
				fallback = entry.hostPeer;
			}
		}
		return fallback;
	}

	void backfillLocalRoom(const QString& serviceId) {
		if (backfilledLocalRooms.contains(serviceId) || !deps.core || !host()) {
			return;
		}
		backfilledLocalRooms.insert(serviceId);
		qint64 afterSeq = 0;
		for (int pageIndex = 0; pageIndex < 250; ++pageIndex) {
			ChatSyncStorePage page;
			if (!deps.core->loadStoredChatPage(serviceId, afterSeq, 200, &page)
				|| page.messages.isEmpty()) {
				break;
			}
			for (const ChatMessage& item : page.messages) {
				if (!item.deleted) {
					host()->ingestLocalBridgedChat(serviceId, item, false, nullptr);
				}
			}
			const qint64 nextCursor = page.nextCursor > afterSeq
				? page.nextCursor : page.messages.last().serverSeq;
			if (!page.hasMore || nextCursor <= afterSeq) {
				break;
			}
			afterSeq = nextCursor;
		}
		QVector<ChatMessage> journalHistory = host()->chatHistory(serviceId, 20000);
		std::reverse(journalHistory.begin(), journalHistory.end());
		for (const ChatMessage& item : journalHistory) {
			deps.core->ingestBridgedChatMessage(serviceId, item);
		}
	}

	void queueSyncDuringHistory(const PeerId& peer, const QString& serviceId,
		ChannelId channel, const QByteArray& payload) {
		QVector<StashedTcp>& queue = syncWaitingForHistory[serviceId];
		if (queue.size() < 200) {
			queue.append(StashedTcp{ peer, channel, payload, nowMs() });
		}
	}

	void finishHistoryPull(const QString& serviceId) {
		auto it = historyPulls.find(serviceId);
		if (it == historyPulls.end()) {
			return;
		}
		const QString pullKey = serviceId + QLatin1Char('\n')
			+ peerHexKey(it.value().leaderPeer);
		pulledRoomLeaders.insert(pullKey);
		for (auto rit = historyRequestIds.begin(); rit != historyRequestIds.end();) {
			if (rit.value() == serviceId) {
				rit = historyRequestIds.erase(rit);
			}
			else {
				++rit;
			}
		}
		historyPulls.erase(it);
		const QVector<StashedTcp> queued = syncWaitingForHistory.take(serviceId);
		for (const StashedTcp& item : queued) {
			if (!deps.core) {
				break;
			}
			deps.core->handleMessage(item.peer, item.channel, item.payload);
		}
	}

	bool sendNextHistoryPageRequest(const QString& serviceId, qint64 afterSeq) {
		auto it = historyPulls.constFind(serviceId);
		if (it == historyPulls.constEnd() || !host()) {
			return false;
		}
		const PeerId leaderPeer = it.value().leaderPeer;
		const QString requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		QJsonObject request;
		request.insert(QStringLiteral("v"), 1);
		request.insert(QStringLiteral("type"), QStringLiteral("chat-bridge-history-request"));
		request.insert(QStringLiteral("requestId"), requestId);
		request.insert(QStringLiteral("service"), serviceId);
		request.insert(QStringLiteral("afterSeq"), static_cast<double>(afterSeq));
		const bool queuedRequest = requestId.size() > 0;
		if (!queuedRequest) {
			return false;
		}
		if (!host()->sendBridgeMessage(leaderPeer, request, nullptr)) {
			return false;
		}
		historyRequestIds.insert(requestId, serviceId);
		return true;
	}

	void startHistoryPullIfNeeded(const QString& serviceId, const PeerId& leaderPeer) {
		const QString pullKey = serviceId + QLatin1Char('\n') + peerHexKey(leaderPeer);
		if (historyPulls.contains(serviceId) || pulledRoomLeaders.contains(pullKey)) {
			return;
		}
		HistoryPull pull;
		pull.leaderPeer = leaderPeer;
		pull.cursor = 0;
		pull.pages = 1;
		pull.deadlineMs = nowMs() + kHistoryPullTimeoutMs;
		historyPulls.insert(serviceId, pull);
		if (!sendNextHistoryPageRequest(serviceId, 0)) {
			finishHistoryPull(serviceId);
		}
	}

	void handleBridgeHistoryRequest(const PeerId& fromPeer, const QJsonObject& body) {
		const QString requestId = body.value(QStringLiteral("requestId")).toString();
		const QString serviceId = body.value(QStringLiteral("service")).toString();
		const qint64 afterSeq = qMax<qint64>(0,
			static_cast<qint64>(body.value(QStringLiteral("afterSeq")).toDouble(0)));
		if (requestId.isEmpty() || serviceId.isEmpty() || !deps.core || !host()) {
			return;
		}
		if (!deps.core->catalog().service(serviceId).has_value()) {
			return;
		}
		ChatSyncStorePage page;
		const bool loaded = deps.core->loadStoredChatPage(serviceId, afterSeq, 120, &page);
		QJsonArray messagesArray;
		QVector<ChatMessage> accepted = loaded ? page.messages : QVector<ChatMessage>();
		for (const ChatMessage& item : accepted) {
			messagesArray.append(item.toJson());
		}
		bool trimmed = false;
		auto encodeProbe = [&]() {
			QJsonObject probeObj{
				{ QStringLiteral("v"), 1 },
				{ QStringLiteral("type"), QStringLiteral("chat-bridge-history-page") },
				{ QStringLiteral("requestId"), requestId },
				{ QStringLiteral("service"), serviceId },
				{ QStringLiteral("messages"), messagesArray },
				{ QStringLiteral("hasMore"), true },
			};
			return QJsonDocument(probeObj).toJson(QJsonDocument::Compact).size();
		};
		while (!accepted.isEmpty() && encodeProbe() > kHistoryPageWireBudget) {
			accepted.removeLast();
			messagesArray.removeLast();
			trimmed = true;
		}
		qint64 nextCursor = accepted.isEmpty() ? afterSeq : accepted.last().serverSeq;
		const bool hasMore = (page.hasMore || trimmed) && !accepted.isEmpty();
		QJsonObject response{
			{ QStringLiteral("v"), 1 },
			{ QStringLiteral("type"), QStringLiteral("chat-bridge-history-page") },
			{ QStringLiteral("requestId"), requestId },
			{ QStringLiteral("service"), serviceId },
			{ QStringLiteral("messages"), messagesArray },
			{ QStringLiteral("nextCursor"), static_cast<double>(nextCursor) },
			{ QStringLiteral("hasMore"), hasMore },
		};
		host()->sendBridgeMessage(fromPeer, response, nullptr);
	}

	void handleBridgeHistoryPage(const PeerId& fromPeer, const QJsonObject& body) {
		const QString requestId = body.value(QStringLiteral("requestId")).toString();
		const QString serviceId = body.value(QStringLiteral("service")).toString();
		auto reqIt = historyRequestIds.constFind(requestId);
		if (reqIt == historyRequestIds.constEnd() || reqIt.value() != serviceId) {
			return;
		}
		historyRequestIds.remove(requestId);
		auto pullIt = historyPulls.find(serviceId);
		if (pullIt == historyPulls.end() || !samePeer(pullIt.value().leaderPeer, fromPeer)) {
			return;
		}
		if (deps.core) {
			for (const QJsonValue& value : body.value(QStringLiteral("messages")).toArray()) {
				QString error;
				auto message = ChatMessage::fromJson(value.toObject(), &error);
				if (message && !message->deleted) {
					message->serviceId = serviceId;
					deps.core->ingestBridgedChatMessage(serviceId, *message);
				}
			}
		}
		const qint64 nextCursor = static_cast<qint64>(
			body.value(QStringLiteral("nextCursor")).toDouble(0));
		const bool hasMore = body.value(QStringLiteral("hasMore")).toBool(false);
		const bool moreAllowed = hasMore && pullIt.value().pages < 2000
			&& nextCursor > pullIt.value().cursor && nowMs() < pullIt.value().deadlineMs;
		if (moreAllowed) {
			pullIt.value().cursor = nextCursor;
			pullIt.value().pages += 1;
			if (sendNextHistoryPageRequest(serviceId, nextCursor)) {
				return;
			}
		}
		finishHistoryPull(serviceId);
	}

	void handleBridgeAccessResponse(const PeerId& fromPeer, const QJsonObject& body) {
		const QString requestId = body.value(QStringLiteral("requestId")).toString();
		auto batchIt = batchesById.find(requestId);
		if (batchIt == batchesById.end()) {
			return;
		}
		if (!samePeer(batchIt.value().leaderPeer, fromPeer)) {
			// Ответ принимаем только от ожидаемого ведущего этой комнаты.
			return;
		}
		const PendingRightsBatch batch = batchIt.value();
		batchesById.erase(batchIt);
		batchIdByPeerRoom.remove(peerHexKey(batch.peer) + QLatin1Char('\n') + batch.serviceId);

		EffectiveRights rights;
		const auto parsed = EffectiveRights::fromJson(
			body.value(QStringLiteral("rights")).toObject(), nullptr);
		if (parsed) {
			rights = *parsed;
		}
		else {
			rights.values.insert(QStringLiteral("chat.read"),
				body.value(QStringLiteral("canView")).toBool(false));
			rights.values.insert(QStringLiteral("chat.send"),
				body.value(QStringLiteral("canSend")).toBool(false));
		}
		rightsCache.insert(batch.subject + QLatin1Char('\n') + batch.serviceId,
			CachedRights{ rights, nowMs() + kRightsCacheTtlMs });
		if (!deps.core) {
			return;
		}
		deps.core->setBridgePeerRights(batch.peer, batch.serviceId, rights);
		for (const StashedTcp& item : batch.items) {
			dispatchRemoteToCore(item.peer, item.channel, item.payload);
		}
	}

	void dispatchRemoteToCore(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) {
		if (!deps.core) {
			return;
		}
		const QJsonObject obj = QJsonDocument::fromJson(payload).object();
		const QString type = obj.value(QStringLiteral("type")).toString();
		const QString serviceId = obj.value(QStringLiteral("service")).toString();
		if (type == QLatin1String("chat-sync-request")
			&& historyPulls.contains(serviceId)) {
			queueSyncDuringHistory(peer, serviceId, channel, payload);
			return;
		}
		deps.core->handleMessage(peer, channel, payload);
	}

	void requestRightsForRemote(const PeerId& peer, ChannelId channel,
		const QByteArray& payload, const QString& type, const QString& serviceId,
		const QJsonObject& body, const PeerId& leaderPeer) {
		const QString subject = deps.subjectForTcpPeer
			? deps.subjectForTcpPeer(peer) : QString();
		const QString cacheKey = subject + QLatin1Char('\n') + serviceId;
		const auto cacheIt = rightsCache.constFind(cacheKey);
		if (cacheIt != rightsCache.constEnd() && cacheIt.value().expiresAtMs > nowMs()) {
			deps.core->setBridgePeerRights(peer, serviceId, cacheIt.value().rights);
			dispatchRemoteToCore(peer, channel, payload);
			return;
		}

		const QString batchKey = peerHexKey(peer) + QLatin1Char('\n') + serviceId;
		const QString existingId = batchIdByPeerRoom.value(batchKey);
		if (!existingId.isEmpty() && batchesById.contains(existingId)) {
			auto batch = batchesById.find(existingId);
			if (batch->items.size() < 64) {
				batch->items.append(StashedTcp{ peer, channel, payload, nowMs() });
				return;
			}
			sendErrorForStashed(StashedTcp{ peer, channel, payload, nowMs() },
				QStringLiteral("bridge-busy"),
				QStringLiteral("Очередь проверки прав моста переполнена."));
			return;
		}

		PendingRightsBatch batch;
		batch.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
		batch.peer = peer;
		batch.leaderPeer = leaderPeer;
		batch.serviceId = serviceId;
		batch.subject = subject;
		batch.items.append(StashedTcp{ peer, channel, payload, nowMs() });
		batch.deadlineMs = nowMs() + kRightsRequestTimeoutMs;
		const QString requestId = batch.requestId;
		batchesById.insert(requestId, batch);
		batchIdByPeerRoom.insert(batchKey, requestId);

		QJsonObject request{
			{ QStringLiteral("v"), 1 },
			{ QStringLiteral("type"), QStringLiteral("chat-bridge-access-request") },
			{ QStringLiteral("requestId"), requestId },
			{ QStringLiteral("service"), serviceId },
			{ QStringLiteral("subject"), subject },
			{ QStringLiteral("peer"), peerHexKey(peer) },
			{ QStringLiteral("authorName"), body.value(QStringLiteral("authorName")).toString() },
		};
		if (!host() || !host()->sendBridgeMessage(leaderPeer, request, nullptr)) {
			batchesById.remove(requestId);
			batchIdByPeerRoom.remove(batchKey);
			sendErrorForStashed(StashedTcp{ peer, channel, payload, nowMs() },
				QStringLiteral("bridge-unavailable"),
				QStringLiteral("Не удалось отправить запрос прав ведущему чата по сети узла."));
		}
	}

	bool handleRemoteTcpMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload, const QString& type, const QString& serviceId,
		const QJsonObject& body) {
		if (!deps.core || !host()) {
			return false;
		}
		if (!deps.core->isPeerLobbyApproved(peer)) {
			// До одобрения в лобби работает штатный отказ CollabRoomCore
			// (approval-pending в chat-join, отказ chat-sync-request).
			return false;
		}
		const PeerId leaderPeer = resolveLeaderPeer(serviceId);
		if (!isNetworkPeerConnected(leaderPeer)) {
			sendBridgeUnavailable(peer, type, serviceId, body);
			return true;
		}

		if (!host()->isServiceJoined(serviceId)
			|| !samePeer(host()->serviceHostPeer(serviceId), leaderPeer)) {
			QString joinError;
			const bool joined = host()->joinService(leaderPeer, serviceId, QString(), &joinError);
			if (!joined && !host()->isServiceJoined(serviceId)) {
				sendBridgeUnavailable(peer, type, serviceId, body, joinError);
				return true;
			}
			if (deps.syncRooms) {
				deps.syncRooms();
			}
		}
		if (!deps.core->bridgeServiceIds().contains(serviceId)) {
			sendTcpError(peer, serviceId, QStringLiteral("room-not-found"),
				QStringLiteral("Комната не синхронизирована в сервере моста."), false);
			return true;
		}
		startHistoryPullIfNeeded(serviceId, leaderPeer);
		requestRightsForRemote(peer, channel, payload, type, serviceId, body, leaderPeer);
		return true;
	}

	void handleBridgeSignal(const PeerId& peer, const QString& type,
		const QJsonObject& body) {
		if (type == QLatin1String("chat-bridge-access-response")) {
			handleBridgeAccessResponse(peer, body);
		}
		else if (type == QLatin1String("chat-bridge-history-request")) {
			handleBridgeHistoryRequest(peer, body);
		}
		else if (type == QLatin1String("chat-bridge-history-page")) {
			handleBridgeHistoryPage(peer, body);
		}
	}

	void maintenance() {
		const qint64 now = nowMs();
		if (now - lastMaintenanceMs < 500) {
			return;
		}
		lastMaintenanceMs = now;

		QStringList expiredBatches;
		for (auto it = batchesById.constBegin(); it != batchesById.constEnd(); ++it) {
			if (it.value().deadlineMs <= now) {
				expiredBatches.append(it.key());
			}
		}
		for (const QString& requestId : expiredBatches) {
			const PendingRightsBatch batch = batchesById.take(requestId);
			batchIdByPeerRoom.remove(peerHexKey(batch.peer) + QLatin1Char('\n') + batch.serviceId);
			for (const StashedTcp& item : batch.items) {
				sendErrorForStashed(item, QStringLiteral("bridge-timeout"),
					QStringLiteral("Таймаут ответа ведущего на проверку прав моста."));
			}
		}

		QStringList expiredPulls;
		for (auto it = historyPulls.constBegin(); it != historyPulls.constEnd(); ++it) {
			if (it.value().deadlineMs <= now) {
				expiredPulls.append(it.key());
			}
		}
		for (const QString& serviceId : expiredPulls) {
			finishHistoryPull(serviceId);
		}
	}
};

CollabRoomChatBridge::CollabRoomChatBridge(const CollabRoomChatBridgeDeps& deps,
	QObject* parent)
	: QObject(parent), d(std::make_unique<Private>(this, deps)) {
}

CollabRoomChatBridge::~CollabRoomChatBridge() {
	stop();
}

void CollabRoomChatBridge::start() {
	stop();
	CollabHostService* host = d->host();
	if (!host || !d->deps.core) {
		return;
	}
	d->active = true;

	d->connections.append(QObject::connect(host, &CollabHostService::chatMessageReceived, this,
		[this](const QString& serviceId, const ChatMessage& message) {
			if (!d->active || !d->deps.core
				|| !d->deps.core->bridgeServiceIds().contains(serviceId)
				|| message.deleted) {
				return;
			}
			d->deps.core->ingestBridgedChatMessage(serviceId, message);
		}));
	d->connections.append(QObject::connect(host, &CollabHostService::bridgeMessageReceived, this,
		[this](const PeerId& peer, const QString& type, const QJsonObject& body) {
			if (d->active) {
				d->handleBridgeSignal(peer, type, body);
			}
		}));
	if (host->network()) {
		d->connections.append(QObject::connect(host->network(), &CollabNetworkService::statusChanged, this,
			[this]() {
				d->rightsCache.clear();
			}));
	}

	// Исходная синхронизация истории локальных комнат до подключения телефонов.
	const QSet<QString> bridgeRooms = d->deps.core->bridgeServiceIds();
	for (const QString& serviceId : bridgeRooms) {
		if (host->isServiceHostedLocally(serviceId)) {
			d->backfillLocalRoom(serviceId);
		}
	}
}

void CollabRoomChatBridge::stop() {
	d->active = false;
	for (const QMetaObject::Connection& conn : d->connections) {
		QObject::disconnect(conn);
	}
	d->connections.clear();
	d->rightsCache.clear();
	d->batchesById.clear();
	d->batchIdByPeerRoom.clear();
	d->historyPulls.clear();
	d->historyRequestIds.clear();
	d->pulledRoomLeaders.clear();
	d->syncWaitingForHistory.clear();
	d->backfilledLocalRooms.clear();
}

bool CollabRoomChatBridge::isRunning() const {
	return d->active;
}

bool CollabRoomChatBridge::interceptTcpMessage(const PeerId& peer,
	ChannelId channel, const QByteArray& payload) {
	if (!d->active || !d->deps.core || !d->host()) {
		return false;
	}
	const QJsonObject body = QJsonDocument::fromJson(payload).object();
	const QString type = body.value(QStringLiteral("type")).toString();
	if (!Private::isBridgeCommandType(type)) {
		return false;
	}
	QString serviceId = body.value(QStringLiteral("service")).toString();
	if (serviceId.isEmpty() && type == QLatin1String("chat-join")) {
		serviceId = body.value(QStringLiteral("serviceId")).toString();
	}
	if (serviceId.isEmpty() || !d->deps.core->bridgeServiceIds().contains(serviceId)) {
		return false;
	}
	if (d->host()->isServiceHostedLocally(serviceId)) {
		if (!d->backfilledLocalRooms.contains(serviceId)) {
			d->backfillLocalRoom(serviceId);
		}
		return false;
	}
	return d->handleRemoteTcpMessage(peer, channel, payload, type, serviceId, body);
}

void CollabRoomChatBridge::onLocalChat(const PeerId& originPeer,
	const ChatMessage& message) {
	if (!d->active || !d->deps.core || !d->host() || message.deleted) {
		return;
	}
	const QString serviceId = message.serviceId;
	if (serviceId.isEmpty() || !d->deps.core->bridgeServiceIds().contains(serviceId)) {
		return;
	}
	QString error;
	if (d->host()->isServiceHostedLocally(serviceId)) {
		if (!d->host()->ingestLocalBridgedChat(serviceId, message, true, &error)) {
			qWarning() << "CollabRoomBridge: local ingest failed:" << error;
		}
	}
	else {
		if (!d->host()->sendBridgedChatToLeader(serviceId, message,
			peerHexKey(originPeer), &error)) {
			qWarning() << "CollabRoomBridge: forward to leader failed:" << error;
		}
	}
}

void CollabRoomChatBridge::tick() {
	if (d->active) {
		d->maintenance();
	}
}
