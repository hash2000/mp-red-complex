#pragma once

#include "Content/ChatClientModule/session/chat_client_scheduler.h"
#include "Content/ChatClientModule/session/chat_client_types.h"
#include "Content/ChatClientModule/session/chat_network_gateway.h"
#include "Content/ChatClientModule/store/i_chat_client_store.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include <functional>
#include <memory>

/// Клиентская сессия чата (только Qt Core/Network, без Qt Widgets).
///
/// Жизненный цикл:
/// 1. configure(config) — адрес сервера, TLS, пароль комнаты, pin serverPeerId, storeDir.
/// 2. setIdentity(identity) — проверяет ключи, открывает SQLCipher store и переводит
///    состояние в Offline (сеть сама не поднимается). Для входа из UserAuth передавайте
///    storeKeyHex = session->storeKey.toHex().
/// 3. connectToServer() — ручное подключение. После handshake автоматически открывает
///    initialServiceId (или выбранный openRoom), выполняет догрузку страниц истории и
///    только после перехода в Online отправляет накопленный outbox.
///
/// sendText() сначала атомарно пишет сообщение в outbox в локальном store и возвращает
/// true (очищать поле ввода нужно на true, в том числе offline). Элемент удаляется из
/// outbox ТОЛЬКО по chat-ack. История читается из store через displayMessages(), а не
/// из сигналов сети: UI перезагружает модель по messagesChanged().
///
/// В фоне вызывайте suspend() (или handleApplicationState с Qt::ApplicationState),
/// при возвращении приложения — resume()/ApplicationActive: старый backoff отменяется
/// и первая попытка соединения выполняется немедленно внутри resume().
class ChatClientSession final : public QObject {
  Q_OBJECT
public:
  using StoreFactory = std::function<std::unique_ptr<IChatClientStore>()>;
  using GatewayFactory = std::function<std::unique_ptr<IChatNetworkGateway>(
    const ChatClientIdentity&, const ChatClientConfig&)>;

  /// Пустые gatewayFactory и storeFactory означают продакшн-фабрики
  /// (CollabNetworkGateway и SqlCipherChatClientStore).
  explicit ChatClientSession(GatewayFactory gatewayFactory = {},
    StoreFactory storeFactory = {},
    std::shared_ptr<IChatScheduler> scheduler = nullptr,
    QObject* parent = nullptr);
  ~ChatClientSession() override;

  static GatewayFactory defaultGatewayFactory();
  static StoreFactory defaultStoreFactory();
  static QString defaultStoreDir();

  bool setIdentity(const ChatClientIdentity& identity, QString* error = nullptr);
  void logout();
  bool isAuthenticated() const;
  bool isStoreOpen() const;
  IChatClientStore* store() const;

  ChatSessionState state() const;
  QString statusText() const;
  QString lastError() const;
  bool canSendInActiveRoom() const;
  QString activeServiceId() const;
  QString serverPeerIdHex() const;
  QVector<ChatRoomInfo> availableRooms() const;
  /// Ручной/событийный запрос каталога (catalog-request); периодический опрос не используется.
  void requestCatalogRefresh();
  int pendingOutboxCount() const;

  ChatClientConfig config() const;
  void configure(const ChatClientConfig& config);

  bool connectToServer(QString* error = nullptr);
  bool reconnect(QString* error = nullptr);

  bool openRoom(const QString& serviceId);
  void closeRoomToList();

  bool sendText(const QString& text, QString* error = nullptr);
  void retryRejectedOutbox(const QString& serviceId = {});

  QVector<ChatDisplayMessage> displayMessages(const QString& serviceId,
    int limit = 0);

  QString historyNotice() const;
  void clearHistoryNotice();
  /// false, если сервер сообщил о лобби-режиме и пир ещё не одобрен в лобби.
  /// Для серверов без лобби-режима (старые/headless) возвращает true.
  bool isLobbyApproved() const;

  void suspend();
  void resume();
  void handleApplicationState(Qt::ApplicationState state);

signals:
  void stateChanged();
  void roomsChanged();
  void activeRoomChanged(const QString& serviceId);
  void messagesChanged(const QString& serviceId);
  void outboxChanged();
  void errorOccurred(const QString& message);
  void historyGapNotice(const QString& serviceId, const QString& message);
  void roomOpenFailed(const QString& serviceId, const QString& reason);
  void messageRejected(const QString& serviceId, const QString& messageId,
    const QString& reason, bool retryable);
  /// Строка журнала диагностики подключения (без секретов) для UI и stderr/logcat.
  void logMessage(const QString& message);
  void lobbyAccessChanged();
  void loggedOut();

private:
  class Private;
  std::unique_ptr<Private> d;
};
