#include "Libs/Net/relay/relay_transport.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/relay/relay_peer_link.h"
#include "Libs/Net/relay/relay_protocol.h"

#include <QTimer>

RelayTransport::RelayTransport(QObject* parent)
	: QObject(parent) {
	QObject::connect(&socket, &QTcpSocket::connected, this,
		[this] { handleSocketConnected(); });
	QObject::connect(&socket, &QTcpSocket::disconnected, this,
		[this] { handleSocketDisconnected(); });
	QObject::connect(&socket, &QTcpSocket::readyRead, this,
		[this] { readSocket(); });
}

RelayTransport::~RelayTransport() {
	stop();
}

bool RelayTransport::start(const TransportConfig& newConfig) {
	if (started) {
		return true;
	}

	config = newConfig;
	localId = Identity::peerId(config.identity.signPublicKey).toLatin1();
	if (localId.isEmpty() || config.relayPort == 0 || config.relayAddress.isNull()) {
		return false;
	}

	started = true;
	registered = false;
	buffer.clear();
	socket.connectToHost(config.relayAddress, config.relayPort);
	return true;
}

void RelayTransport::stop() {
	started = false;
	registered = false;
	socket.abort();

	const auto allConnections = connections;
	connections.clear();
	links.clear();
	for (const auto& connection : allConnections) {
		if (connection) {
			connection->disconnect(DisconnectReason::LocalRequest);
		}
	}
}

bool RelayTransport::isRunning() const {
	return started;
}

quint16 RelayTransport::localPort() const {
	return 0;
}

PeerId RelayTransport::localPeerId() const {
	return localId;
}

void RelayTransport::setLanDiscoveryEnabled(bool) {
}

QVector<PeerInfo> RelayTransport::discoveredPeers() const {
	return {};
}

bool RelayTransport::connectTo(const PeerInfo& peer, const QString& roomPassword) {
	if (!started || !registered || peer.id == localId || peer.id.isEmpty()
		|| connections.contains(peer.id)) {
		return false;
	}

	createSession(peer.id, PeerRole::Guest, true, roomPassword.toUtf8());

	RelayFrame connect;
	connect.type = RelayFrameType::Connect;
	connect.peer = peer.id;
	sendFrame(connect);
	return true;
}

