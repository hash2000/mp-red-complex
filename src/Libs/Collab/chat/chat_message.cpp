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
  object.insert(QStringLiteral("version"), static_cast<qint64>(version));
  if (deleted) {
    object.insert(QStringLiteral("deleted"), true);
  }
  if (fromAuthor) {
    object.insert(QStringLiteral("fromAuthor"), true);
  }
  if (sync) {
    object.insert(QStringLiteral("sync"), true);
  }
  if (serverSeq > 0) {
    object.insert(QStringLiteral("serverSeq"), serverSeq);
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
  message.version = static_cast<quint64>(
    qMax<qint64>(1, object.value(QStringLiteral("version")).toInteger(1)));
  message.deleted = object.value(QStringLiteral("deleted")).toBool(false);
  message.fromAuthor = object.value(QStringLiteral("fromAuthor")).toBool(false);
  message.sync = object.value(QStringLiteral("sync")).toBool(false);
  message.serverSeq = qMax<qint64>(0,
    object.value(QStringLiteral("serverSeq")).toInteger(0));
  const bool invalidText = !message.deleted
    && (message.text.trimmed().isEmpty()
      || message.text.size() > ChatMessages::kMaxTextLength);
  if (message.id.isEmpty() || message.serviceId.isEmpty()
    || message.author.isEmpty() || invalidText) {
    if (error) {
      *error = QStringLiteral("Некорректное сообщение чата.");
    }
    return std::nullopt;
  }
  return message;
}

namespace {
QByteArray encodeWithType(const ChatMessage& message, const QString& type) {
  QJsonObject object = message.toJson();
  object.insert(QStringLiteral("v"), 1);
  object.insert(QStringLiteral("type"), type);
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}
} // namespace

QByteArray ChatMessages::encode(const ChatMessage& message) {
  return encodeWithType(message, QStringLiteral("chat-message"));
}

QByteArray ChatMessages::encodeUpdate(const ChatMessage& message) {
  return encodeWithType(message, QStringLiteral("chat-update"));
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
