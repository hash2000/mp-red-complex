#pragma once

#include "Content/ChatClientModule/store/i_chat_client_store.h"

#include <QMap>

/// Не потокобезопасное in-memory хранилище с тем же контрактом, что и SQLCipher.
/// close() сбрасывает только флаг открытия — данные сохраняются для повторного open.
class InMemoryChatClientStore final : public IChatClientStore {
public:
  // Тестовый переключатель: все операции записи отказывают без изменения состояния.
  bool failWrites = false;

  InMemoryChatClientStore() = default;
  ~InMemoryChatClientStore() override = default;

  bool open(const QString& filePath, const QByteArray& keyHex,
    QString* error = nullptr) override;
  void close() override;
  bool isOpen() const override;

  bool saveMessagesPage(const ChatCursorKey& cursorKey,
    const QVector<ChatMessage>& messages, qint64 newCursor,
    QString* error = nullptr) override;
  bool loadCursor(const ChatCursorKey& cursorKey, qint64* afterSeq,
    QString* error = nullptr) override;
  bool loadHistory(const QString& serviceId, int limit,
    QVector<ChatMessage>* out, QString* error = nullptr) override;
  bool containsMessage(const QString& serviceId, const QString& messageId,
    qint64* serverSeq = nullptr) override;
  bool enqueueOutbox(const ChatOutboxItem& item,
    QString* error = nullptr) override;
  bool listOutbox(const QString& serviceId,
    QVector<ChatOutboxItem>* out, QString* error = nullptr) override;
  bool markOutboxAttempt(const QString& serviceId, const QString& messageId,
    const QString& errorText, bool permanentFailure,
    QString* error = nullptr) override;
  bool removeOutbox(const QString& serviceId, const QString& messageId,
    QString* error = nullptr) override;

private:
  bool canWrite(QString* error) const;

  bool _open = false;
  QMap<QPair<QString, QString>, ChatMessage> _messages;
  QMap<QPair<QString, QString>, QMap<QString, qint64>> _cursors; // (account, server) → room → seq
  QMap<QPair<QString, QString>, ChatOutboxItem> _outbox;
  QMap<QPair<QString, QString>, qint64> _outboxOrder;
  qint64 _nextOrder = 1;
};
