#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Сообщение чата сервиса. История хранится локально в зашифрованной collab.db.
struct ChatMessage {
	QString id;
	QString serviceId;
	QString storageId;   ///< ключ истории; у сервиса — storageRef/chatId
	QString author;
	QString authorName;
	QString text;
	qint64 timestampMs = 0;

	QJsonObject toJson() const;
	static std::optional<ChatMessage> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

namespace ChatMessages {

constexpr int kMaxTextLength = 4096;

QByteArray encode(const ChatMessage& message);
std::optional<ChatMessage> decode(const QByteArray& payload,
	QString* error = nullptr);

} // namespace ChatMessages
