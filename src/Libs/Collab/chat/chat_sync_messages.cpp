#include "Libs/Collab/chat/chat_sync_messages.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace {

constexpr int kProtocolVersion = 1;

QByteArray encodeBody(const QString& type, const QJsonObject& fields) {
  QJsonObject object = fields;
  object.insert(QStringLiteral("v"), kProtocolVersion);
  object.insert(QStringLiteral("type"), type);
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool fail(const QString& text, QString* error) {
  if (error) {
    *error = text;
  }
  return false;
}

bool checkEnvelope(const QJsonObject& body, const QString& expectedType,
  QString* error) {
  if (!body.value(QStringLiteral("v")).isDouble()
      || body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
    return fail(QStringLiteral("Неподдерживаемая версия сообщения чата."), error);
  }
  const QJsonValue type = body.value(QStringLiteral("type"));
  if (!type.isString() || type.toString() != expectedType) {
    return fail(QStringLiteral("Неожиданный тип сообщения синхронизации чата."), error);
  }
  return true;
}

bool isIntegerNumber(const QJsonValue& value) {
  return value.isDouble() && std::isfinite(value.toDouble())
    && std::floor(value.toDouble()) == value.toDouble();
}

bool readRequiredString(const QJsonObject& body, const char* key, QString* out,
  bool allowEmpty, QString* error) {
  const QJsonValue value = body.value(QLatin1String(key));
  if (!value.isString()) {
    return fail(QStringLiteral("Поле %1 должно быть строкой.").arg(QLatin1String(key)), error);
  }
  const QString text = value.toString();
  if (!allowEmpty && text.trimmed().isEmpty()) {
    return fail(QStringLiteral("Поле %1 не должно быть пустым.").arg(QLatin1String(key)), error);
  }
  if (out) {
    *out = text;
  }
  return true;
}

QString readServiceId(const QJsonObject& body) {
  const QJsonValue service = body.value(QStringLiteral("service"));
  if (service.isString()) {
    return service.toString();
  }
  return body.value(QStringLiteral("serviceId")).toString();
}

bool readNonNegativeInt(const QJsonObject& body, const char* key, bool required,
  qint64* out, QString* error) {
  const QJsonValue value = body.value(QLatin1String(key));
  if (!value.isDouble()) {
    if (!required && value.isUndefined()) {
      return true;
    }
    return fail(QStringLiteral("Поле %1 должно быть числом.").arg(QLatin1String(key)), error);
  }
  if (!isIntegerNumber(value) || value.toDouble() < 0) {
    return fail(QStringLiteral("Поле %1 должно быть неотрицательным целым.").arg(QLatin1String(key)), error);
  }
  *out = value.toInteger();
  return true;
}

} // namespace

QByteArray ChatSyncMessages::encodeChatJoin(const QString& serviceId) {
  return encodeBody(QStringLiteral("chat-join"), QJsonObject{
    { QStringLiteral("service"), serviceId },
  });
}

bool ChatSyncMessages::decodeChatJoin(const QJsonObject& body,
  QString* serviceId, QString* error) {
  if (!checkEnvelope(body, QStringLiteral("chat-join"), error)) {
    return false;
  }
  const QString sid = readServiceId(body);
  const QJsonValue raw = body.contains(QStringLiteral("service"))
    ? body.value(QStringLiteral("service")) : body.value(QStringLiteral("serviceId"));
  if (!raw.isString() || sid.trimmed().isEmpty()) {
    return fail(QStringLiteral("chat-join: требуется непустой service."), error);
  }
  if (serviceId) {
    *serviceId = sid;
  }
  return true;
}

bool ChatSyncMessages::decodeChatJoin(const QJsonObject& body,
  ChatJoinInfo* out, QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-join."), error);
  }
  QString sid;
  if (!decodeChatJoin(body, &sid, error)) {
    return false;
  }
  out->serviceId = sid;
  return true;
}

QByteArray ChatSyncMessages::encodeChatJoined(const ChatJoinedInfo& info) {
  return encodeBody(QStringLiteral("chat-joined"), QJsonObject{
    { QStringLiteral("service"), info.serviceId },
    { QStringLiteral("role"), info.role },
    { QStringLiteral("canSend"), info.canSend },
    { QStringLiteral("latestSeq"), info.latestSeq },
    { QStringLiteral("oldestAvailableSeq"), info.oldestAvailableSeq },
  });
}

QByteArray ChatSyncMessages::encodeChatJoined(const QString& serviceId,
  const QString& role, bool canSend, qint64 latestSeq,
  qint64 oldestAvailableSeq) {
  return encodeChatJoined(ChatJoinedInfo{ serviceId, role, canSend, latestSeq,
    oldestAvailableSeq });
}

