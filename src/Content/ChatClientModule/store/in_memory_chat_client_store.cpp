#include "Content/ChatClientModule/store/in_memory_chat_client_store.h"

#include <QDateTime>

#include <algorithm>

namespace {

void setError(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
}

} // namespace

bool InMemoryChatClientStore::open(const QString& filePath,
  const QByteArray& keyHex, QString* error) {
  Q_UNUSED(filePath)
  if (keyHex.trimmed().isEmpty()) {
    setError(error, QStringLiteral("Ключ хранилища чата пуст."));
    return false;
  }
  _open = true;
  return true;
}

void InMemoryChatClientStore::close() {
  _open = false;
}

bool InMemoryChatClientStore::isOpen() const {
  return _open;
}

bool InMemoryChatClientStore::canWrite(QString* error) const {
  if (!_open) {
    setError(error, QStringLiteral("Хранилище чата не открыто."));
    return false;
  }
  if (failWrites) {
    setError(error, QStringLiteral("Запись в хранилище чата отклонена (тестовый сбой)."));
    return false;
  }
  return true;
}

bool InMemoryChatClientStore::saveMessagesPage(const ChatCursorKey& cursorKey,
  const QVector<ChatMessage>& messages, qint64 newCursor, QString* error) {
  if (!canWrite(error)) {
    return false;
  }
  if (newCursor < 0) {
    setError(error, QStringLiteral("Курсор сообщений не может быть отрицательным."));
    return false;
  }

  for (const ChatMessage& message : messages) {
    ChatMessage row = message;
    if (row.serviceId.isEmpty()) {
      row.serviceId = cursorKey.roomId;
    }
    const QPair<QString, QString> key{ row.serviceId, row.id };
    const auto it = _messages.constFind(key);
    if (it == _messages.constEnd() || row.serverSeq >= it.value().serverSeq) {
      _messages.insert(key, row);
    }
  }

  auto& rooms = _cursors[QPair<QString, QString>{ cursorKey.accountUserHash,
    cursorKey.serverIdentity }];
  const qint64 current = rooms.value(cursorKey.roomId, 0);
  rooms[cursorKey.roomId] = qMax(current, newCursor);
  return true;
}

bool InMemoryChatClientStore::loadCursor(const ChatCursorKey& cursorKey,
  qint64* afterSeq, QString* error) {
  if (!_open) {
    setError(error, QStringLiteral("Хранилище чата не открыто."));
    return false;
  }
  const auto it = _cursors.constFind(QPair<QString, QString>{
    cursorKey.accountUserHash, cursorKey.serverIdentity });
  const qint64 value = it == _cursors.constEnd()
    ? 0 : it.value().value(cursorKey.roomId, 0);
  if (afterSeq) {
    *afterSeq = value;
  }
  return true;
}

bool InMemoryChatClientStore::loadHistory(const QString& serviceId, int limit,
  QVector<ChatMessage>* out, QString* error) {
  if (!_open) {
    setError(error, QStringLiteral("Хранилище чата не открыто."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для загрузки истории."));
    return false;
  }
  out->clear();
  for (auto it = _messages.constBegin(); it != _messages.constEnd(); ++it) {
    if (it.key().first == serviceId) {
      out->append(it.value());
    }
  }
  std::stable_sort(out->begin(), out->end(), [](const ChatMessage& a,
    const ChatMessage& b) {
    if (a.serverSeq != b.serverSeq) {
      return a.serverSeq < b.serverSeq;
    }
    return a.timestampMs < b.timestampMs;
  });
  if (limit > 0 && out->size() > limit) {
    *out = out->mid(out->size() - limit);
  }
  return true;
}

bool InMemoryChatClientStore::containsMessage(const QString& serviceId,
  const QString& messageId, qint64* serverSeq) {
  if (!_open) {
    return false;
  }
  const auto it = _messages.constFind(QPair<QString, QString>{ serviceId, messageId });
  if (it == _messages.constEnd()) {
    return false;
  }
  if (serverSeq) {
    *serverSeq = it.value().serverSeq;
  }
  return true;
}

bool InMemoryChatClientStore::enqueueOutbox(const ChatOutboxItem& item,
  QString* error) {
  if (!canWrite(error)) {
    return false;
  }
  const QPair<QString, QString> key{ item.serviceId, item.messageId };
  if (_outbox.contains(key)) {
    return true;
  }
  _outbox.insert(key, item);
  _outboxOrder.insert(key, _nextOrder++);
  return true;
}

bool InMemoryChatClientStore::listOutbox(const QString& serviceId,
  QVector<ChatOutboxItem>* out, QString* error) {
  if (!_open) {
    setError(error, QStringLiteral("Хранилище чата не открыто."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для списка outbox."));
    return false;
  }
  out->clear();
  for (auto it = _outbox.constBegin(); it != _outbox.constEnd(); ++it) {
    if (serviceId.isEmpty() || it.key().first == serviceId) {
      out->append(it.value());
    }
  }
  std::stable_sort(out->begin(), out->end(), [this](const ChatOutboxItem& a,
    const ChatOutboxItem& b) {
    if (a.createdAtMs != b.createdAtMs) {
      return a.createdAtMs < b.createdAtMs;
    }
    const qint64 orderA = _outboxOrder.value({ a.serviceId, a.messageId }, 0);
    const qint64 orderB = _outboxOrder.value({ b.serviceId, b.messageId }, 0);
    return orderA < orderB;
  });
  return true;
}

bool InMemoryChatClientStore::markOutboxAttempt(const QString& serviceId,
  const QString& messageId, const QString& errorText, bool permanentFailure,
  QString* error) {
  if (!canWrite(error)) {
    return false;
  }
  const auto it = _outbox.find(QPair<QString, QString>{ serviceId, messageId });
  if (it != _outbox.end()) {
    it->attempts += 1;
    it->lastAttemptAtMs = QDateTime::currentMSecsSinceEpoch();
    it->lastError = errorText;
    if (permanentFailure) {
      it->failed = true;
    }
  }
  return true;
}

bool InMemoryChatClientStore::removeOutbox(const QString& serviceId,
  const QString& messageId, QString* error) {
  if (!canWrite(error)) {
    return false;
  }
  const QPair<QString, QString> key{ serviceId, messageId };
  _outbox.remove(key);
  _outboxOrder.remove(key);
  return true;
}
