#include "Libs/Collab/room/i_collab_room_store.h"

#include <algorithm>

bool ICollabRoomStore::appendChatMessageWithSeq(const ChatMessage& message,
  qint64* serverSeq, bool* inserted, QString* error) {
  if (!appendChatMessage(message, error)) {
    return false;
  }
  if (serverSeq) {
    *serverSeq = qMax<qint64>(0, message.serverSeq);
  }
  if (inserted) {
    *inserted = true;
  }
  return true;
}

bool ICollabRoomStore::loadChatPage(const QString& serviceId, qint64 afterSeq,
  int limit, ChatSyncStorePage* out, QString* error) {
  if (!out) {
    return false;
  }
  out->messages.clear();
  out->nextCursor = qMax<qint64>(0, afterSeq);
  out->hasMore = false;
  out->oldestAvailableSeq = 0;

  QVector<ChatMessage> recent;
  if (!loadRecentChat(serviceId, 10000, &recent, error)) {
    return false;
  }
  std::sort(recent.begin(), recent.end(), [](const ChatMessage& a,
    const ChatMessage& b) {
    return a.serverSeq < b.serverSeq;
  });
  const int pageLimit = qBound(1, limit, 500);
  qint64 oldest = 0;
  for (const ChatMessage& item : recent) {
    if (item.serverSeq <= 0 || item.serverSeq <= afterSeq) {
      continue;
    }
    if (oldest == 0) {
      oldest = item.serverSeq;
    }
    if (out->messages.size() < pageLimit) {
      out->messages.append(item);
      out->nextCursor = item.serverSeq;
    }
    else {
      out->hasMore = true;
    }
  }
  out->oldestAvailableSeq = oldest;
  return true;
}

bool ICollabRoomStore::loadChatSeqBounds(const QString& serviceId,
  qint64* oldestSeq, qint64* latestSeq, QString* error) {
  if (oldestSeq) {
    *oldestSeq = 0;
  }
  if (latestSeq) {
    *latestSeq = 0;
  }
  Q_UNUSED(serviceId);
  Q_UNUSED(error);
  return true;
}
