#include "Content/CollabModule/services/collab_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Collab/collab_session.h"
#include "Libs/Net/gns/gns_peer_transport.h"

#include <QDateTime>
#include <QHostAddress>
#include <QUuid>

#include <utility>

namespace {

constexpr auto kAppId = "redcomplex.tools";

QString defaultReplicaId() {
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool parseAddress(const QString& address, QHostAddress* host, quint16* port,
	QString* error) {
	const auto trimmed = address.trimmed();
	const int separator = trimmed.lastIndexOf(QLatin1Char(':'));
	if (separator <= 0 || separator == trimmed.size() - 1) {
		if (error) {
			*error = QStringLiteral("Адрес должен быть в формате host:port.");
		}
		return false;
	}

	bool portOk = false;
	const auto parsedPort = trimmed.mid(separator + 1).toUShort(&portOk);
	if (!portOk || parsedPort == 0) {
		if (error) {
			*error = QStringLiteral("Некорректный порт в адресе.");
		}
		return false;
	}

	QHostAddress parsedHost;
	if (!parsedHost.setAddress(trimmed.left(separator))) {
		if (error) {
			*error = QStringLiteral("Некорректный адрес хоста.");
		}
		return false;
	}

	*host = parsedHost;
	*port = parsedPort;
	return true;
}

} // namespace

CollabService::CollabService(UsersService* users, QObject* parent)
	: QObject(parent)
	, users(users)
	, textReplica(std::make_unique<TextReplica>(defaultReplicaId()))
	, boardReplica(std::make_unique<WhiteboardReplica>(textReplica->replicaId())) {
	localReplicaId = textReplica->replicaId();

	textReplica->setChangedCallback([this] { emit textChanged(); });
	boardReplica->setChangedCallback([this] { emit boardChanged(); });
}

CollabService::~CollabService() {
	leave();
}

bool CollabService::host(quint16 port, const QString& roomPassword, QString* error) {
	if (!ensureTransport(port, roomPassword, true, error)) {
		return false;
	}

	hosting = true;
	emit statusChanged();
	return true;
}

bool CollabService::join(const QString& address, const QString& roomPassword,
	QString* error) {
	QHostAddress hostAddress;
	quint16 port = 0;
	if (!parseAddress(address, &hostAddress, &port, error)) {
		return false;
	}
	if (!ensureTransport(0, roomPassword, false, error)) {
		return false;
	}

	hosting = false;
	PeerInfo peer;
	peer.address = hostAddress;
	peer.port = port;
	peer.appId = QByteArray(kAppId);
	if (!transport->connectTo(peer, roomPassword)) {
		if (error) {
			*error = QStringLiteral("Не удалось начать подключение к %1:%2.")
				.arg(hostAddress.toString()).arg(port);
		}
		detachTransport();
		return false;
	}

	emit statusChanged();
	return true;
}

void CollabService::leave() {
	detachTransport();
}

bool CollabService::isActive() const {
	return transport && transport->isRunning();
}

bool CollabService::isHosting() const {
	return hosting;
}

PeerId CollabService::localPeerId() const {
	if (transport) {
		return transport->localPeerId();
	}
	if (users && users->identityCard()) {
		return Identity::peerId(users->identityCard()->signPublicKey).toLatin1();
	}
	return {};
}

quint16 CollabService::localPort() const {
	return transport ? transport->localPort() : 0;
}

QVector<PeerSessionInfo> CollabService::peers() const {
	return transport ? transport->peers() : QVector<PeerSessionInfo>{};
}

QVector<PeerInfo> CollabService::discoveredPeers() const {
	return transport ? transport->discoveredPeers() : QVector<PeerInfo>{};
}

QVector<CollabPresence> CollabService::presence() const {
	QVector<CollabPresence> result;
	for (const auto& value : presences) {
		result.append(value);
	}
	return result;
}

TextReplica* CollabService::text() const {
	return textReplica.get();
}

WhiteboardReplica* CollabService::board() const {
	return boardReplica.get();
}

void CollabService::insertText(int index, const QString& value) {
	const auto characters = textReplica->insertLocal(index, value);
	broadcastTextInsert(characters);
}

void CollabService::removeText(int index, int count) {
	const auto ids = textReplica->removeLocal(index, count);
	broadcastTextDelete(ids);
}

CollabShape CollabService::addStroke(const QVector<QPointF>& points,
	const QString& color, double width) {
	const auto shape = boardReplica->addLocal(QStringLiteral("stroke"), points, color, width);
	broadcastBoardUpsert(shape);
	return shape;
}

void CollabService::clearBoard() {
	const auto shapes = boardReplica->shapes();
	for (const auto& shape : shapes) {
		if (boardReplica->removeLocal(shape.id)) {
			for (const auto& session : sessions) {
				session->sendBoardRemove(shape.id);
			}
		}
	}
}

void CollabService::updatePresence(int cursor) {
	CollabPresence value;
	value.peerId = QString::fromLatin1(localPeerId());
	value.name = users ? users->currentDisplayName() : QString();
	value.cursor = cursor;
	value.color = QStringLiteral("#61afef");

	presences.insert(localPeerId(), value);
	for (const auto& session : sessions) {
		session->sendPresence(value);
	}
	emit presenceChanged();
}

void CollabService::onPeerDiscovered(const PeerInfo&) {
	emit statusChanged();
}

void CollabService::onPeerLost(const PeerId&) {
	emit statusChanged();
}

void CollabService::onPeerConnected(const PeerSessionInfo& peer) {
	auto session = std::make_shared<CollabSession>(QString::fromLatin1(peer.id),
		peer.displayName, textReplica.get(), boardReplica.get());

	const auto remote = peer.id;
	session->setSendFunction([this, remote](ChannelId channel,
		const QByteArray& payload) {
		auto* peerChannel = transport ? transport->channel(remote, channel) : nullptr;
		if (!peerChannel) {
			return false;
		}
		return peerChannel->send(payload) == SendStatus::Ok;
	});
	session->presenceReceived = [this, peer](const CollabPresence& value) {
		presences.insert(peer.id, value);
		emit presenceChanged();
	};
	session->start();

	sessions.insert(peer.id, session);
	emit statusChanged();
}

void CollabService::onPeerDisconnected(const PeerId& peer, DisconnectReason) {
	sessions.remove(peer);
	presences.remove(peer);
	emit statusChanged();
}

void CollabService::onChannelOpened(const PeerId&, const ChannelSpec&) {
}

void CollabService::onMessage(const PeerId& peer, ChannelId channel,
	const QByteArray& payload) {
	const auto it = sessions.find(peer);
	if (it != sessions.end()) {
		it->get()->onChannelData(channel, payload);
	}
}

void CollabService::onTransportError(const QString& context, const QString& message) {
	const auto text = context.isEmpty()
		? message
		: QStringLiteral("%1: %2").arg(context, message);
	emit errorOccurred(text);
}

bool CollabService::ensureTransport(quint16 port, const QString& roomPassword,
	bool asHost, QString* error) {
	if (!users || !users->isAuthenticated() || !users->identityCard()) {
		if (error) {
			*error = QStringLiteral("Сначала войдите в профиль: нужна карточка пользователя.");
		}
		return false;
	}

	if (transport) {
		detachTransport();
	}

	transport = std::make_unique<GnsPeerTransport>();
	transport->setListener(this);
	password = roomPassword;

	const auto config = buildConfig(asHost ? port : 0, roomPassword);
	if (!transport->start(config)) {
		if (error) {
			*error = QStringLiteral("Не удалось запустить сетевой транспорт.");
		}
		transport.reset();
		return false;
	}

	if (transport->localPeerId() != localReplicaId.toLatin1()) {
		localReplicaId = QString::fromLatin1(transport->localPeerId());
		textReplica->setReplicaId(localReplicaId);
		boardReplica->setReplicaId(localReplicaId);
	}
	return true;
}

TransportConfig CollabService::buildConfig(quint16 port,
	const QString& roomPassword) const {
	TransportConfig config;
	config.appId = QByteArray(kAppId);
	config.displayName = users ? users->currentDisplayName() : QString();
	config.listenPort = port;
	config.lanDiscovery = true;
	config.features = { QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") };
	config.channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
		{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
	};
	config.roomPassword = roomPassword.toUtf8();

	if (users) {
		if (const auto card = users->identityCard()) {
			config.identity = *card;
			config.signTranscript = [service = users](const QByteArray& transcript) {
				return service->signMessage(transcript);
			};
		}
	}
	return config;
}

void CollabService::broadcastTextInsert(const QVector<CollabTextChar>& characters) {
	if (characters.isEmpty()) {
		return;
	}
	for (const auto& session : sessions) {
		session->sendTextInsert(characters);
	}
}

void CollabService::broadcastTextDelete(const QVector<CollabCharId>& ids) {
	if (ids.isEmpty()) {
		return;
	}
	for (const auto& session : sessions) {
		session->sendTextDelete(ids);
	}
}

void CollabService::broadcastBoardUpsert(const CollabShape& shape) {
	for (const auto& session : sessions) {
		session->sendBoardUpsert(shape);
	}
}

void CollabService::detachTransport() {
	if (!transport) {
		hosting = false;
		return;
	}

	sessions.clear();
	presences.clear();
	transport->stop();
	transport.reset();
	hosting = false;
	password.clear();
	emit statusChanged();
}
