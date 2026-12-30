#include "Libs/Collab/collab_messages.h"

#include <QJsonDocument>

namespace {

constexpr int kProtocolVersion = 1;

QByteArray encodeObject(const QString& type, const QJsonObject& body,
	const QString& serviceId = {}, const QString& documentId = {}) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	if (!serviceId.isEmpty()) {
		object.insert(QStringLiteral("service"), serviceId);
	}
	if (!documentId.isEmpty()) {
		object.insert(QStringLiteral("doc"), documentId);
	}
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

QByteArray CollabMessages::encodeSyncRequest(const QString& serviceId,
	const QString& documentId, quint16 listenPort) {
	QJsonObject body;
	if (listenPort != 0) {
		body.insert(QStringLiteral("listenPort"), static_cast<int>(listenPort));
	}
	return encodeObject(QStringLiteral("sync-request"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodeSnapshot(const TextReplica& text,
	const WhiteboardReplica& board, const QString& serviceId,
	const QString& documentId) {
	QJsonObject body;
	body.insert(QStringLiteral("text"), text.snapshot());
	body.insert(QStringLiteral("board"), board.snapshot());
	return encodeObject(QStringLiteral("snapshot"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodeTextInsert(const CollabTextChar& character,
	const QString& serviceId, const QString& documentId) {
	QJsonObject body;
	body.insert(QStringLiteral("char"), character.toJson());
	return encodeObject(QStringLiteral("text-insert"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodeTextDelete(const CollabCharId& id,
	const QString& serviceId, const QString& documentId) {
	QJsonObject body;
	body.insert(QStringLiteral("id"), id.toJson());
	return encodeObject(QStringLiteral("text-delete"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodeBoardUpsert(const CollabShape& shape,
	const QString& serviceId, const QString& documentId) {
	QJsonObject body;
	body.insert(QStringLiteral("shape"), shape.toJson());
	return encodeObject(QStringLiteral("board-upsert"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodeBoardRemove(const QString& id,
	const QString& serviceId, const QString& documentId) {
	QJsonObject body;
	body.insert(QStringLiteral("id"), id);
	return encodeObject(QStringLiteral("board-remove"), body, serviceId, documentId);
}

QByteArray CollabMessages::encodePresence(const CollabPresence& presence,
	const QString& serviceId, const QString& documentId) {
	return encodeObject(QStringLiteral("presence"), presence.toJson(), serviceId,
		documentId);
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