bool ChatSyncMessages::decodeChatJoined(const QJsonObject& body,
  ChatJoinedInfo* out, QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-joined."), error);
  }
  if (!checkEnvelope(body, QStringLiteral("chat-joined"), error)) {
    return false;
  }
  ChatJoinedInfo parsed;
  if (!readRequiredString(body, "service", &parsed.serviceId, false, error)
      || !readRequiredString(body, "role", &parsed.role, true, error)) {
    return false;
  }
  const QJsonValue canSend = body.value(QStringLiteral("canSend"));
  if (!canSend.isBool()) {
    return fail(QStringLiteral("chat-joined: поле canSend должно быть логическим."), error);
  }
  parsed.canSend = canSend.toBool();
  if (!readNonNegativeInt(body, "latestSeq", true, &parsed.latestSeq, error)
      || !readNonNegativeInt(body, "oldestAvailableSeq", false,
        &parsed.oldestAvailableSeq, error)) {
    return false;
  }
  *out = parsed;
  return true;
}

QByteArray ChatSyncMessages::encodeChatSyncRequest(const ChatSyncRequest& request) {
  return encodeBody(QStringLiteral("chat-sync-request"), QJsonObject{
    { QStringLiteral("service"), request.serviceId },
    { QStringLiteral("afterSeq"), request.afterSeq },
    { QStringLiteral("limit"), request.limit },
  });
}

QByteArray ChatSyncMessages::encodeChatSyncRequest(const QString& serviceId,
  qint64 afterSeq, int limit) {
  return encodeChatSyncRequest(ChatSyncRequest{ serviceId, afterSeq, limit });
}

bool ChatSyncMessages::decodeChatSyncRequest(const QJsonObject& body,
  ChatSyncRequest* out, QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-sync-request."), error);
  }
  if (!checkEnvelope(body, QStringLiteral("chat-sync-request"), error)) {
    return false;
  }
  ChatSyncRequest parsed;
  if (!readRequiredString(body, "service", &parsed.serviceId, false, error)
      || !readNonNegativeInt(body, "afterSeq", false, &parsed.afterSeq, error)) {
    return false;
  }
  const QJsonValue limit = body.value(QStringLiteral("limit"));
  if (!limit.isUndefined()) {
    if (!isIntegerNumber(limit)) {
      return fail(QStringLiteral("chat-sync-request: limit должен быть целым числом."), error);
    }
    const qint64 rawLimit = limit.toInteger();
    parsed.limit = rawLimit < 1 ? 1
      : (rawLimit > kMaxSyncPageLimit ? kMaxSyncPageLimit : static_cast<int>(rawLimit));
  }
  *out = parsed;
  return true;
}

QByteArray ChatSyncMessages::encodeChatSyncPage(const ChatSyncPageData& page) {
  QJsonArray messages;
  for (const ChatMessage& item : page.messages) {
    messages.append(item.toJson());
  }
  return encodeBody(QStringLiteral("chat-sync-page"), QJsonObject{
    { QStringLiteral("service"), page.serviceId },
    { QStringLiteral("messages"), messages },
    { QStringLiteral("nextCursor"), page.nextCursor },
    { QStringLiteral("hasMore"), page.hasMore },
    { QStringLiteral("oldestAvailableSeq"), page.oldestAvailableSeq },
  });
}

QByteArray ChatSyncMessages::encodeChatSyncPage(const QString& serviceId,
  const QVector<ChatMessage>& messages, qint64 nextCursor, bool hasMore,
  qint64 oldestAvailableSeq) {
  ChatSyncPageData page;
  page.serviceId = serviceId;
  page.messages = messages;
  page.nextCursor = nextCursor;
  page.hasMore = hasMore;
  page.oldestAvailableSeq = oldestAvailableSeq;
  return encodeChatSyncPage(page);
}

