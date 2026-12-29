#include "Libs/Net/gns/gns_peer_transport.h"
#include "Libs/Net/gns/gns_peer_link.h"
#include "Libs/Net/gns/gns_runtime.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/i_peer_transport_listener.h"

#include <QAbstractSocket>
#include <QDebug>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QTimer>

#include <steam/steamnetworkingtypes.h>

namespace {

constexpr quint16 kMinPort = 49152;
constexpr quint16 kMaxPort = 65000;

quint16 randomPort() {
	return static_cast<quint16>(kMinPort
		+ QRandomGenerator::global()->bounded(kMaxPort - kMinPort));
}

} // namespace

GnsPeerTransport::GnsPeerTransport(QObject* parent)
	: QObject(parent) {
}

GnsPeerTransport::~GnsPeerTransport() {
	stop();
}

bool GnsPeerTransport::start(const TransportConfig& newConfig) {
	if (running) {
		return true;
	}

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
		p2pListenSocket = SteamNetworkingSockets()->CreateListenSocketP2P(
			config.p2pVirtualPort, 0, nullptr);
		if (p2pListenSocket == k_HSteamListenSocket_Invalid) {
			SteamNetworkingSockets()->CloseListenSocket(listenSocket);
			listenSocket = k_HSteamListenSocket_Invalid;
			qWarning() << "GNS: cannot create P2P listen socket";
			return false;
		}
		GnsRuntime::instance().registerListen(p2pListenSocket, this);
	}

	discoveryEnabled = config.lanDiscovery;
	GnsRuntime::instance().registerListen(listenSocket, this);
	GnsRuntime::instance().addTransport(this);
	running = true;
	startDiscovery();
	return true;
}

void GnsPeerTransport::stop() {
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
	if (!running) {
		return;
	}

	if (!enabled) {
		if (discovery) {
			discovery->stop();
			discovery.reset();
		}
		return;
	}
	startDiscovery();
}

QVector<PeerInfo> GnsPeerTransport::discoveredPeers() const {
	if (!running || !discoveryEnabled || !discovery) {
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
	if (!running || discovery || !discoveryEnabled || !config.lanDiscovery) {
		return;
	}

	LanDiscoveryConfig discoveryConfig;
	discoveryConfig.appId = config.appId;
	discoveryConfig.peerId = localId;
	discoveryConfig.displayName = config.displayName;
	discoveryConfig.appVersion = config.appVersion;
	discoveryConfig.listenPort = port;
	discoveryConfig.announce = config.discoveryAnnounce;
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
		SteamNetworkingIdentity remoteIdentity;
		if (!gnsIdentityFromPeerId(peer.id, &remoteIdentity)) {
			return false;
		}
		connection = SteamNetworkingSockets()->ConnectP2P(remoteIdentity,
			config.p2pVirtualPort, 0, nullptr);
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

quint16 GnsPeerTransport::localPort() const {
	return port;
}

quint16 GnsPeerTransport::p2pVirtualPort() const {
	return p2pListenSocket != k_HSteamListenSocket_Invalid ? config.p2pVirtualPort : 0;
}

bool GnsPeerTransport::isP2PListening() const {
	return p2pListenSocket != k_HSteamListenSocket_Invalid;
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
