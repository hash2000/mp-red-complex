#include "Libs/Net/gns/gns_peer_transport.h"
#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_runtime.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/i_peer_transport_listener.h"

#include <QAbstractSocket>
#include <QDebug>
#include <QMetaObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QTimer>

#include <steam/steamnetworkingcustomsignaling.h>
#include <steam/steamnetworkingtypes.h>
#include <steam/isteamnetworkingutils.h>

namespace {

constexpr quint16 kMinPort = 49152;
constexpr quint16 kMaxPort = 65000;
constexpr qint64 kMaxCustomSignalBytes = 64 * 1024;

quint16 randomPort() {
	return static_cast<quint16>(kMinPort
		+ QRandomGenerator::global()->bounded(kMaxPort - kMinPort));
}

int iceTransportFlags() {
	return k_nSteamNetworkingConfig_P2P_Transport_ICE_Enable_Public
		| k_nSteamNetworkingConfig_P2P_Transport_ICE_Enable_Private;
}

class CustomConnectionSignaling final : public ISteamNetworkingConnectionSignaling {
public:
	CustomConnectionSignaling(std::shared_ptr<bool> aliveToken,
		GnsPeerTransport* owner, const PeerId& targetPeer)
		: alive(std::move(aliveToken))
		, transport(owner)
		, peer(targetPeer) {
	}

	bool SendSignal(HSteamNetConnection, const SteamNetConnectionInfo_t&,
		const void* data, int size) override {
		if (!data || size <= 0 || size > kMaxCustomSignalBytes || peer.isEmpty()) {
			return false;
		}
		const QByteArray copy(static_cast<const char*>(data), size);
		const std::weak_ptr<bool> weakAlive = alive;
		GnsPeerTransport* raw = transport;
		const PeerId target = peer;
		QMetaObject::invokeMethod(&GnsRuntime::instance(),
			[weakAlive, raw, target, copy]() {
				const auto strong = weakAlive.lock();
				if (!strong || !*strong || !raw) {
					return;
				}
				raw->notifyCustomSignalPacket(target, copy);
			}, Qt::QueuedConnection);
		return true;
	}

	void Release() override {
		delete this;
	}

private:
	std::shared_ptr<bool> alive;
	GnsPeerTransport* transport = nullptr;
	PeerId peer;
};

class CustomSignalRecvContext final : public ISteamNetworkingSignalingRecvContext {
public:
	CustomSignalRecvContext(GnsPeerTransport* owner, const PeerId& fromPeer)
		: transport(owner)
		, senderPeer(fromPeer) {
	}

	ISteamNetworkingConnectionSignaling* OnConnectRequest(HSteamNetConnection handle,
		const SteamNetworkingIdentity& identityPeer, int virtualPort) override {
		if (!transport || !transport->isRunning()
			|| virtualPort != transport->p2pVirtualPort()
			|| !transport->isP2PListening()) {
			return nullptr;
		}
		if (!transport->acceptIncoming(handle)) {
			return nullptr;
		}
		PeerId from = normalizePeerId(senderPeer);
		if (from.isEmpty()) {
			from = peerIdFromGnsIdentity(identityPeer);
		}
		if (from.isEmpty()) {
			return nullptr;
		}
		return new CustomConnectionSignaling(transport->customSignalAliveToken(),
			transport, from);
	}

	void SendRejectionSignal(const SteamNetworkingIdentity&, const void*, int) override {
	}

private:
	GnsPeerTransport* transport = nullptr;
	PeerId senderPeer;
};

} // namespace

GnsPeerTransport::GnsPeerTransport(QObject* parent)
	: QObject(parent) {
}

GnsPeerTransport::~GnsPeerTransport() {
	if (aliveToken) {
		*aliveToken = false;
	}
	stop();
}

