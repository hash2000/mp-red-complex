#pragma once

#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/catalog/service_descriptor.h"
#include "Libs/Collab/chat/chat_message.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVector>

struct CollabRoomPersistedState {
  quint64 epoch = 1;
  QString leaderPeerId;
  QJsonObject documentsState;
};

struct ChatSyncStorePage {
  QVector<ChatMessage> messages;
  qint64 nextCursor = 0;
  bool hasMore = false;
  qint64 oldestAvailableSeq = 0;
};

/// Узкий контракт хранения комнат для headless/модульного сервера.
/// Не зависит от QSqlDatabase, DatabasesService и профиля рабочего стола.
class ICollabRoomStore {
public:
  virtual ~ICollabRoomStore() = default;

  virtual bool loadServices(QVector<ServiceDescriptor>* out, QString* error = nullptr) = 0;
  virtual bool saveService(const ServiceDescriptor& descriptor, QString* error = nullptr) = 0;
  virtual bool removeService(const QString& id, QString* error = nullptr) = 0;

  virtual bool saveAccessPolicy(const QString& serviceId, const AccessPolicy& policy,
    QString* error = nullptr) = 0;
  virtual bool loadAccessPolicy(const QString& serviceId, AccessPolicy* out,
    QString* error = nullptr) = 0;

  virtual bool saveRoomState(const QString& serviceId,
    const CollabRoomPersistedState& state, QString* error = nullptr) = 0;
  virtual bool loadRoomState(const QString& serviceId,
    CollabRoomPersistedState* out, QString* error = nullptr) = 0;

  virtual bool appendChatMessage(const ChatMessage& message, QString* error = nullptr) = 0;
  virtual bool loadRecentChat(const QString& serviceId, int limit,
    QVector<ChatMessage>* out, QString* error = nullptr) = 0;

  /// Вставка с присвоением монотонного serverSeq и дедупликацией по (serviceId, id).
  /// Базовая реализация — совместимый fallback для простых тестовых хранилищ.
  virtual bool appendChatMessageWithSeq(const ChatMessage& message,
    qint64* serverSeq, bool* inserted, QString* error = nullptr);
  /// Чтение страницы истории из персистентного хранилища по курсору afterSeq.
  virtual bool loadChatPage(const QString& serviceId, qint64 afterSeq, int limit,
    ChatSyncStorePage* out, QString* error = nullptr);
  /// Границы serverSeq сообщений сервиса (0, 0 если истории нет).
  virtual bool loadChatSeqBounds(const QString& serviceId, qint64* oldestSeq,
    qint64* latestSeq, QString* error = nullptr);

  virtual bool saveRole(const QString& serviceId, const QString& subject,
    const QString& role, QString* error = nullptr) = 0;
  virtual bool loadRoles(const QString& serviceId, QHash<QString, QString>* out,
    QString* error = nullptr) = 0;
  /// Удаление роли субъекта; базовая реализация для простых тестовых сторов.
  virtual bool removeRole(const QString& /*serviceId*/,
    const QString& /*subject*/, QString* /*error*/ = nullptr) {
    return true;
  }
};
