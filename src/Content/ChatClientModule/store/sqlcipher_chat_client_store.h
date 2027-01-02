#pragma once

#include "Content/ChatClientModule/store/i_chat_client_store.h"

#include <memory>

/// Локальное хранилище чата на SQLCipher (шифрование ключом storeKey из UserAuth).
class SqlCipherChatClientStore final : public IChatClientStore {
public:
  SqlCipherChatClientStore();
  ~SqlCipherChatClientStore() override;

  SqlCipherChatClientStore(const SqlCipherChatClientStore&) = delete;
  SqlCipherChatClientStore& operator=(const SqlCipherChatClientStore&) = delete;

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
  class Private;
  std::unique_ptr<Private> d;
};