void GnsPeerTransport::applyIceConfig() {
	auto* utils = SteamNetworkingUtils();
	if (!utils) {
		return;
	}
	const QByteArray stunUtf8 = config.stunServers.toUtf8();
	utils->SetGlobalConfigValueString(k_ESteamNetworkingConfig_P2P_STUN_ServerList,
		stunUtf8.constData());
	utils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable,
		iceTransportFlags());
}

bool GnsPeerTransport::ensureP2PListenSocket() {
	if (p2pListenSocket != k_HSteamListenSocket_Invalid) {
		return true;
	}
	p2pListenSocket = SteamNetworkingSockets()->CreateListenSocketP2P(
		config.p2pVirtualPort, 0, nullptr);
	if (p2pListenSocket == k_HSteamListenSocket_Invalid) {
		qWarning() << "GNS: cannot create P2P listen socket";
		return false;
	}
	GnsRuntime::instance().registerListen(p2pListenSocket, this);
	return true;
}

bool GnsPeerTransport::start(const TransportConfig& newConfig) {
	if (running) {
		return true;
	}

	aliveToken = std::make_shared<bool>(true);
	config = newConfig;
	localId = Identity::peerId(config.identity.signPublicKey).toLatin1();
	if (localId.isEmpty()) {
		return false;
	}

	SteamNetworkingIdentity localIdentity;
	if (!gnsIdentityFromPeerId(localId, &localIdentity)) {
		qWarning() << "GNS: cannot derive identity from peer id";
		return false;
	}

	QString error;
	if (!GnsRuntime::instance().ensureStarted(&localIdentity, config.enableP2P, &error)) {
		qWarning() << "GNS is not available:" << error;
		return false;
	}

	const int attempts = config.listenPort != 0 ? 1 : 8;
	for (int attempt = 0; attempt < attempts; attempt++) {
		SteamNetworkingIPAddr address;
		address.Clear();
		address.m_port = config.listenPort != 0 ? config.listenPort : randomPort();

		listenSocket = SteamNetworkingSockets()->CreateListenSocketIP(address, 0, nullptr);
		if (listenSocket != k_HSteamListenSocket_Invalid) {
			SteamNetworkingIPAddr actual;
			port = SteamNetworkingSockets()->GetListenSocketAddress(listenSocket, &actual)
				? actual.m_port
				: address.m_port;
			break;
		}
	}

	if (listenSocket == k_HSteamListenSocket_Invalid) {
		qWarning() << "GNS: cannot create listen socket";
		return false;
	}

	if (config.enableP2P) {
		applyIceConfig();
		if (!ensureP2PListenSocket()) {
			SteamNetworkingSockets()->CloseListenSocket(listenSocket);
			listenSocket = k_HSteamListenSocket_Invalid;
			return false;
		}
	}

	discoveryEnabled = config.lanDiscovery;
	GnsRuntime::instance().registerListen(listenSocket, this);
	GnsRuntime::instance().addTransport(this);
	running = true;
	startDiscovery();
	return true;
}

void GnsPeerTransport::stop() {
	if (aliveToken) {
		*aliveToken = false;
	}
	if (!running) {
		return;
	}

	running = false;

	if (discovery) {
		discovery->stop();
		discovery.reset();
	}

	const auto allConnections = connections;
	connections.clear();
	const auto allPending = pending;
	pending.clear();

	for (const auto& connection : allConnections) {
		if (connection) {
			connection->disconnect(DisconnectReason::LocalRequest);
		}
	}
	for (const auto& connection : allPending) {
		if (connection) {
			connection->disconnect(DisconnectReason::LocalRequest);
		}
	}

	if (listenSocket != k_HSteamListenSocket_Invalid) {
		SteamNetworkingSockets()->CloseListenSocket(listenSocket);
		GnsRuntime::instance().unregisterListen(listenSocket);
		listenSocket = k_HSteamListenSocket_Invalid;
	}
	if (p2pListenSocket != k_HSteamListenSocket_Invalid) {
		SteamNetworkingSockets()->CloseListenSocket(p2pListenSocket);
		GnsRuntime::instance().unregisterListen(p2pListenSocket);
		p2pListenSocket = k_HSteamListenSocket_Invalid;
	}

	GnsRuntime::instance().removeTransport(this);
}

