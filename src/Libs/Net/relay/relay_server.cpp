#include "Libs/Net/relay/relay_server.h"
#include "Libs/Net/relay/relay_protocol.h"

#include <QTcpSocket>

#include <utility>

struct RelayServer::Client {
	QTcpSocket* socket = nullptr;
	QByteArray buffer;
	PeerId peerId;
	QByteArray appId;
	PeerId paired;
	bool registered = false;
};

RelayServer::RelayServer(QObject* parent)
	: QObject(parent) {
	QObject::connect(&server, &QTcpServer::newConnection, this,
		[this] { onNewConnection(); });
}

RelayServer::~RelayServer() {
	stop();
}

bool RelayServer::start(quint16 port) {
	if (server.isListening()) {
		stop();
	}
	if (!server.listen(QHostAddress::AnyIPv4, port)) {
		qWarning() << "RelayServer: cannot listen:" << server.errorString();
		return false;
	}
	return true;
}

void RelayServer::stop() {
	server.close();
	const auto clients = bySocket.values();
	for (auto* client : clients) {
		dropClient(client);
	}
	bySocket.clear();
	byPeer.clear();
}

bool RelayServer::isRunning() const {
	return server.isListening();
}

quint16 RelayServer::port() const {
	return server.serverPort();
}

int RelayServer::peerCount() const {
	return byPeer.size();
}

void RelayServer::onNewConnection() {
	while (server.hasPendingConnections()) {
		auto* socket = server.nextPendingConnection();
		auto* client = new Client;
		client->socket = socket;
		bySocket.insert(socket, client);

		QObject::connect(socket, &QTcpSocket::readyRead, this,
			[this, client] { readClient(client); });
		QObject::connect(socket, &QTcpSocket::disconnected, this,
			[this, client] { dropClient(client); });
	}
}

void RelayServer::readClient(Client* client) {
	if (!client || !client->socket) {
		return;
	}

	client->buffer.append(client->socket->readAll());
	if (client->buffer.size() > 2 * 1024 * 1024) {
		dropClient(client, QStringLiteral("Слишком большой буфер релея."));
		return;
	}

	while (!client->buffer.isEmpty()) {
		RelayFrame frame;
		int consumed = 0;
		QString error;
		if (!decodeRelayFrame(client->buffer, &frame, &consumed, &error)) {
			if (!error.isEmpty()) {
				dropClient(client, error);
			}
			return;
		}

		client->buffer.remove(0, consumed);
		auto* socket = client->socket;
		handleFrame(client, frame);
		if (!bySocket.contains(socket)) {
			return;
		}
	}
}

void RelayServer::handleFrame(Client* client, const RelayFrame& frame) {
	if (!client) {
		return;
	}

	if (frame.type == RelayFrameType::Hello) {
		if (client->registered) {
			dropClient(client, QStringLiteral("Повторный Hello."));
			return;
		}
		if (frame.peer.isEmpty() || frame.appId.isEmpty()) {
			dropClient(client, QStringLiteral("Hello без peerId или appId."));
			return;
		}
		if (byPeer.contains(frame.peer)) {
			dropClient(client, QStringLiteral("peerId уже зарегистрирован."));
			return;
		}

		client->peerId = frame.peer;
		client->appId = frame.appId;
		client->registered = true;
		byPeer.insert(client->peerId, client);

		RelayFrame ack;
		ack.type = RelayFrameType::HelloAck;
		send(client, ack);
		return;
	}

	if (!client->registered) {
		dropClient(client, QStringLiteral("Кадр до Hello."));
		return;
	}

	if (frame.type == RelayFrameType::Connect) {
		if (frame.peer == client->peerId) {
			dropClient(client, QStringLiteral("Нельзя подключиться к себе."));
			return;
		}
		auto* target = byPeer.value(frame.peer, nullptr);
		if (!target) {
			RelayFrame error;
			error.type = RelayFrameType::Error;
			error.message = QStringLiteral("Пир не найден в релее.");
			send(client, error);
			return;
		}
		if (target->appId != client->appId) {
			RelayFrame error;
			error.type = RelayFrameType::Error;
			error.message = QStringLiteral("Разные appId у пиров.");
			send(client, error);
			return;
		}
		if (!client->paired.isEmpty() || !target->paired.isEmpty()) {
			RelayFrame error;
			error.type = RelayFrameType::Error;
			error.message = QStringLiteral("Пир уже занят другим соединением.");
			send(client, error);
			return;
		}

		client->paired = target->peerId;
		target->paired = client->peerId;

		RelayFrame incoming;
		incoming.type = RelayFrameType::Incoming;
		incoming.peer = client->peerId;
		send(target, incoming);

		RelayFrame connected;
		connected.type = RelayFrameType::Connected;
		connected.peer = target->peerId;
		send(client, connected);
		return;
	}

	if (!client->paired.isEmpty()) {
		auto* target = byPeer.value(client->paired, nullptr);

		if (frame.type == RelayFrameType::Data) {
			if (!target) {
				unpair(client);
				return;
			}
			RelayFrame data;
			data.type = RelayFrameType::Data;
			data.peer = client->peerId;
			data.payload = frame.payload;
			send(target, data);
			return;
		}

		if (frame.type == RelayFrameType::Close) {
			if (target) {
				RelayFrame close;
				close.type = RelayFrameType::Close;
				close.peer = client->peerId;
				send(target, close);
			}
			unpair(client);
			return;
		}
	}
}

void RelayServer::send(Client* client, const RelayFrame& frame) {
	if (!client || !client->socket
		|| client->socket->state() != QAbstractSocket::ConnectedState) {
		return;
	}
	client->socket->write(encodeRelayFrame(frame));
}

void RelayServer::unpair(Client* client) {
	if (!client || client->paired.isEmpty()) {
		return;
	}

	auto* other = byPeer.value(client->paired, nullptr);
	client->paired.clear();
	if (other && other->paired == client->peerId) {
		other->paired.clear();
	}
}

void RelayServer::dropClient(Client* client, const QString& error) {
	if (!client) {
		return;
	}
	if (!bySocket.contains(client->socket)) {
		return;
	}

	if (!error.isEmpty() && client->socket) {
		RelayFrame frame;
		frame.type = RelayFrameType::Error;
		frame.message = error;
		send(client, frame);
	}

	if (!client->paired.isEmpty()) {
		if (auto* other = byPeer.value(client->paired, nullptr)) {
			RelayFrame close;
			close.type = RelayFrameType::Close;
			close.peer = client->peerId;
			send(other, close);
		}
	}
	unpair(client);

	bySocket.remove(client->socket);
	if (!client->peerId.isEmpty() && byPeer.value(client->peerId) == client) {
		byPeer.remove(client->peerId);
	}

	client->socket->disconnect(this);
	client->socket->deleteLater();
	delete client;
}
