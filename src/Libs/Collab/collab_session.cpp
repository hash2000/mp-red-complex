#include "Libs/Collab/collab_session.h"
#include "Libs/Collab/collab_messages.h"

#include <QDebug>

CollabSession::CollabSession(QString peerId, QString peerName, TextReplica* text,
	WhiteboardReplica* board)
	: remotePeerId(std::move(peerId))
	, remotePeerName(std::move(peerName))
	, text(text)
	, board(board) {
}

const QString& CollabSession::peerId() const {
	return remotePeerId;
}

const QString& CollabSession::peerName() const {
	return remotePeerName;
}

void CollabSession::setSendFunction(SendFunction send) {
	sendFunction = std::move(send);
}

void CollabSession::start() {
	send(kCollabDocumentChannel, CollabMessages::encodeSyncRequest());
}

void CollabSession::sendSnapshot() {
	if (!text || !board) {
		return;
	}
	send(kCollabDocumentChannel, CollabMessages::encodeSnapshot(*text, *board));
}

void CollabSession::sendTextInsert(const QVector<CollabTextChar>& characters) {
	for (const auto& character : characters) {
		send(kCollabDocumentChannel, CollabMessages::encodeTextInsert(character));
	}
}

void CollabSession::sendTextDelete(const QVector<CollabCharId>& ids) {
	for (const auto& id : ids) {
		send(kCollabDocumentChannel, CollabMessages::encodeTextDelete(id));
	}
}

void CollabSession::sendBoardUpsert(const CollabShape& shape) {
	send(kCollabDocumentChannel, CollabMessages::encodeBoardUpsert(shape));
}

void CollabSession::sendBoardRemove(const QString& id) {
	send(kCollabDocumentChannel, CollabMessages::encodeBoardRemove(id));
}

void CollabSession::sendPresence(const CollabPresence& presence) {
	send(kCollabPresenceChannel, CollabMessages::encodePresence(presence));
}

void CollabSession::onChannelData(ChannelId channel, const QByteArray& payload) {
	QString error;
	const auto message = CollabMessages::decode(payload, &error);
	if (!message) {
		qWarning() << "Collab: bad message from" << remotePeerId << error;
		return;
	}

	if (message->type == QLatin1String("sync-request")) {
		sendSnapshot();
		return;
	}

	if (message->type == QLatin1String("snapshot")) {
		if (!text || !board) {
			return;
		}
		QString snapshotError;
		text->applySnapshot(message->body.value(QStringLiteral("text")).toObject(),
			&snapshotError);
		board->applySnapshot(message->body.value(QStringLiteral("board")).toObject(),
			&snapshotError);
		return;
	}

	if (message->type == QLatin1String("text-insert")) {
		const auto character = CollabTextChar::fromJson(
			message->body.value(QStringLiteral("char")).toObject());
		if (character && text) {
			text->applyInsert(*character);
		}
		return;
	}

	if (message->type == QLatin1String("text-delete")) {
		const auto id = CollabCharId::fromJson(
			message->body.value(QStringLiteral("id")).toObject());
		if (id && text) {
			text->applyDelete(*id);
		}
		return;
	}

	if (message->type == QLatin1String("board-upsert")) {
		const auto shape = CollabShape::fromJson(
			message->body.value(QStringLiteral("shape")).toObject());
		if (shape && board) {
			board->upsertRemote(*shape);
		}
		return;
	}

	if (message->type == QLatin1String("board-remove")) {
		if (board) {
			board->removeRemote(message->body.value(QStringLiteral("id")).toString());
		}
		return;
	}

	if (message->type == QLatin1String("presence")) {
		if (presenceReceived) {
			presenceReceived(CollabPresence::fromJson(message->body));
		}
		return;
	}

	if (channel == kCollabPresenceChannel) {
		qWarning() << "Collab: unknown presence message" << message->type;
	}
}

bool CollabSession::send(ChannelId channel, const QByteArray& payload) {
	if (!sendFunction) {
		return false;
	}
	return sendFunction(channel, payload);
}
