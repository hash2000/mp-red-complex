#pragma once

#include "Libs/Collab/chat/chat_message.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

/// Сообщения протокола подписки и догоняющей синхронизации чата комнаты.
/// Все пакеты сериализуются в JSON версии 1 и передаются по каналу 0 (control).
namespace ChatSyncMessages {

constexpr int kMaxSyncPageLimit = 500;
constexpr int kDefaultSyncPageLimit = 200;
constexpr qint64 kMaxChatSyncPageBytes = 48 * 1024;

struct ChatJoinInfo {
  QString serviceId;
};

struct ChatJoinedInfo {
  QString serviceId;
  QString role;
  bool canSend = false;
  qint64 latestSeq = 0;
  qint64 oldestAvailableSeq = 0;
};

struct ChatSyncRequest {
  QString serviceId;
  qint64 afterSeq = 0;
  int limit = kDefaultSyncPageLimit;
};

struct ChatSyncPageData {
  QString serviceId;
  QVector<ChatMessage> messages;
  qint64 nextCursor = 0;
  bool hasMore = false;
  qint64 oldestAvailableSeq = 0;
};

struct ChatAck {
  QString serviceId;
  QString messageId;
  qint64 serverSeq = 0;
  bool duplicate = false;
};

struct ChatError {
  QString serviceId;
  QString code;
  QString reason;
  bool retryable = false;
  QString messageId;
};

QByteArray encodeChatJoin(const QString& serviceId);
bool decodeChatJoin(const QJsonObject& body, QString* serviceId,
  QString* error = nullptr);
bool decodeChatJoin(const QJsonObject& body, ChatJoinInfo* out,
  QString* error = nullptr);

QByteArray encodeChatJoined(const ChatJoinedInfo& info);
QByteArray encodeChatJoined(const QString& serviceId, const QString& role,
  bool canSend, qint64 latestSeq, qint64 oldestAvailableSeq);
bool decodeChatJoined(const QJsonObject& body, ChatJoinedInfo* out,
  QString* error = nullptr);

QByteArray encodeChatSyncRequest(const ChatSyncRequest& request);
QByteArray encodeChatSyncRequest(const QString& serviceId, qint64 afterSeq = 0,
  int limit = kDefaultSyncPageLimit);
bool decodeChatSyncRequest(const QJsonObject& body, ChatSyncRequest* out,
  QString* error = nullptr);

QByteArray encodeChatSyncPage(const ChatSyncPageData& page);
QByteArray encodeChatSyncPage(const QString& serviceId,
  const QVector<ChatMessage>& messages, qint64 nextCursor, bool hasMore,
  qint64 oldestAvailableSeq = 0);
bool decodeChatSyncPage(const QJsonObject& body, ChatSyncPageData* out,
  QString* error = nullptr);

QByteArray encodeChatAck(const ChatAck& ack);
QByteArray encodeChatAck(const QString& serviceId, const QString& messageId,
  qint64 serverSeq, bool duplicate = false);
bool decodeChatAck(const QJsonObject& body, ChatAck* out, QString* error = nullptr);

QByteArray encodeChatError(const ChatError& chatError);
QByteArray encodeChatError(const QString& serviceId, const QString& code,
  const QString& reason, bool retryable, const QString& messageId = {});
bool decodeChatError(const QJsonObject& body, ChatError* out,
  QString* error = nullptr);

} // namespace ChatSyncMessages
