#include "Content/CollabModule/services/collab_service.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/collab_session.h"
#include "Libs/Net/i_peer_channel.h"

#include <QDateTime>
#include <QUuid>

#include <utility>

namespace {

QString defaultReplicaId() {
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

struct CollabService::Private {
	UsersService* users = nullptr;
	CollabNetworkService* network = nullptr;
	std::unique_ptr<TextReplica> textReplica;
	std::unique_ptr<WhiteboardReplica> boardReplica;
	QHash<PeerId, std::shared_ptr<CollabSession>> sessions;
	QHash<PeerId, CollabPresence> presences;
	QString localReplicaId;
	bool hosting = false;
};

CollabService::CollabService(UsersService* users, CollabNetworkService* network,
	QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->users = users;
	d->network = network;
	d->textReplica = std::make_unique<TextReplica>(defaultReplicaId());
	d->boardReplica = std::make_unique<WhiteboardReplica>(
		d->textReplica->replicaId());
	d->localReplicaId = d->textReplica->replicaId();

	d->textReplica->setChangedCallback([this] { emit textChanged(); });
	d->boardReplica->setChangedCallback([this] { emit boardChanged(); });

	if (d->network) {
		// Сеть может быть разрушена раньше службы (порядок в ServicesRegistry
		// не определён); обнуляем указатель, чтобы методы не обращались к
		// разрушенному объекту.
		connect(d->network, &QObject::destroyed, this,
			[this] { d->network = nullptr; });
		connect(d->network, &CollabNetworkService::statusChanged, this,
			[this] {
				syncReplicaId();
				emit statusChanged();
			});
		connect(d->network, &CollabNetworkService::peersChanged, this,
			&CollabService::statusChanged);
		connect(d->network, &CollabNetworkService::peerConnected, this,
			&CollabService::onPeerConnected);
		connect(d->network, &CollabNetworkService::peerDisconnected, this,
			&CollabService::onPeerDisconnected);
		connect(d->network, &CollabNetworkService::messageReceived, this,
			&CollabService::onMessage);
		connect(d->network, &CollabNetworkService::transportError, this,
			[this](const QString& context, const QString& message) {
				emit errorOccurred(context.isEmpty() ? message
					: QStringLiteral("%1: %2").arg(context, message));
			});
	}
}

// ServicesRegistry хранит сервисы в unordered_map, поэтому CollabNetworkService
// может быть разрушен раньше CollabService. Деструктор не должен обращаться к
// network: Qt сам снимает соединения при разрушении получателя.
CollabService::~CollabService() = default;

bool CollabService::host(quint16 port, const QString& roomPassword, QString* error) {
	if (!d->network) {
		if (error) {
			*error = QStringLiteral("Сетевой узел недоступен.");
		}
		return false;
	}
	if (port != 0 && !d->network->setListenPort(port, error)) {
		return false;
	}
	d->network->setRoomPassword(roomPassword);
	if (!d->network->setEnabled(true, error)) {
		return false;
	}

	d->hosting = true;
	emit statusChanged();
	return true;
}

bool CollabService::join(const QString& address, const QString& roomPassword,
	QString* error) {
	if (!d->network) {
		if (error) {
			*error = QStringLiteral("Сетевой узел недоступен.");
		}
		return false;
	}
	if (!d->network->connectTo(address, roomPassword, error)) {
		return false;
	}

	d->hosting = false;
	emit statusChanged();
	return true;
}

void CollabService::leave() {
	if (d->network) {
		d->network->disconnectAll();
		d->network->setEnabled(false, nullptr);
	}
	d->hosting = false;
	emit statusChanged();
}

bool CollabService::isActive() const {
	return d->network && d->network->isRunning();
}

bool CollabService::isHosting() const {
	return d->hosting;
}

PeerId CollabService::localPeerId() const {
	if (d->network) {
		const auto id = d->network->localPeerId();
		if (!id.isEmpty()) {
			return id;
		}
	}
	if (d->users && d->users->identityCard()) {
		return Identity::peerId(d->users->identityCard()->signPublicKey).toLatin1();
	}
	return {};
}

quint16 CollabService::localPort() const {
	return d->network ? d->network->localPort() : 0;
}

QVector<PeerSessionInfo> CollabService::peers() const {
	return d->network ? d->network->peers() : QVector<PeerSessionInfo>{};
}

QVector<PeerInfo> CollabService::discoveredPeers() const {
	return d->network ? d->network->discoveredPeers() : QVector<PeerInfo>{};
}

QVector<CollabPresence> CollabService::presence() const {
	QVector<CollabPresence> result;
	for (const auto& value : d->presences) {
		result.append(value);
	}
	return result;
}

TextReplica* CollabService::text() const {
	return d->textReplica.get();
}

WhiteboardReplica* CollabService::board() const {
	return d->boardReplica.get();
}

void CollabService::insertText(int index, const QString& value) {
	const auto characters = d->textReplica->insertLocal(index, value);
	broadcastTextInsert(characters);
}

void CollabService::removeText(int index, int count) {
	const auto ids = d->textReplica->removeLocal(index, count);
	broadcastTextDelete(ids);
}

CollabShape CollabService::addStroke(const QVector<QPointF>& points,
	const QString& color, double width) {
	const auto shape = d->boardReplica->addLocal(QStringLiteral("stroke"),
		points, color, width);
	broadcastBoardUpsert(shape);
	return shape;
}

void CollabService::clearBoard() {
	const auto shapes = d->boardReplica->shapes();
	for (const auto& shape : shapes) {
		if (d->boardReplica->removeLocal(shape.id)) {
			for (const auto& session : d->sessions) {
				session->sendBoardRemove(shape.id);
			}
		}
	}
}

void CollabService::updatePresence(int cursor) {
	CollabPresence value;
	value.peerId = QString::fromLatin1(localPeerId());
	value.name = d->users ? d->users->currentDisplayName() : QString();
	value.cursor = cursor;
	value.color = QStringLiteral("#61afef");

	d->presences.insert(localPeerId(), value);
	for (const auto& session : d->sessions) {
		session->sendPresence(value);
	}
	emit presenceChanged();
}

void CollabService::syncReplicaId() {
	if (!d->network) {
		return;
	}
	const auto peerId = d->network->localPeerId();
	if (peerId.isEmpty()) {
		return;
	}
	const auto replicaId = QString::fromLatin1(peerId);
	if (replicaId == d->localReplicaId) {
		return;
	}
	d->localReplicaId = replicaId;
	d->textReplica->setReplicaId(d->localReplicaId);
	d->boardReplica->setReplicaId(d->localReplicaId);
}

void CollabService::onPeerConnected(const PeerSessionInfo& sessionInfo) {
	syncReplicaId();

	auto session = std::make_shared<CollabSession>(QString::fromLatin1(sessionInfo.id),
		sessionInfo.displayName, d->textReplica.get(), d->boardReplica.get());

	const auto remote = sessionInfo.id;
	session->setSendFunction([this, remote](ChannelId channel,
		const QByteArray& payload) {
		auto* peerChannel = d->network ? d->network->channel(remote, channel) : nullptr;
		if (!peerChannel) {
			return false;
		}
		return peerChannel->send(payload) == SendStatus::Ok;
	});
	session->presenceReceived = [this, remote](const CollabPresence& value) {
		d->presences.insert(remote, value);
		emit presenceChanged();
	};
	session->start();

	d->sessions.insert(sessionInfo.id, session);
	emit statusChanged();
}

void CollabService::onPeerDisconnected(const PeerId& peer, DisconnectReason) {
	d->sessions.remove(peer);
	d->presences.remove(peer);
	emit statusChanged();
}

void CollabService::onMessage(const PeerId& peer, ChannelId channel,
	const QByteArray& payload) {
	// Сообщения сервисных документов несут service/doc и обрабатываются
	// CollabHostService; общий текст/доска их не видят.
	const auto message = CollabMessages::decode(payload);
	if (message && !message->body.value(QStringLiteral("service")).toString().isEmpty()) {
		return;
	}
	const auto it = d->sessions.find(peer);
	if (it != d->sessions.end()) {
		it->get()->onChannelData(channel, payload);
	}
}

void CollabService::broadcastTextInsert(const QVector<CollabTextChar>& characters) {
	if (characters.isEmpty()) {
		return;
	}
	for (const auto& session : d->sessions) {
		session->sendTextInsert(characters);
	}
}

void CollabService::broadcastTextDelete(const QVector<CollabCharId>& ids) {
	if (ids.isEmpty()) {
		return;
	}
	for (const auto& session : d->sessions) {
		session->sendTextDelete(ids);
	}
}

void CollabService::broadcastBoardUpsert(const CollabShape& shape) {
	for (const auto& session : d->sessions) {
		session->sendBoardUpsert(shape);
	}
}
