#pragma once

#include "Libs/Collab/chat/chat_message.h"

#include <QString>
#include <QVector>

struct ChatCursorKey {
  QString accountUserHash;   // identity userHash — разделяет учётные записи
  QString serverIdentity;    // логическая идентичность сервера (pinned serverPeerId hex либо домен)
  QString roomId;            // serviceId комнаты

  bool operator==(const ChatCursorKey&) const = default;
};

struct ChatOutboxItem {
  QString messageId;
  QString serviceId;
  QString text;
  qint64 createdAtMs = 0;
  int attempts = 0;
  qint64 lastAttemptAtMs = 0;
  QString lastError;
  bool failed = false;       // постоянная ошибка (retryable=false); элемент НЕ удаляется автоматически
  QString authorName;
  qint64 serverSeq = 0;      // всегда 0 до подтверждения (поле для удобства модели)
};

class IChatClientStore {
public:
  virtual ~IChatClientStore() = default;

  virtual bool open(const QString& filePath, const QByteArray& keyHex,
    QString* error = nullptr) = 0;
  virtual void close() = 0;
  virtual bool isOpen() const = 0;

  // Атомарная транзакция: сохранить страницу сообщений (идемпотентно по (serviceId, messageId))
  // И обновить курсор (last confirmed serverSeq) в той же транзакции. Коммит до выхода.
  // newCursor < 0 — ошибка, транзакция откатывается.
  virtual bool saveMessagesPage(const ChatCursorKey& cursorKey,
    const QVector<ChatMessage>& messages, qint64 newCursor,
    QString* error = nullptr) = 0;
  virtual bool loadCursor(const ChatCursorKey& cursorKey, qint64* afterSeq,
    QString* error = nullptr) = 0;

  // Подтверждённые сообщения комнаты, упорядоченные от старых к новым по (serverSeq, timestampMs),
  // последние limit (limit <= 0 — все).
  virtual bool loadHistory(const QString& serviceId, int limit,
    QVector<ChatMessage>* out, QString* error = nullptr) = 0;
  virtual bool containsMessage(const QString& serviceId, const QString& messageId,
    qint64* serverSeq = nullptr) = 0;

  // Добавление в outbox строго ДО сетевой отправки; повтор с тем же (serviceId, messageId)
  // не меняет messageId/text/createdAtMs.
  virtual bool enqueueOutbox(const ChatOutboxItem& item,
    QString* error = nullptr) = 0;

  // FIFO по (createdAtMs ASC, порядок вставки rowid ASC). serviceId пустой → все комнаты.
  virtual bool listOutbox(const QString& serviceId,
    QVector<ChatOutboxItem>* out, QString* error = nullptr) = 0;
  virtual bool markOutboxAttempt(const QString& serviceId,
    const QString& messageId, const QString& errorText, bool permanentFailure,
    QString* error = nullptr) = 0;

  // Удаление ТОЛЬКО после chat-ack (или явной команды сессии при reset — сессия вызывает только на ACK).
  virtual bool removeOutbox(const QString& serviceId, const QString& messageId,
    QString* error = nullptr) = 0;
};