bool GnsPeerTransport::isRunning() const {
	return running;
}

PeerId GnsPeerTransport::localPeerId() const {
	return localId;
}

void GnsPeerTransport::setLanDiscoveryEnabled(bool enabled) {
	discoveryEnabled = enabled;
	config.lanDiscovery = enabled;
	config.discoveryAnnounce = enabled;
	if (!running) {
		return;
	}

	// Прослушивание маяков в LAN продолжает работать, пока включён сам GNS-транспорт:
	// флаг управляет только объявлением собственного узла другим.
	if (!discovery) {
		startDiscovery();
		return;
	}
	discovery->setAnnounceEnabled(enabled && config.discoveryAnnounce);
}

QVector<PeerInfo> GnsPeerTransport::discoveredPeers() const {
	if (!running || !discovery) {
		return {};
	}

	QVector<PeerInfo> result;
	for (const auto& peer : discovery->peers()) {
		if (peer.id != localId) {
			result.append(peer);
		}
	}
	return result;
}

void GnsPeerTransport::startDiscovery() {
	if (!running || discovery) {
		return;
	}

	LanDiscoveryConfig discoveryConfig;
	discoveryConfig.appId = config.appId;
	discoveryConfig.peerId = localId;
	discoveryConfig.displayName = config.displayName;
	discoveryConfig.appVersion = config.appVersion;
	discoveryConfig.listenPort = port;
	discoveryConfig.announce = discoveryEnabled && config.discoveryAnnounce;
	discoveryConfig.group = config.discoveryGroup;
	discoveryConfig.port = config.discoveryPort;
	discoveryConfig.announceIntervalMs = config.discoveryIntervalMs;
	discoveryConfig.peerTimeoutMs = config.discoveryTimeoutMs;
	discoveryConfig.onPeerDiscovered = [this](const PeerInfo& peer) {
		if (listener) {
			listener->onPeerDiscovered(peer);
		}
	};
	discoveryConfig.onPeerLost = [this](const PeerId& peer) {
		if (listener) {
			listener->onPeerLost(peer);
		}
	};
	discoveryConfig.onError = [this](const QString& error) {
		if (listener) {
			listener->onTransportError(QStringLiteral("discovery"), error);
		}
	};

	auto newDiscovery = std::make_unique<LanDiscovery>();
	QString error;
	if (!newDiscovery->start(discoveryConfig, &error)) {
		if (listener) {
			listener->onTransportError(QStringLiteral("discovery"), error);
		}
		return;
	}
	discovery = std::move(newDiscovery);
}

