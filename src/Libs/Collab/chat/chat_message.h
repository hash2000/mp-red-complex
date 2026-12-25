#pragma once
#include <QByteArray>
#include <QJsonArray>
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
	/// Номер цвета участника в палитре темы. Проставляется ведущим при
	/// отправке и закрепляется за участником в профиле сервера, поэтому
	/// цвет не меняется от подключения к подключению. -1 — не назначен
	/// (старое сообщение или чат без ведущего).
	int color = -1;
	/// Тип содержимого: `text` или `media` (вложения описаны в attachments[]).
	QString kind = QStringLiteral("text");
	/// Метаданные медиа: `{ hash, mime, size, width, height, durationMs }`.
	/// Сами байты передаются отдельно чанками и проверяются по sha256.
	QJsonArray attachments;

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