void RelayTransport::disconnect(const PeerId& peer, DisconnectReason reason) {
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

QVector<PeerSessionInfo> RelayTransport::peers() const {
	QVector<PeerSessionInfo> result;
	for (const auto& connection : connections) {
		if (connection && connection->isConnected()) {
			result.append(connection->session());
		}
	}
	return result;
}

IPeerChannel* RelayTransport::channel(const PeerId& peer, ChannelId id) {
	const auto it = connections.find(peer);
	return it == connections.end() ? nullptr : it.value()->channel(id);
}

const IPeerChannel* RelayTransport::channel(const PeerId& peer, ChannelId id) const {
	const auto it = connections.constFind(peer);
	return it == connections.constEnd() ? nullptr : it.value()->channel(id);
}

void RelayTransport::setListener(IPeerTransportListener* newListener) {
	listener = newListener;
}

TransportStats RelayTransport::stats() const {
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

bool RelayTransport::isRegistered() const {
	return registered;
}

quint16 RelayTransport::relayPort() const {
	return config.relayPort;
}

void RelayTransport::sendData(const PeerId& peer, const QByteArray& data) {
	if (!registered) {
		return;
	}
	RelayFrame frame;
	frame.type = RelayFrameType::Data;
	frame.peer = peer;
	frame.payload = data;
	sendFrame(frame);
}

void RelayTransport::sendClose(const PeerId& peer) {
	if (!registered) {
		return;
	}
	RelayFrame frame;
	frame.type = RelayFrameType::Close;
	frame.peer = peer;
	sendFrame(frame);
}

void RelayTransport::removeLink(const PeerId& peer) {
	links.remove(peer);
}

void RelayTransport::onPeerConnected(PeerConnection& connection,
	const HandshakeMessage&) {
	const auto session = connection.session();
	std::shared_ptr<PeerConnection> owned;
	for (auto it = connections.begin(); it != connections.end(); ++it) {
		if (it.value().get() == &connection) {
			owned = it.value();
			break;
		}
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

void RelayTransport::onPeerDisconnected(PeerConnection& connection,
	DisconnectReason reason) {
	if (listener) {
		listener->onPeerDisconnected(connection.peerId(), reason);
	}
	cleanupClosedLater();
}

void RelayTransport::onConnectionMessage(PeerConnection& connection,
	ChannelId channel, const QByteArray& payload) {
	if (listener) {
		listener->onMessage(connection.peerId(), channel, payload);
	}
}

void RelayTransport::onConnectionError(PeerConnection& connection,
	const QString& error) {
	if (listener) {
		listener->onTransportError(
			QStringLiteral("peer %1").arg(QString::fromLatin1(connection.peerId())),
			error);
	}
}

void RelayTransport::handleSocketConnected() {
	RelayFrame hello;
	hello.type = RelayFrameType::Hello;
	hello.peer = localId;
	hello.appId = config.appId;
	sendFrame(hello);
}

void RelayTransport::handleSocketDisconnected() {
	registered = false;
	started = false;
	failAll(QStringLiteral("Соединение с релеем потеряно."));
}

void RelayTransport::readSocket() {
	buffer.append(socket.readAll());
	if (buffer.size() > 2 * 1024 * 1024) {
		failAll(QStringLiteral("Слишком большой буфер релея."));
		return;
	}

	while (!buffer.isEmpty()) {
		RelayFrame frame;
		int consumed = 0;
		QString error;
		if (!decodeRelayFrame(buffer, &frame, &consumed, &error)) {
			if (!error.isEmpty()) {
				failAll(error);
			}
			return;
		}
		buffer.remove(0, consumed);
		handleFrame(frame);
		if (!started) {
			return;
		}
	}
}

void RelayTransport::handleFrame(const RelayFrame& frame) {
	switch (frame.type) {
	case RelayFrameType::HelloAck:
		registered = true;
		break;
	case RelayFrameType::Incoming:
		if (!connections.contains(frame.peer)) {
			createSession(frame.peer, PeerRole::Host, false);
		}
		break;
	case RelayFrameType::Connected: {
		const auto link = links.value(frame.peer, nullptr);
		if (link) {
			link->setConnected();
		}
		break;
	}
	case RelayFrameType::Data: {
		const auto link = links.value(frame.peer, nullptr);
		if (link) {
			link->deliver(frame.payload);
		}
		break;
	}
	case RelayFrameType::Close: {
		const auto link = links.value(frame.peer, nullptr);
		if (link) {
			link->notifyClosed();
		}
		cleanupClosedLater();
		break;
	}
	case RelayFrameType::Error:
		if (listener) {
			listener->onTransportError(QStringLiteral("relay"), frame.message);
		}
		break;
	case RelayFrameType::Hello:
	case RelayFrameType::Connect:
		break;
	}
}

void RelayTransport::sendFrame(const RelayFrame& frame) {
	if (!started || socket.state() != QAbstractSocket::ConnectedState) {
		return;
	}
	socket.write(encodeRelayFrame(frame));
}

void RelayTransport::createSession(const PeerId& peer, PeerRole role, bool initiator,
	const QByteArray& roomPassword) {
	auto connectionConfig = config;
	connectionConfig.role = role;
	if (initiator && !roomPassword.isEmpty()) {
		connectionConfig.roomPassword = roomPassword;
	}

	auto link = std::make_unique<RelayPeerLink>(this, peer);
	auto* linkPointer = link.get();
	auto connection = std::make_shared<PeerConnection>(connectionConfig, this);
	connection->setLink(std::move(link));
	links.insert(peer, linkPointer);
	connections.insert(peer, connection);

	if (!initiator) {
		linkPointer->setConnected();
		connection->startResponder();
	}
	else {
		connection->startInitiator();
	}
}

void RelayTransport::cleanupClosedLater() {
	QTimer::singleShot(0, this, [this] {
		for (auto it = connections.begin(); it != connections.end();) {
			if (!it.value() || !it.value()->isConnected()) {
				it = connections.erase(it);
			}
			else {
				++it;
			}
		}
	});
}

void RelayTransport::failAll(const QString& error) {
	if (listener) {
		listener->onTransportError(QStringLiteral("relay"), error);
	}
	const auto allLinks = links.values();
	links.clear();
	for (auto* link : allLinks) {
		if (link) {
			link->notifyClosed();
		}
	}
	cleanupClosedLater();
}
