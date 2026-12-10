#include "Libs/Collab/collab_messages.h"

#include <QJsonDocument>

namespace {

constexpr int kProtocolVersion = 1;

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

QByteArray CollabMessages::encodeSyncRequest() {
	return encodeObject(QStringLiteral("sync-request"), {});
}

QByteArray CollabMessages::encodeSnapshot(const TextReplica& text,
	const WhiteboardReplica& board) {
	QJsonObject body;
	body.insert(QStringLiteral("text"), text.snapshot());
	body.insert(QStringLiteral("board"), board.snapshot());
	return encodeObject(QStringLiteral("snapshot"), body);
}

QByteArray CollabMessages::encodeTextInsert(const CollabTextChar& character) {
	QJsonObject body;
	body.insert(QStringLiteral("char"), character.toJson());
	return encodeObject(QStringLiteral("text-insert"), body);
}

QByteArray CollabMessages::encodeTextDelete(const CollabCharId& id) {
	QJsonObject body;
	body.insert(QStringLiteral("id"), id.toJson());
	return encodeObject(QStringLiteral("text-delete"), body);
}

QByteArray CollabMessages::encodeBoardUpsert(const CollabShape& shape) {
	QJsonObject body;
	body.insert(QStringLiteral("shape"), shape.toJson());
	return encodeObject(QStringLiteral("board-upsert"), body);
}

QByteArray CollabMessages::encodeBoardRemove(const QString& id) {
	QJsonObject body;
	body.insert(QStringLiteral("id"), id);
	return encodeObject(QStringLiteral("board-remove"), body);
}

QByteArray CollabMessages::encodePresence(const CollabPresence& presence) {
	return encodeObject(QStringLiteral("presence"), presence.toJson());
}

std::optional<CollabMessages::Message> CollabMessages::decode(const QByteArray& payload,
	QString* error) {
	const auto document = QJsonDocument::fromJson(payload);
	if (!document.isObject()) {
		if (error) {
			*error = QStringLiteral("Сообщение Collab не является JSON-объектом.");
		}
		return std::nullopt;
	}

	const auto object = document.object();
	if (object.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия Collab.");
		}
		return std::nullopt;
	}

	Message message;
	message.type = object.value(QStringLiteral("type")).toString();
	message.body = object;
	if (message.type.isEmpty()) {
		if (error) {
			*error = QStringLiteral("У сообщения Collab нет типа.");
		}
		return std::nullopt;
	}
	return message;
}
