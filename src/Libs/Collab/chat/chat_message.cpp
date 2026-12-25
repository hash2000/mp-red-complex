#include "Libs/Collab/chat/chat_message.h"

#include <QJsonDocument>

QJsonObject ChatMessage::toJson() const {
	QJsonObject object{
		{ QStringLiteral("id"), id },
		{ QStringLiteral("service"), serviceId },
		{ QStringLiteral("author"), author },
		{ QStringLiteral("authorName"), authorName },
		{ QStringLiteral("text"), text },
		{ QStringLiteral("timestampMs"), timestampMs },
		{ QStringLiteral("color"), color },
	};
	if (kind != QLatin1String("text")) {
		object.insert(QStringLiteral("kind"), kind);
	}
	if (!attachments.isEmpty()) {
		object.insert(QStringLiteral("attachments"), attachments);
	}
	return object;
}

std::optional<ChatMessage> ChatMessage::fromJson(const QJsonObject& object,
	QString* error) {
	ChatMessage message;
	message.id = object.value(QStringLiteral("id")).toString();
	message.serviceId = object.value(QStringLiteral("service")).toString();
	message.storageId = message.serviceId;
	message.author = object.value(QStringLiteral("author")).toString();
	message.authorName = object.value(QStringLiteral("authorName")).toString();
	message.text = object.value(QStringLiteral("text")).toString();
	message.timestampMs = object.value(QStringLiteral("timestampMs")).toInteger();
	// Номер цвета необязателен: сообщения до выбора палитры приходят без него.
	if (object.contains(QStringLiteral("color"))) {
		message.color = object.value(QStringLiteral("color")).toInt(-1);
	}
	if (object.contains(QStringLiteral("kind"))) {
		message.kind = object.value(QStringLiteral("kind")).toString();
	}
	if (object.value(QStringLiteral("attachments")).isArray()) {
		message.attachments = object.value(QStringLiteral("attachments")).toArray();
	}
	if (message.id.isEmpty() || message.serviceId.isEmpty()
		|| message.text.trimmed().isEmpty()
		|| message.text.size() > ChatMessages::kMaxTextLength) {
		if (error) {
			*error = QStringLiteral("Некорректное сообщение чата.");
		}
		return std::nullopt;
	}
	return message;
}

QByteArray ChatMessages::encode(const ChatMessage& message) {
	QJsonObject object = message.toJson();
	object.insert(QStringLiteral("v"), 1);
	object.insert(QStringLiteral("type"), QStringLiteral("chat-message"));
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<ChatMessage> ChatMessages::decode(const QByteArray& payload,
	QString* error) {
	const QJsonDocument document = QJsonDocument::fromJson(payload);
	if (!document.isObject()) {
		if (error) {
			*error = QStringLiteral("Сообщение чата не является JSON-объектом.");
		}
		return std::nullopt;
	}
	return ChatMessage::fromJson(document.object(), error);
}