bool GnsPeerTransport::connectTo(const PeerInfo& peer, const QString& roomPassword) {
	if (!running || peer.id == localId || connections.contains(peer.id)) {
		return false;
	}

	QHostAddress targetAddress = peer.address;
	if (!targetAddress.isNull()) {
		const auto localAddresses = QNetworkInterface::allAddresses();
		if (localAddresses.contains(targetAddress)) {
			// Два экземпляра на одной машине: LAN-адрес может быть закрыт
			// файрволом, loopback работает всегда.
			targetAddress = QHostAddress::LocalHost;
		}
	}
	const bool hasDirectAddress = !targetAddress.isNull() && peer.port != 0;
	if (hasDirectAddress
		&& targetAddress.protocol() != QAbstractSocket::IPv4Protocol
		&& targetAddress.protocol() != QAbstractSocket::IPv6Protocol) {
		return false;
	}

	HSteamNetConnection connection = k_HSteamNetConnection_Invalid;
	if (hasDirectAddress) {
		SteamNetworkingIPAddr address;
		address.Clear();
		if (targetAddress.protocol() == QAbstractSocket::IPv4Protocol) {
			address.SetIPv4(targetAddress.toIPv4Address(), peer.port);
		}
		else {
			const QIPv6Address ipv6 = targetAddress.toIPv6Address();
			address.SetIPv6(reinterpret_cast<const uint8*>(ipv6.c), peer.port);
		}
		connection = SteamNetworkingSockets()->ConnectByIPAddress(address, 0, nullptr);
	}
	else if (config.enableP2P) {
		return connectP2PByIdentity(peer.id, roomPassword);
	}

	if (connection == k_HSteamNetConnection_Invalid) {
		return false;
	}

	auto connectionConfig = config;
	connectionConfig.role = PeerRole::Guest;
	if (!roomPassword.isEmpty()) {
		connectionConfig.roomPassword = roomPassword.toUtf8();
	}

	auto link = std::make_unique<GnsPeerLink>(connection, this);
	auto session = std::make_shared<PeerConnection>(connectionConfig, this);
	session->setLink(std::move(link));

	if (!peer.id.isEmpty()) {
		connections.insert(peer.id, session);
	}
	pending.insert(connection, session);
	session->startInitiator();
	return true;
}

void GnsPeerTransport::disconnect(const PeerId& peer, DisconnectReason reason) {
	const auto it = connections.find(peer);
	if (it == connections.end()) {
		return;
	}

	const auto session = it.value();
	connections.erase(it);
	if (session) {
		session->disconnect(reason);
	}
}

QVector<PeerSessionInfo> GnsPeerTransport::peers() const {
	QVector<PeerSessionInfo> result;
	for (const auto& connection : connections) {
		if (connection && connection->isConnected()) {
			result.append(connection->session());
		}
	}
	return result;
}

IPeerChannel* GnsPeerTransport::channel(const PeerId& peer, ChannelId id) {
	const auto it = connections.find(peer);
	return it == connections.end() ? nullptr : it.value()->channel(id);
}

const IPeerChannel* GnsPeerTransport::channel(const PeerId& peer, ChannelId id) const {
	const auto it = connections.constFind(peer);
	return it == connections.constEnd() ? nullptr : it.value()->channel(id);
}

void GnsPeerTransport::setListener(IPeerTransportListener* newListener) {
	listener = newListener;
}

TransportStats GnsPeerTransport::stats() const {
	TransportStats result;
	for (const auto& connection : connections) {
		if (!connection) {
			continue;
		}
		const auto stats = connection->stats();
		result.bytesSent += stats.bytesSent;
		result.bytesReceived += stats.bytesReceived;
		result.messagesSent += stats.messagesSent;
		result.messagesReceived += stats.messagesReceived;
		result.messagesDropped += stats.messagesDropped;
		result.peers += stats.peers;
	}
	return result;
}

int GnsPeerTransport::relayedConnectionCount() const {
	if (!SteamNetworkingSockets()) {
		return 0;
	}
	int count = 0;
	for (const auto& conn : connections) {
		auto* link = conn ? dynamic_cast<GnsPeerLink*>(conn->link()) : nullptr;
		if (!link || link->handle() == k_HSteamNetConnection_Invalid) {
			continue;
		}
		SteamNetConnectionInfo_t info;
		if (SteamNetworkingSockets()->GetConnectionInfo(link->handle(), &info)
			&& (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Relayed)) {
			count++;
		}
	}
	return count;
}

quint16 GnsPeerTransport::localPort() const {
	return port;
}

quint16 GnsPeerTransport::p2pVirtualPort() const {
	return p2pListenSocket != k_HSteamListenSocket_Invalid ? config.p2pVirtualPort : 0;
}

bool GnsPeerTransport::isP2PListening() const {
	return p2pListenSocket != k_HSteamListenSocket_Invalid;
}

void GnsPeerTransport::setStunServers(const QString& servers) {
	config.stunServers = servers;
	if (running) {
		applyIceConfig();
	}
}