bool ChatSyncMessages::decodeChatSyncPage(const QJsonObject& body,
  ChatSyncPageData* out, QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-sync-page."), error);
  }
  if (!checkEnvelope(body, QStringLiteral("chat-sync-page"), error)) {
    return false;
  }
  ChatSyncPageData parsed;
  if (!readRequiredString(body, "service", &parsed.serviceId, false, error)) {
    return false;
  }
  const QJsonValue list = body.value(QStringLiteral("messages"));
  if (!list.isArray()) {
    return fail(QStringLiteral("chat-sync-page: messages должен быть массивом."), error);
  }
  if (!readNonNegativeInt(body, "nextCursor", true, &parsed.nextCursor, error)
      || !readNonNegativeInt(body, "oldestAvailableSeq", false,
        &parsed.oldestAvailableSeq, error)) {
    return false;
  }
  const QJsonValue hasMore = body.value(QStringLiteral("hasMore"));
  if (!hasMore.isBool()) {
    return fail(QStringLiteral("chat-sync-page: hasMore должен быть логическим."), error);
  }
  parsed.hasMore = hasMore.toBool();
  const QJsonArray array = list.toArray();
  parsed.messages.reserve(array.size());
  for (const QJsonValue& value : array) {
    if (!value.isObject()) {
      return fail(QStringLiteral("chat-sync-page: элемент messages должен быть объектом."), error);
    }
    const QJsonObject object = value.toObject();
    if (object.contains(QStringLiteral("serverSeq"))
        && !object.value(QStringLiteral("serverSeq")).isDouble()) {
      return fail(QStringLiteral("chat-sync-page: serverSeq должен быть числом."), error);
    }
    auto message = ChatMessage::fromJson(object, error);
    if (!message) {
      return false;
    }
    parsed.messages.append(*message);
  }
  *out = parsed;
  return true;
}

QByteArray ChatSyncMessages::encodeChatAck(const ChatAck& ack) {
  QJsonObject fields{
    { QStringLiteral("service"), ack.serviceId },
    { QStringLiteral("messageId"), ack.messageId },
    { QStringLiteral("serverSeq"), ack.serverSeq },
    { QStringLiteral("duplicate"), ack.duplicate },
  };
  return encodeBody(QStringLiteral("chat-ack"), fields);
}

QByteArray ChatSyncMessages::encodeChatAck(const QString& serviceId,
  const QString& messageId, qint64 serverSeq, bool duplicate) {
  return encodeChatAck(ChatAck{ serviceId, messageId, serverSeq, duplicate });
}

bool ChatSyncMessages::decodeChatAck(const QJsonObject& body, ChatAck* out,
  QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-ack."), error);
  }
  if (!checkEnvelope(body, QStringLiteral("chat-ack"), error)) {
    return false;
  }
  ChatAck parsed;
  if (!readRequiredString(body, "service", &parsed.serviceId, false, error)
      || !readRequiredString(body, "messageId", &parsed.messageId, false, error)
      || !readNonNegativeInt(body, "serverSeq", true, &parsed.serverSeq, error)) {
    return false;
  }
  const QJsonValue duplicate = body.value(QStringLiteral("duplicate"));
  if (!duplicate.isUndefined() && !duplicate.isBool()) {
    return fail(QStringLiteral("chat-ack: duplicate должен быть логическим."), error);
  }
  parsed.duplicate = duplicate.toBool(false);
  *out = parsed;
  return true;
}

QByteArray ChatSyncMessages::encodeChatError(const ChatError& chatError) {
  QJsonObject fields{
    { QStringLiteral("service"), chatError.serviceId },
    { QStringLiteral("code"), chatError.code },
    { QStringLiteral("reason"), chatError.reason },
    { QStringLiteral("retryable"), chatError.retryable },
  };
  if (!chatError.messageId.isEmpty()) {
    fields.insert(QStringLiteral("messageId"), chatError.messageId);
  }
  return encodeBody(QStringLiteral("chat-error"), fields);
}

QByteArray ChatSyncMessages::encodeChatError(const QString& serviceId,
  const QString& code, const QString& reason, bool retryable,
  const QString& messageId) {
  return encodeChatError(ChatError{ serviceId, code, reason, retryable, messageId });
}

bool ChatSyncMessages::decodeChatError(const QJsonObject& body, ChatError* out,
  QString* error) {
  if (!out) {
    return fail(QStringLiteral("Не задан выходной параметр chat-error."), error);
  }
  if (!checkEnvelope(body, QStringLiteral("chat-error"), error)) {
    return false;
  }
  ChatError parsed;
  if (!readRequiredString(body, "service", &parsed.serviceId, true, error)
      || !readRequiredString(body, "code", &parsed.code, false, error)
      || !readRequiredString(body, "reason", &parsed.reason, true, error)) {
    return false;
  }
  const QJsonValue retryable = body.value(QStringLiteral("retryable"));
  if (!retryable.isBool()) {
    return fail(QStringLiteral("chat-error: retryable должен быть логическим."), error);
  }
  parsed.retryable = retryable.toBool();
  const QJsonValue messageId = body.value(QStringLiteral("messageId"));
  if (!messageId.isUndefined()) {
    if (!messageId.isString()) {
      return fail(QStringLiteral("chat-error: messageId должен быть строкой."), error);
    }
    parsed.messageId = messageId.toString();
  }
  *out = parsed;
  return true;
}
