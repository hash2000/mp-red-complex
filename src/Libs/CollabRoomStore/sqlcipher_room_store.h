#pragma once

#include "Libs/Collab/room/i_collab_room_store.h"

struct sqlite3;

/// Хранилище комнат SQLCipher через прямой C API sqlite3 (без Qt SQL и профиля).
class SqlCipherRoomStore final : public ICollabRoomStore {
public:
  SqlCipherRoomStore() = default;
  ~SqlCipherRoomStore() override;

  bool open(const QString& filePath, const QString& keyHex, QString* error = nullptr);
  void close();
  bool isOpen() const;

  bool loadServices(QVector<ServiceDescriptor>* out, QString* error = nullptr) override;
  bool saveService(const ServiceDescriptor& descriptor, QString* error = nullptr) override;
  bool removeService(const QString& id, QString* error = nullptr) override;

  bool saveAccessPolicy(const QString& serviceId, const AccessPolicy& policy,
    QString* error = nullptr) override;
  bool loadAccessPolicy(const QString& serviceId, AccessPolicy* out,
    QString* error = nullptr) override;

  bool saveRoomState(const QString& serviceId, const CollabRoomPersistedState& state,
    QString* error = nullptr) override;
  bool loadRoomState(const QString& serviceId, CollabRoomPersistedState* out,
    QString* error = nullptr) override;

  bool appendChatMessage(const ChatMessage& message, QString* error = nullptr) override;
  bool loadRecentChat(const QString& serviceId, int limit,
    QVector<ChatMessage>* out, QString* error = nullptr) override;
  bool appendChatMessageWithSeq(const ChatMessage& message, qint64* serverSeq,
    bool* inserted, QString* error = nullptr) override;
  bool loadChatPage(const QString& serviceId, qint64 afterSeq, int limit,
    ChatSyncStorePage* out, QString* error = nullptr) override;
  bool loadChatSeqBounds(const QString& serviceId, qint64* oldestSeq,
    qint64* latestSeq, QString* error = nullptr) override;

  bool saveRole(const QString& serviceId, const QString& subject,
    const QString& role, QString* error = nullptr) override;
  bool loadRoles(const QString& serviceId, QHash<QString, QString>* out,
    QString* error = nullptr) override;
  bool removeRole(const QString& serviceId, const QString& subject,
    QString* error = nullptr) override;

private:
  bool migrate(QString* error);
  sqlite3* db = nullptr;
};
