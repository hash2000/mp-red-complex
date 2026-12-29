#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/loopback/loopback_link.h"

#include <QTimer>

LoopbackTransport::LoopbackTransport(LoopbackNetwork* network, QObject* parent)
	: QObject(parent)
	, network(network) {
}

LoopbackTransport::~LoopbackTransport() {
	stop();
}

bool LoopbackTransport::start(const TransportConfig& newConfig) {
	if (running) {
		return true;
	}
	if (!network) {
		return false;
	}

	config = newConfig;
	if (config.channels.isEmpty()) {
		config.channels = {
			{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
			{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
			{ 2, QStringLiteral("assets"), Reliability::Reliable, 256 * 1024 },
		};
	}

	localId = Identity::peerId(config.identity.signPublicKey).toLatin1();
	if (localId.isEmpty()) {
		return false;
	}

	port = config.listenPort != 0 ? config.listenPort : network->nextPort();
	discoveryEnabled = config.lanDiscovery;
	running = true;
	network->add(this);
	return true;
}

void LoopbackTransport::stop() {
	if (!running) {
		return;
	}

	running = false;

	const auto active = connections;
	connections.clear();
	for (const auto& connection : active) {
		if (connection) {
			connection->disconnect(DisconnectReason::LocalRequest);
		}
	}

	if (network) {
		network->remove(this);
	}
}

bool LoopbackTransport::isRunning() const {
	return running;
}

quint16 LoopbackTransport::localPort() const {
	return running ? port : 0;
}

PeerId LoopbackTransport::localPeerId() const {
	return localId;
}

void LoopbackTransport::setLanDiscoveryEnabled(bool enabled) {
	discoveryEnabled = enabled;
}

QVector<PeerInfo> LoopbackTransport::discoveredPeers() const {
	QVector<PeerInfo> result;
	if (!running || !discoveryEnabled || !network) {
		return result;
	}

	for (const auto* transport : network->transports()) {
		if (!transport || transport == this) {
			continue;
		}
		result.append(transport->peerInfo());
	}
	return result;
}

bool LoopbackTransport::connectTo(const PeerInfo& peer, const QString& roomPassword) {
	if (!running || !network || peer.id == localId) {
		return false;
	}

	auto* target = peer.id.isEmpty() ? nullptr : network->find(peer.id);
	if (!target && peer.port != 0) {
		for (auto* candidate : network->transports()) {
			if (candidate && candidate != this && candidate->isRunning()
				&& candidate->localPort() == peer.port) {
				target = candidate;
				break;
			}
		}
	}
	if (!target || !target->isRunning() || target == this) {
		return false;
	}
	const PeerId targetId = target->localPeerId();

	if (connections.contains(targetId) || target->connections.contains(localId)) {
		return false;
	}
	if (static_cast<quint32>(connections.size()) >= config.maxPeers
		|| static_cast<quint32>(target->connections.size()) >= target->config.maxPeers) {
		return false;
	}

	auto initiatorLink = std::make_unique<LoopbackLink>();
	auto responderLink = std::make_unique<LoopbackLink>();
	initiatorLink->connectTo(responderLink.get());
	responderLink->connectTo(initiatorLink.get());

	auto initiatorConfig = config;
	initiatorConfig.role = PeerRole::Guest;
	if (!roomPassword.isEmpty()) {
		initiatorConfig.roomPassword = roomPassword.toUtf8();
	}

	auto responderConfig = target->config;
	responderConfig.role = PeerRole::Host;

	auto initiator = std::make_shared<PeerConnection>(initiatorConfig, this);
	auto responder = std::make_shared<PeerConnection>(responderConfig, target);

	initiator->setLink(std::move(initiatorLink));
	responder->setLink(std::move(responderLink));

	connections.insert(targetId, initiator);
	target->connections.insert(localId, responder);

	initiator->startInitiator();
	responder->startResponder();
	return true;
}

void LoopbackTransport::disconnect(const PeerId& peer, DisconnectReason reason) {
	const auto it = connections.find(peer);
	if (it == connections.end()) {
		return;
	}

	const auto connection = it.value();
	connections.erase(it);
	if (connection) {
		connection->disconnect(reason);
	}
}

QVector<PeerSessionInfo> LoopbackTransport::peers() const {
	QVector<PeerSessionInfo> result;
	for (const auto& connection : connections) {
		if (connection && connection->isConnected()) {
			auto info = connection->session();
			info.address = QHostAddress::LocalHost;
			if (network) {
				if (const auto* remote = network->find(connection->peerId())) {
					info.port = remote->localPort();
				}
			}
			result.append(info);
		}
	}
	return result;
}

IPeerChannel* LoopbackTransport::channel(const PeerId& peer, ChannelId id) {
	const auto it = connections.find(peer);
	return it == connections.end() ? nullptr : it.value()->channel(id);
}

const IPeerChannel* LoopbackTransport::channel(const PeerId& peer, ChannelId id) const {
	const auto it = connections.constFind(peer);
	return it == connections.constEnd() ? nullptr : it.value()->channel(id);
}

void LoopbackTransport::setListener(IPeerTransportListener* newListener) {
	listener = newListener;
}

TransportStats LoopbackTransport::stats() const {
	TransportStats result;
	for (const auto& connection : connections) {
		if (!connection) {
			continue;
		}
		const auto connectionStats = connection->stats();
		result.bytesSent += connectionStats.bytesSent;
		result.bytesReceived += connectionStats.bytesReceived;
		result.messagesSent += connectionStats.messagesSent;
		result.messagesReceived += connectionStats.messagesReceived;
		result.messagesDropped += connectionStats.messagesDropped;
		result.peers += connectionStats.peers;
	}
	return result;
}

PeerInfo LoopbackTransport::peerInfo() const {
	PeerInfo info;
	info.id = localId;
	info.displayName = config.displayName;
	info.address = QHostAddress::LocalHost;
	info.port = port;
	info.appId = config.appId;
	info.version = config.appVersion;
	return info;
}

const TransportConfig& LoopbackTransport::transportConfig() const {
	return config;
}

void LoopbackTransport::onPeerConnected(PeerConnection& connection,
	const HandshakeMessage&) {
	const auto session = connection.session();

	if (listener) {
		listener->onPeerConnected(session);
		for (const auto& channel : connection.negotiatedChannels()) {
			listener->onChannelOpened(session.id, channel);
		}
	}
}

void LoopbackTransport::onPeerDisconnected(PeerConnection& connection,
	DisconnectReason reason) {
	const auto peer = connection.peerId();
	if (listener) {
		listener->onPeerDisconnected(peer, reason);
	}
	removeConnectionLater(peer);
}

void LoopbackTransport::onConnectionMessage(PeerConnection& connection,
	ChannelId channel, const QByteArray& payload) {
	if (listener) {
		listener->onMessage(connection.peerId(), channel, payload);
	}
}

void LoopbackTransport::onConnectionError(PeerConnection& connection,
	const QString& error) {
	if (listener) {
		listener->onTransportError(
			QStringLiteral("peer %1").arg(QString::fromLatin1(connection.peerId())),
			error);
	}
}

void LoopbackTransport::removeConnectionLater(const PeerId& peer) {
	QTimer::singleShot(0, this, [this, peer] {
		connections.remove(peer);
	});
}