bool GnsPeerTransport::setP2PEnabled(bool enabled) {
	if (!running) {
		config.enableP2P = enabled;
		return true;
	}
	if (enabled) {
		applyIceConfig();
		if (!ensureP2PListenSocket()) {
			return false;
		}
		config.enableP2P = true;
		return true;
	}
	config.enableP2P = false;
	if (p2pListenSocket != k_HSteamListenSocket_Invalid) {
		GnsRuntime::instance().unregisterListen(p2pListenSocket);
		SteamNetworkingSockets()->CloseListenSocket(p2pListenSocket);
		p2pListenSocket = k_HSteamListenSocket_Invalid;
	}
	return true;
}

bool GnsPeerTransport::connectP2PByIdentity(const PeerId& rawPeerId,
	const QString& roomPassword) {
	const PeerId peerId = normalizePeerId(rawPeerId);
	if (!running || peerId.isEmpty() || peerId == localId
		|| connections.contains(peerId)) {
		return false;
	}
	applyIceConfig();
	if (!ensureP2PListenSocket()) {
		return false;
	}
	config.enableP2P = true;

	SteamNetworkingIdentity remoteIdentity;
	if (!gnsIdentityFromPeerId(peerId, &remoteIdentity)) {
		return false;
	}

	auto* signaling = new CustomConnectionSignaling(aliveToken, this, peerId);
	SteamNetworkingConfigValue_t options[2];
	options[0].SetInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable,
		iceTransportFlags());
	const QByteArray stunUtf8 = config.stunServers.toUtf8();
	options[1].SetString(k_ESteamNetworkingConfig_P2P_STUN_ServerList,
		stunUtf8.constData());

	HSteamNetConnection connection = SteamNetworkingSockets()->ConnectP2PCustomSignaling(
		signaling, &remoteIdentity, config.p2pVirtualPort, 2, options);
	if (connection == k_HSteamNetConnection_Invalid) {
		return false;
	}

	auto connectionConfig = config;
	connectionConfig.role = PeerRole::Guest;
	if (!roomPassword.isEmpty()) {
		connectionConfig.roomPassword = roomPassword.toUtf8();
	}
	auto link = std::make_unique<GnsPeerLink>(connection, this);
	auto session = std::make_shared<PeerConnection>(connectionConfig, this);
	session->setLink(std::move(link));
	connections.insert(peerId, session);
	pending.insert(connection, session);
	session->startInitiator();
	return true;
}

bool GnsPeerTransport::receiveCustomSignal(const PeerId& senderPeer,
	const QByteArray& packet) {
	if (!running || packet.isEmpty()
		|| packet.size() > kMaxCustomSignalBytes || !isP2PListening()) {
		return false;
	}
	CustomSignalRecvContext context(this, normalizePeerId(senderPeer));
	return SteamNetworkingSockets()->ReceivedP2PCustomSignal(
		packet.constData(), packet.size(), &context);
}

void GnsPeerTransport::setCustomSignalCallback(
	std::function<void(const PeerId&, const QByteArray&)> callback) {
	customSignalCallback = std::move(callback);
}

void GnsPeerTransport::notifyCustomSignalPacket(const PeerId& remotePeer,
	const QByteArray& packet) {
	if (customSignalCallback) {
		customSignalCallback(remotePeer, packet);
	}
}

std::shared_ptr<bool> GnsPeerTransport::customSignalAliveToken() const {
	return aliveToken;
}

bool GnsPeerTransport::acceptIncoming(HSteamNetConnection) {
	if (!running) {
		return false;
	}

	const auto total = connections.size() + pending.size();
	return static_cast<quint32>(total) < config.maxPeers;
}

void GnsPeerTransport::createIncoming(HSteamNetConnection connection) {
	if (!running) {
		return;
	}

	auto connectionConfig = config;
	connectionConfig.role = PeerRole::Host;

	auto link = std::make_unique<GnsPeerLink>(connection, this);
	auto* linkPointer = link.get();
	auto session = std::make_shared<PeerConnection>(connectionConfig, this);
	session->setLink(std::move(link));
	linkPointer->setConnected();

	pending.insert(connection, session);
	session->startResponder();
}

void GnsPeerTransport::onPeerConnected(PeerConnection& connection,
	const HandshakeMessage&) {
	const auto session = connection.session();

	std::shared_ptr<PeerConnection> owned;
	for (auto pendingIt = pending.begin(); pendingIt != pending.end(); ++pendingIt) {
		if (pendingIt.value().get() == &connection) {
			owned = pendingIt.value();
			pending.erase(pendingIt);
			break;
		}
	}
	// Одновременное встречное подключение (glare): обе стороны могут открыть
	// соединение друг к другу. Оставляем одно по детерминированному правилу:
	// инициатор с меньшим peerId. Иначе обе стороны могут закрыть «лишние»
	// соединения и остаться без связи.
	std::shared_ptr<PeerConnection> duplicate;
	const auto existing = connections.find(session.id);
	if (existing != connections.end() && existing.value().get() != &connection) {
		duplicate = existing.value();
	}
	if (!duplicate) {
		for (auto pendingIt = pending.begin(); pendingIt != pending.end();
			++pendingIt) {
			if (pendingIt.value().get() != &connection
				&& pendingIt.value()->peerId() == session.id) {
				duplicate = pendingIt.value();
				pending.erase(pendingIt);
				break;
			}
		}
	}
	if (duplicate) {
		const bool localServer = config.capabilities
			.value(QStringLiteral("collab.server")).toBool();
		const bool remoteServer = connection.remoteHandshake().capabilities
			.value(QStringLiteral("collab.server")).toBool();
		bool keepCurrent = false;
		if (localServer != remoteServer) {
			// Сервер должен принять соединение клиента, а не навязывать своё:
			// иначе роли Host/Guest меняются местами и клиент не видит комнаты.
			keepCurrent = localServer
				? !connection.isInitiator() : connection.isInitiator();
		}
		else {
			keepCurrent = connection.isInitiator() == (localId < session.id);
		}
		if (!keepCurrent) {
			connection.disconnect(DisconnectReason::ProtocolError);
			return;
		}
		duplicate->disconnect(DisconnectReason::ProtocolError);
		connections.remove(session.id);
	}
	if (owned) {
		connections.insert(session.id, owned);
	}

	if (listener) {
		listener->onPeerConnected(session);
		for (const auto& channel : connection.negotiatedChannels()) {
			listener->onChannelOpened(session.id, channel);
		}
	}
}

void GnsPeerTransport::onPeerDisconnected(PeerConnection& connection,
	DisconnectReason reason) {
	const auto peer = connection.peerId();
	if (listener) {
		listener->onPeerDisconnected(peer, reason);
	}
	cleanupClosedLater();
}

void GnsPeerTransport::onConnectionMessage(PeerConnection& connection,
	ChannelId channel, const QByteArray& payload) {
	if (listener) {
		listener->onMessage(connection.peerId(), channel, payload);
	}
}

void GnsPeerTransport::onConnectionError(PeerConnection& connection,
	const QString& error) {
	if (listener) {
		listener->onTransportError(
			QStringLiteral("peer %1").arg(QString::fromLatin1(connection.peerId())),
			error);
	}
}

void GnsPeerTransport::cleanupClosedLater() {
	QTimer::singleShot(0, this, [this] {
		for (auto it = connections.begin(); it != connections.end();) {
			if (!it.value() || !it.value()->isConnected()) {
				it = connections.erase(it);
			}
			else {
				++it;
			}
		}
		for (auto it = pending.begin(); it != pending.end();) {
			if (!it.value() || !it.value()->isConnected()) {
				it = pending.erase(it);
			}
			else {
				++it;
			}
		}
	});
}
