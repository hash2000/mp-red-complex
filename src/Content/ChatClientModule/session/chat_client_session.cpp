#include "chat_client_session.h"

#include "Content/ChatClientModule/session/collab_network_gateway.h"
#include "Content/ChatClientModule/store/sqlcipher_chat_client_store.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/collab_messages.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QUuid>
#include <Qt>

#include <algorithm>
#include <memory>
#include <utility>

namespace {

constexpr ChannelId kControlChannel = 0;

struct GatewayCallbackGuard {
  int& counter;
  explicit GatewayCallbackGuard(int& value) : counter(value) { ++counter; }
  ~GatewayCallbackGuard() { --counter; }
};

QString normalizeEndpointHost(QString host) {
  host = host.trimmed();
  const int schemeIndex = host.indexOf(QStringLiteral("://"));
  if (schemeIndex > 0) {
    host = host.mid(schemeIndex + 3);
  }
  const int slashIndex = host.indexOf(QLatin1Char('/'));
  if (slashIndex >= 0) {
    host = host.left(slashIndex);
  }
  if (host.startsWith(QLatin1Char('[')) && host.contains(QLatin1Char(']'))) {
    const int closeIndex = host.indexOf(QLatin1Char(']'));
    return host.mid(1, closeIndex - 1);
  }
  if (host.count(QLatin1Char(':')) == 1) {
    const QString tail = host.section(QLatin1Char(':'), 1);
    bool ok = false;
    tail.toUShort(&ok);
    if (ok) {
      return host.section(QLatin1Char(':'), 0, 0);
    }
  }
  return host.trimmed();
}

bool networkSettingsChanged(const ChatClientConfig& a, const ChatClientConfig& b) {
  if (a.serverHost != b.serverHost || a.serverPort != b.serverPort
      || a.roomPassword != b.roomPassword
      || a.handshakeTimeoutMs != b.handshakeTimeoutMs
      || a.connectTimeoutMs != b.connectTimeoutMs) {
    return true;
  }
  if (a.endpoints.size() != b.endpoints.size()) {
    return true;
  }
  for (int i = 0; i < a.endpoints.size(); ++i) {
    if (a.endpoints.at(i) != b.endpoints.at(i)) {
      return true;
    }
  }
  const TcpTlsOptions& t1 = a.tlsOptions;
  const TcpTlsOptions& t2 = b.tlsOptions;
  return t1.mode != t2.mode || t1.caCertificateFiles != t2.caCertificateFiles
    || t1.pinnedServerCertSha256 != t2.pinnedServerCertSha256
    || t1.allowInsecureDev != t2.allowInsecureDev;
}

} // namespace

class ChatClientSession::Private {
public:
  ChatClientSession* q = nullptr;
  GatewayFactory gatewayFactory;
  StoreFactory storeFactory;
  std::shared_ptr<IChatScheduler> scheduler;

  ChatClientConfig config;
  ChatClientIdentity identity;
  IdentityCard card;
  bool authenticated = false;

  std::unique_ptr<IChatNetworkGateway> gateway;
  bool gatewayNeedsRebuild = false;
  std::unique_ptr<IChatClientStore> store;

  ChatSessionState currentState = ChatSessionState::LoggedOut;
  QVector<ChatRoomInfo> rooms;
  QString activeRoom;
  QString notice;
  QString lastErrorText;
  bool lobbyStateKnown = false;
  bool lobbyApproved = true;
  QString guestRoomId = QStringLiteral("guest-lobby");
  bool guestAutoOpenTried = false;

  bool handshakeDone = false;
  PeerId connectedServerPeer;
  QString connectedServerHex;
  bool catalogRequested = false;

  bool joinInFlight = false;
  bool syncPageInFlight = false;
  QString joinedServiceId;
  bool lastJoinedCanSend = true;
  qint64 confirmedCursor = 0;
  QVector<ChatMessage> liveBuffer;
  int syncCatchUpRounds = 0;
  bool gapNoticeEmitted = false;

  QSet<QString> outboxSentInFlight;
  QHash<QString, QString> rejectedOutboxIds;
  int outboxCount = 0;
  bool autoOpenedOutboxForConnection = false;

  int backoffAttempt = 0;
  int endpointCursor = 0;

  IChatScheduler::TaskHandle reconnectTask = 0;
  IChatScheduler::TaskHandle connectWatchdogTask = 0;
  IChatScheduler::TaskHandle joinWatchdogTask = 0;
  IChatScheduler::TaskHandle syncWatchdogTask = 0;

  quint64 generation = 1;
  quint64 attemptSerial = 0;
  bool stoppingIntentionally = false;
  int inGatewayCallback = 0;

  explicit Private(ChatClientSession* owner)
    : q(owner) {
  }

  void logLine(const QString& line) {
    qInfo().noquote() << QStringLiteral("[ChatClient]") << line;
    emit q->logMessage(line);
  }

  void setState(ChatSessionState next) {
    if (currentState != next) {
      currentState = next;
      logLine(QStringLiteral("Состояние: %1").arg(chatSessionStateName(next)));
      emit q->stateChanged();
    }
  }

  void cancelHandle(IChatScheduler::TaskHandle& handle) {
    if (handle != 0 && scheduler) {
      scheduler->cancel(handle);
    }
    handle = 0;
  }

  void cancelAllTasks() {
    cancelHandle(reconnectTask);
    cancelHandle(connectWatchdogTask);
    cancelHandle(joinWatchdogTask);
    cancelHandle(syncWatchdogTask);
  }

  void cancelWatchdogs() {
    cancelHandle(connectWatchdogTask);
    cancelHandle(joinWatchdogTask);
    cancelHandle(syncWatchdogTask);
  }

  void resetConnectionSessionState() {
    handshakeDone = false;
    connectedServerPeer.clear();
    connectedServerHex.clear();
    catalogRequested = false;
    joinInFlight = false;
    syncPageInFlight = false;
    joinedServiceId.clear();
    lastJoinedCanSend = true;
    confirmedCursor = 0;
    liveBuffer.clear();
    syncCatchUpRounds = 0;
    outboxSentInFlight.clear();
    autoOpenedOutboxForConnection = false;
    lobbyStateKnown = false;
    lobbyApproved = true;
    guestAutoOpenTried = false;
  }

  void maybeAutoOpenGuestRoom() {
    if (!lobbyStateKnown || lobbyApproved || guestAutoOpenTried) {
      return;
    }
    if (currentState != ChatSessionState::Online || !activeRoom.isEmpty()
      || !handshakeDone || !gateway || !isStoreHealthy()) {
      return;
    }
    guestAutoOpenTried = true;
    logLine(QStringLiteral("Лобби требует одобрения — автоматический вход в гостевую комнату (%1).").arg(guestRoomId));
    openRoomForSession(guestRoomId);
  }

  void applyLobbyState(bool approved, const QString& guestId) {
    const bool wasApproved = lobbyApproved;
    lobbyStateKnown = true;
    lobbyApproved = approved;
    if (!guestId.trimmed().isEmpty()) {
      guestRoomId = guestId.trimmed();
    }
    emit q->lobbyAccessChanged();
    if (lobbyApproved) {
      if (activeRoom == guestRoomId) {
        q->closeRoomToList();
      }
      rooms.removeIf([this](const ChatRoomInfo& info) {
        return info.serviceId == guestRoomId;
      });
      emit q->roomsChanged();
      if (!wasApproved) {
        q->requestCatalogRefresh();
      }
    }
    else {
      maybeAutoOpenGuestRoom();
    }
  }

  QString ownAuthorSubject() const {
    return QStringLiteral("user:") + identity.keys.userHash;
  }

  ChatCursorKey cursorKeyFor(const QString& serviceId) const {
    ChatCursorKey key;
    key.accountUserHash = identity.keys.userHash;
    key.serverIdentity = connectedServerHex;
    key.roomId = serviceId;
    return key;
  }

  void refreshOutboxCount() {
    outboxCount = 0;
    if (store && store->isOpen()) {
      QVector<ChatOutboxItem> items;
      if (store->listOutbox(QString(), &items, nullptr)) {
        outboxCount = items.size();
      }
    }
  }

  bool isStoreHealthy() const {
    return store && store->isOpen();
  }

  void ensureGateway() {
    if (gateway) {
      return;
    }
    gateway = gatewayFactory ? gatewayFactory(identity, config) : nullptr;
    if (!gateway) {
      gateway = ChatClientSession::defaultGatewayFactory()(identity, config);
    }
    if (!gateway) {
      return;
    }
    connectGatewaySignals();
    gatewayNeedsRebuild = false;
  }

  void connectGatewaySignals() {
    IChatNetworkGateway* gw = gateway.get();
    QObject::connect(gw, &IChatNetworkGateway::peerConnected, q,
      [this](const PeerSessionInfo& session) {
        GatewayCallbackGuard guard(inGatewayCallback);
        onPeerConnected(session);
      });
    QObject::connect(gw, &IChatNetworkGateway::peerDisconnected, q,
      [this](const PeerId& peer, DisconnectReason reason) {
        GatewayCallbackGuard guard(inGatewayCallback);
        onPeerDisconnected(peer, reason);
      });
    QObject::connect(gw, &IChatNetworkGateway::messageReceived, q,
      [this](const PeerId& peer, ChannelId channel, const QByteArray& payload) {
        GatewayCallbackGuard guard(inGatewayCallback);
        onMessageReceived(peer, channel, payload);
      });
    QObject::connect(gw, &IChatNetworkGateway::transportError, q,
      [this](const QString& contextName, const QString& message) {
        GatewayCallbackGuard guard(inGatewayCallback);
        onTransportError(contextName, message);
      });
  }

  void stopGatewayNow() {
    if (!gateway) {
      return;
    }
    const bool previous = stoppingIntentionally;
    stoppingIntentionally = true;
    gateway->stop();
    stoppingIntentionally = previous;
  }

  void stopGatewaySafe() {
    if (!gateway) {
      return;
    }
    if (inGatewayCallback > 0) {
      const quint64 serial = attemptSerial;
      QTimer::singleShot(0, q, [this, serial]() {
        if (serial != attemptSerial) {
          return;
        }
        stopGatewayNow();
      });
    }
    else {
      stopGatewayNow();
    }
  }

  void teardownGatewayObject() {
    if (!gateway) {
      return;
    }
    const bool previous = stoppingIntentionally;
    stoppingIntentionally = true;
    QObject::disconnect(gateway.get(), nullptr, q, nullptr);
    gateway->stop();
    gateway.reset();
    stoppingIntentionally = previous;
  }

  QVector<ChatServerEndpoint> buildEndpointList() const {
    QVector<ChatServerEndpoint> result;
    auto append = [&result](const QString& rawHost, quint16 port) {
      const QString host = normalizeEndpointHost(rawHost);
      if (host.isEmpty() || port == 0) {
        return;
      }
      for (const auto& existing : result) {
        if (existing.host.compare(host, Qt::CaseInsensitive) == 0
            && existing.port == port) {
          return;
        }
      }
      result.append({host, port});
    };
    append(config.serverHost, config.serverPort);
    for (const auto& ep : config.endpoints) {
      append(ep.host, ep.port);
    }
    return result;
  }

  void reportHistoryGap(const QString& message) {
    if (gapNoticeEmitted) {
      return;
    }
    gapNoticeEmitted = true;
    notice = message;
    emit q->historyGapNotice(activeRoom, notice);
  }

  void startConnectionAttempt() {
    if (!authenticated || !isStoreHealthy()
        || currentState == ChatSessionState::Suspended
        || currentState == ChatSessionState::LoggedOut) {
      return;
    }
    if (inGatewayCallback > 0) {
      const quint64 gen = ++generation;
      QTimer::singleShot(0, q, [this, gen]() {
        if (gen == generation) {
          startConnectionAttempt();
        }
      });
      return;
    }

    cancelAllTasks();
    stopGatewayNow();
    if (gatewayNeedsRebuild) {
      teardownGatewayObject();
      gatewayNeedsRebuild = false;
    }
    ensureGateway();
    ++generation;
    ++attemptSerial;
    resetConnectionSessionState();

    if (!gateway) {
      lastErrorText = QStringLiteral("Не удалось создать сетевой шлюз.");
      setState(ChatSessionState::Offline);
      scheduleReconnect();
      return;
    }

    const QVector<ChatServerEndpoint> endpoints = buildEndpointList();
    if (endpoints.isEmpty()) {
      lastErrorText = QStringLiteral("Не задан адрес сервера.");
      emit q->errorOccurred(lastErrorText);
      setState(ChatSessionState::Offline);
      endpointCursor = endpointCursor + 1;
      scheduleReconnect();
      return;
    }

    const ChatServerEndpoint endpoint =
      endpoints.at(endpointCursor % endpoints.size());
    QString tlsDescription = QStringLiteral("Plain TCP без TLS");
    if (config.tlsOptions.mode == TcpTlsMode::TlsRequired) {
      if (config.tlsOptions.allowInsecureDev) {
        tlsDescription = QStringLiteral("TLS без проверки сертификата (dev)");
      }
      else if (!config.tlsOptions.pinnedServerCertSha256.isEmpty()) {
        tlsDescription = QStringLiteral("TLS pin отпечатка");
      }
      else {
        tlsDescription = QStringLiteral("TLS проверка CA");
      }
    }
    const QString expectedPin = config.expectedServerPeerIdHex.trimmed().isEmpty()
      ? QStringLiteral("не задан") : config.expectedServerPeerIdHex.trimmed();
    logLine(QStringLiteral("Попытка подключения к %1:%2; защита: %3; ожидаемый serverPeerId: %4")
      .arg(endpoint.host).arg(endpoint.port).arg(tlsDescription, expectedPin));
    setState(ChatSessionState::Connecting);

    QString startError;
    if (!gateway->isRunning() && !gateway->start(&startError)) {
      handleAttemptFailed(startError.isEmpty()
        ? QStringLiteral("Не удалось запустить сетевой транспорт.") : startError);
      return;
    }

    QString connectError;
    if (!gateway->connectToEndpoint(endpoint.host, endpoint.port,
        config.roomPassword, &connectError)) {
      handleAttemptFailed(connectError.isEmpty()
        ? QStringLiteral("Не удалось подключиться к серверу.") : connectError);
      return;
    }

    const quint64 gen = generation;
    const int watchdogMs = qMax(1000,
      qMax(100, config.connectTimeoutMs) + qMax(100, config.handshakeTimeoutMs) + 2000);
    connectWatchdogTask = scheduler->schedule(watchdogMs, [this, gen]() {
      connectWatchdogTask = 0;
      if (gen != generation) {
        return;
      }
      if (currentState == ChatSessionState::Connecting && !handshakeDone) {
        handleAttemptFailed(QStringLiteral("Таймаут подключения к серверу."));
      }
    });
  }

  void scheduleReconnect() {
    if (!authenticated || currentState == ChatSessionState::Suspended
        || currentState == ChatSessionState::LoggedOut || reconnectTask != 0) {
      return;
    }
    const qint64 base = qMax<qint64>(50, config.reconnectBaseDelayMs);
    const qint64 maxDelay = qMax<qint64>(base, config.reconnectMaxDelayMs);
    const qint64 expDelay = qMin<qint64>(maxDelay,
      base << qMin(backoffAttempt, 20));
    const double jitter = qBound(0.0, config.reconnectJitterRatio, 0.95);
    double factor = 1.0;
    if (jitter > 0.0) {
      factor = 1.0 + (QRandomGenerator::global()->generateDouble() * 2.0 - 1.0) * jitter;
    }
    const int delayMs = static_cast<int>(qBound<qint64>(1,
      qRound64(expDelay * factor), maxDelay * 2));
    ++backoffAttempt;

    const quint64 gen = generation;
    reconnectTask = scheduler->schedule(delayMs, [this, gen]() {
      reconnectTask = 0;
      if (gen != generation || !authenticated
          || currentState == ChatSessionState::Suspended
          || currentState == ChatSessionState::LoggedOut) {
        return;
      }
      startConnectionAttempt();
    });
    setState(ChatSessionState::Offline);
  }

  void handleAttemptFailed(const QString& reason) {
    if (currentState == ChatSessionState::LoggedOut
        || currentState == ChatSessionState::Suspended) {
      return;
    }
    if (currentState == ChatSessionState::Offline && reconnectTask != 0) {
      return;
    }
    cancelWatchdogs();
    cancelHandle(reconnectTask);
    stopGatewaySafe();
    ++generation;
    resetConnectionSessionState();
    if (!reason.isEmpty()) {
      lastErrorText = reason;
      qWarning().noquote() << QStringLiteral("ChatClientSession offline:") << reason;
      emit q->errorOccurred(reason);
      emit q->logMessage(QStringLiteral("Причина отказа: ") + reason);
    }
    endpointCursor = endpointCursor + 1;
    setState(ChatSessionState::Offline);
    scheduleReconnect();
  }

  void handleStoreWriteFailure(const QString& storeError) {
    const QString text = QStringLiteral("Ошибка локального хранилища чата: %1")
      .arg(storeError);
    lastErrorText = text;
    handleAttemptFailed(text);
  }

  void beginJoinAndSyncForActiveRoom() {
    if (!handshakeDone || connectedServerPeer.isEmpty() || activeRoom.isEmpty()
        || !isStoreHealthy()) {
      return;
    }
    if (joinInFlight || joinedServiceId == activeRoom) {
      return;
    }
    cancelHandle(joinWatchdogTask);
    cancelHandle(syncWatchdogTask);
    joinInFlight = true;
    syncPageInFlight = false;
    joinedServiceId.clear();
    lastJoinedCanSend = true;
    liveBuffer.clear();
    syncCatchUpRounds = 0;
    gapNoticeEmitted = false;
    notice.clear();
    setState(ChatSessionState::Synchronizing);

    const QString roomSnapshot = activeRoom;
    QString sendError;
    if (!gateway->send(connectedServerPeer, kControlChannel,
        ChatSyncMessages::encodeChatJoin(roomSnapshot), &sendError)) {
      handleAttemptFailed(sendError.isEmpty()
        ? QStringLiteral("Не удалось отправить chat-join.") : sendError);
      return;
    }

    const quint64 gen = generation;
    joinWatchdogTask = scheduler->schedule(qMax(1, config.joinTimeoutMs),
      [this, gen, roomSnapshot]() {
        joinWatchdogTask = 0;
        if (gen != generation || !joinInFlight || activeRoom != roomSnapshot
            || currentState != ChatSessionState::Synchronizing) {
          return;
        }
        handleAttemptFailed(QStringLiteral("Таймаут ответа сервера на chat-join."));
      });
  }

  void requestSyncPage() {
    if (!handshakeDone || connectedServerPeer.isEmpty() || activeRoom.isEmpty()
        || syncPageInFlight || !isStoreHealthy()) {
      return;
    }
    syncPageInFlight = true;
    const int limit = qBound(1, config.pageLimit,
      ChatSyncMessages::kMaxSyncPageLimit);
    QString sendError;
    if (!gateway->send(connectedServerPeer, kControlChannel,
        ChatSyncMessages::encodeChatSyncRequest(activeRoom, confirmedCursor, limit),
        &sendError)) {
      syncPageInFlight = false;
      handleAttemptFailed(sendError.isEmpty()
        ? QStringLiteral("Не удалось запросить страницу истории.") : sendError);
      return;
    }

    const quint64 gen = generation;
    const QString roomSnapshot = activeRoom;
    syncWatchdogTask = scheduler->schedule(qMax(1, config.syncPageTimeoutMs),
      [this, gen, roomSnapshot]() {
        syncWatchdogTask = 0;
        if (gen != generation || !syncPageInFlight
            || activeRoom != roomSnapshot
            || currentState != ChatSessionState::Synchronizing) {
          return;
        }
        handleAttemptFailed(QStringLiteral("Таймаут догрузки страницы истории."));
      });
  }

  void finishSyncAndMergeLive() {
    if (!isStoreHealthy()) {
      return;
    }
    const ChatCursorKey key = cursorKeyFor(activeRoom);
    qint64 contiguousCursor = confirmedCursor;
    QVector<qint64> seqs;
    seqs.reserve(liveBuffer.size());
    for (const ChatMessage& m : liveBuffer) {
      if (m.serverSeq > 0) {
        seqs.append(m.serverSeq);
      }
    }
    std::sort(seqs.begin(), seqs.end());
    for (const qint64 seq : seqs) {
      if (seq == contiguousCursor + 1) {
        contiguousCursor = seq;
      }
    }

    if (!liveBuffer.isEmpty()) {
      QString storeError;
      if (!store->saveMessagesPage(key, liveBuffer, contiguousCursor, &storeError)) {
        handleStoreWriteFailure(storeError);
        return;
      }
    }
    qint64 loadedCursor = contiguousCursor;
    if (store->loadCursor(key, &loadedCursor, nullptr)) {
      confirmedCursor = loadedCursor;
    }
    else {
      confirmedCursor = qMax(confirmedCursor, contiguousCursor);
    }

    bool hasAheadOfCursor = false;
    for (const ChatMessage& m : liveBuffer) {
      if (m.serverSeq == 0 || m.serverSeq > confirmedCursor) {
        hasAheadOfCursor = true;
        break;
      }
    }
    liveBuffer.clear();

    if (hasAheadOfCursor && syncCatchUpRounds < 5) {
      ++syncCatchUpRounds;
      syncPageInFlight = false;
      requestSyncPage();
      return;
    }
    enterOnline();
  }

  void enterOnline() {
    cancelWatchdogs();
    handshakeDone = true;
    backoffAttempt = 0;
    endpointCursor = 0;
    syncCatchUpRounds = 0;
    setState(ChatSessionState::Online);
    if (!activeRoom.isEmpty()) {
      emit q->messagesChanged(activeRoom);
      flushOutbox();
      return;
    }
    if (!autoOpenedOutboxForConnection && isStoreHealthy()) {
      QVector<ChatOutboxItem> pending;
      if (store->listOutbox(QString(), &pending, nullptr) && !pending.isEmpty()) {
        autoOpenedOutboxForConnection = true;
        openRoomForSession(pending.first().serviceId);
      }
    }
  }

  void openRoomForSession(const QString& serviceId) {
    if (serviceId == activeRoom) {
      if (handshakeDone && (currentState == ChatSessionState::Online
          || currentState == ChatSessionState::Synchronizing)) {
        beginJoinAndSyncForActiveRoom();
      }
      return;
    }
    const QString oldRoom = activeRoom;
    cancelHandle(joinWatchdogTask);
    cancelHandle(syncWatchdogTask);
    joinInFlight = false;
    syncPageInFlight = false;
    joinedServiceId.clear();
    liveBuffer.clear();
    syncCatchUpRounds = 0;
    notice.clear();
    confirmedCursor = 0;
    lastJoinedCanSend = true;

    if (!oldRoom.isEmpty() && handshakeDone && gateway) {
      QJsonObject leave;
      leave.insert(QStringLiteral("v"), 1);
      leave.insert(QStringLiteral("type"), QStringLiteral("service-leave"));
      leave.insert(QStringLiteral("service"), oldRoom);
      gateway->send(connectedServerPeer, kControlChannel,
        QJsonDocument(leave).toJson(QJsonDocument::Compact), nullptr);
    }

    activeRoom = serviceId;
    emit q->activeRoomChanged(activeRoom);
    emit q->messagesChanged(activeRoom);

    if (handshakeDone) {
      beginJoinAndSyncForActiveRoom();
    }
  }

  void flushOutbox() {
    if (currentState != ChatSessionState::Online || !handshakeDone || !gateway
        || connectedServerPeer.isEmpty() || activeRoom.isEmpty()
        || !isStoreHealthy()) {
      return;
    }
    QVector<ChatOutboxItem> items;
    if (!store->listOutbox(activeRoom, &items, nullptr)) {
      return;
    }
    for (const ChatOutboxItem& item : items) {
      if (outboxSentInFlight.contains(item.messageId)
          || rejectedOutboxIds.contains(item.messageId)) {
        continue;
      }
      ChatMessage message;
      message.id = item.messageId;
      message.serviceId = item.serviceId;
      message.author = ownAuthorSubject();
      message.authorName = item.authorName;
      message.text = item.text;
      message.timestampMs = item.createdAtMs;
      message.kind = QStringLiteral("text");
      message.version = 1;

      QString sendError;
      if (gateway->send(connectedServerPeer, kControlChannel,
          ChatMessages::encode(message), &sendError)) {
        outboxSentInFlight.insert(item.messageId);
        store->markOutboxAttempt(item.serviceId, item.messageId, QString(), false,
          nullptr);
      }
      else {
        store->markOutboxAttempt(item.serviceId, item.messageId, sendError, false,
          nullptr);
        break;
      }
    }
    emit q->outboxChanged();
  }

  void onPeerConnected(const PeerSessionInfo& session) {
    if (stoppingIntentionally || !authenticated
        || currentState != ChatSessionState::Connecting || handshakeDone) {
      return;
    }
    const PeerId actualPeer = normalizePeerId(session.id);
    const PeerId expectedPeer =
      normalizePeerId(config.expectedServerPeerIdHex.trimmed().toLatin1());
    if (!config.expectedServerPeerIdHex.trimmed().isEmpty()
        && (expectedPeer.isEmpty() || actualPeer != expectedPeer)) {
      lastErrorText = QStringLiteral(
        "Сервер не соответствует ожидаемому serverPeerId (проверка подлинности сервера не пройдена). Ожидался %1, сервер представился %2 — в комнату не вошли, outbox не отправлялся.")
        .arg(config.expectedServerPeerIdHex.trimmed(), QString::fromLatin1(session.id));
      logLine(QStringLiteral("Проверка ID сервера провалена: ожидался %1, фактический %2")
        .arg(config.expectedServerPeerIdHex.trimmed(), QString::fromLatin1(session.id)));
      handleAttemptFailed(lastErrorText);
      return;
    }

    handshakeDone = true;
    connectedServerPeer = actualPeer.isEmpty() ? session.id : actualPeer;
    connectedServerHex = QString::fromLatin1(connectedServerPeer);
    cancelHandle(connectWatchdogTask);
    logLine(QStringLiteral("Handshake и проверка сервера пройдены, serverPeerId=%1")
      .arg(QString::fromLatin1(connectedServerPeer)));

    if (!catalogRequested) {
      catalogRequested = true;
      gateway->send(connectedServerPeer, kControlChannel,
        CatalogMessages::encodeCatalogRequest(0), nullptr);
    }

    if (!activeRoom.isEmpty()) {
      beginJoinAndSyncForActiveRoom();
    }
    else {
      backoffAttempt = 0;
      endpointCursor = 0;
      setState(ChatSessionState::Online);
    }
  }

  void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) {
    Q_UNUSED(peer);
    Q_UNUSED(reason);
    if (stoppingIntentionally || currentState == ChatSessionState::Suspended
        || currentState == ChatSessionState::LoggedOut) {
      return;
    }
    handleAttemptFailed(QStringLiteral("Соединение с сервером потеряно."));
  }

  void onTransportError(const QString& contextName, const QString& message) {
    qWarning().noquote() << QStringLiteral("ChatClient transport [%1]:").arg(contextName)
      << message;
    if (stoppingIntentionally || currentState == ChatSessionState::Suspended
        || currentState == ChatSessionState::LoggedOut) {
      return;
    }
    if (currentState == ChatSessionState::Offline) {
      return;
    }
    handleAttemptFailed(message);
  }

  void onMessageReceived(const PeerId& peer, ChannelId channel,
    const QByteArray& payload) {
    Q_UNUSED(channel);
    if (stoppingIntentionally || !authenticated
        || currentState == ChatSessionState::Suspended
        || currentState == ChatSessionState::LoggedOut) {
      return;
    }
    QString decodeError;
    const auto envelope = CollabMessages::decode(payload, &decodeError);
    if (!envelope) {
      return;
    }
    const QString& type = envelope->type;
    const QJsonObject& body = envelope->body;

    if (type == QLatin1String("catalog-response")) {
      const auto catalog = CatalogMessages::decodeCatalogResponse(body, &decodeError);
      if (catalog) {
        QVector<ChatRoomInfo> nextRooms;
        for (const ServiceDescriptor& descriptor : catalog->services()) {
          // Чат-клиент (в т.ч. Android) показывает только чат-сервисы, не доски.
          if (!descriptor.document.documentClass.toLower().contains(
            QLatin1String("chat"))) {
            continue;
          }
          ChatRoomInfo info;
          info.serviceId = descriptor.id;
          info.title = descriptor.name.isEmpty()
            ? (descriptor.document.title.isEmpty() ? descriptor.id
              : descriptor.document.title)
            : descriptor.name;
          info.documentId = descriptor.document.id;
          info.enabled = descriptor.enabled;
          nextRooms.append(info);
        }
        rooms = nextRooms;
        emit q->roomsChanged();
        maybeAutoOpenGuestRoom();
      }
      return;
    }

    if (type == QLatin1String("catalog-changed")) {
      if (handshakeDone && gateway && peer == connectedServerPeer) {
        gateway->send(connectedServerPeer, kControlChannel,
          CatalogMessages::encodeCatalogRequest(0), nullptr);
      }
      return;
    }

    if (!handshakeDone || connectedServerPeer.isEmpty()
        || peer != connectedServerPeer) {
      return;
    }

    if (type == QLatin1String("lobby-state")) {
      applyLobbyState(body.value(QStringLiteral("approved")).toBool(true),
        body.value(QStringLiteral("guestRoom")).toString());
      return;
    }

    if (type == QLatin1String("lobby-approved")) {
      applyLobbyState(true, QString());
      logLine(QStringLiteral("Допуск в лобби подтверждён сервером — список доступных чатов обновлён."));
      return;
    }

    if (type == QLatin1String("lobby-denied")) {
      const QString reason = body.value(QStringLiteral("reason")).toString(
        QStringLiteral("Одобрение входа в лобби отклонено модератором или администратором сервера."));
      lastErrorText = reason;
      logLine(QStringLiteral("Отказ допуска в лобби: %1").arg(reason));
      emit q->errorOccurred(reason);
      return;
    }

    if (type == QLatin1String("chat-joined")) {
      ChatSyncMessages::ChatJoinedInfo info;
      if (!ChatSyncMessages::decodeChatJoined(body, &info, &decodeError)) {
        return;
      }
      if (currentState != ChatSessionState::Synchronizing || !joinInFlight
          || info.serviceId != activeRoom) {
        return;
      }
      cancelHandle(joinWatchdogTask);
      joinInFlight = false;
      joinedServiceId = activeRoom;
      lastJoinedCanSend = info.canSend;

      qint64 cursor = 0;
      const ChatCursorKey key = cursorKeyFor(activeRoom);
      if (store && store->isOpen()) {
        if (!store->loadCursor(key, &cursor, &decodeError)) {
          handleStoreWriteFailure(decodeError);
          return;
        }
      }
      confirmedCursor = cursor;
      if (info.oldestAvailableSeq > 0
          && confirmedCursor + 1 < info.oldestAvailableSeq) {
        reportHistoryGap(QStringLiteral(
          "Ранняя история чата недоступна на сервере: первая доступная запись №%1 (локальный курсор %2).")
          .arg(info.oldestAvailableSeq).arg(confirmedCursor));
      }
      requestSyncPage();
      return;
    }

    if (type == QLatin1String("chat-sync-page")) {
      ChatSyncMessages::ChatSyncPageData page;
      if (!ChatSyncMessages::decodeChatSyncPage(body, &page, &decodeError)) {
        return;
      }
      if (currentState != ChatSessionState::Synchronizing || !syncPageInFlight
          || page.serviceId != activeRoom) {
        return;
      }
      cancelHandle(syncWatchdogTask);
      if (page.hasMore && page.nextCursor <= confirmedCursor) {
        // Устаревшая/дублирующая страница без продвижения курсора игнорируется;
        // sync-watchdog продолжает контролировать реальный ответ сервера.
        return;
      }
      if (page.oldestAvailableSeq > 0
          && confirmedCursor + 1 < page.oldestAvailableSeq) {
        reportHistoryGap(QStringLiteral(
          "Часть старой истории отсутствует на сервере: доступна начиная с №%1 (курсор %2).")
          .arg(page.oldestAvailableSeq).arg(confirmedCursor));
      }
      else if (!page.messages.isEmpty() && page.messages.first().serverSeq > 0
          && page.messages.first().serverSeq > confirmedCursor + 1) {
        reportHistoryGap(QStringLiteral(
          "В истории есть недоступный промежуток перед записью №%1 (курсор %2).")
          .arg(page.messages.first().serverSeq).arg(confirmedCursor));
      }

      const qint64 commitCursor = qMax(confirmedCursor, page.nextCursor);
      const ChatCursorKey key = cursorKeyFor(activeRoom);
      QString storeError;
      if (!store || !store->isOpen()
          || !store->saveMessagesPage(key, page.messages, commitCursor, &storeError)) {
        syncPageInFlight = false;
        handleStoreWriteFailure(storeError.isEmpty()
          ? QStringLiteral("Хранилище не открыто.") : storeError);
        return;
      }
      qint64 loadedCursor = commitCursor;
      if (store->loadCursor(key, &loadedCursor, nullptr)) {
        confirmedCursor = loadedCursor;
      }
      else {
        confirmedCursor = commitCursor;
      }
      emit q->messagesChanged(activeRoom);

      syncPageInFlight = false;
      if (page.hasMore) {
        requestSyncPage();
      }
      else {
        finishSyncAndMergeLive();
      }
      return;
    }

    if (type == QLatin1String("chat-message")) {
      const auto message = ChatMessage::fromJson(body, &decodeError);
      if (!message || message->id.isEmpty() || message->serviceId != activeRoom
          || activeRoom.isEmpty()) {
        return;
      }
      if (currentState == ChatSessionState::Synchronizing) {
        liveBuffer.append(*message);
        return;
      }
      if (currentState != ChatSessionState::Online || !isStoreHealthy()) {
        return;
      }

      if (message->serverSeq > 0 && message->serverSeq > confirmedCursor + 1) {
        liveBuffer.append(*message);
        setState(ChatSessionState::Synchronizing);
        syncPageInFlight = false;
        requestSyncPage();
        return;
      }

      const qint64 newCursor =
        (message->serverSeq > 0 && message->serverSeq == confirmedCursor + 1)
        ? message->serverSeq : confirmedCursor;
      const ChatCursorKey key = cursorKeyFor(activeRoom);
      QString storeError;
      if (!store->saveMessagesPage(key, {*message}, newCursor, &storeError)) {
        handleStoreWriteFailure(storeError);
        return;
      }
      qint64 loadedCursor = newCursor;
      if (store->loadCursor(key, &loadedCursor, nullptr)) {
        confirmedCursor = loadedCursor;
      }
      else {
        confirmedCursor = qMax(confirmedCursor, newCursor);
      }
      emit q->messagesChanged(message->serviceId);
      return;
    }

    if (type == QLatin1String("chat-ack")) {
      ChatSyncMessages::ChatAck ack;
      if (!ChatSyncMessages::decodeChatAck(body, &ack, &decodeError)
          || ack.messageId.isEmpty() || !isStoreHealthy()) {
        return;
      }
      const QString serviceId = ack.serviceId.isEmpty() ? activeRoom : ack.serviceId;
      QString storeError;
      if (!store->removeOutbox(serviceId, ack.messageId, &storeError)) {
        qWarning().noquote() << QStringLiteral("Outbox remove failed:") << storeError;
      }
      outboxSentInFlight.remove(ack.messageId);
      rejectedOutboxIds.remove(ack.messageId);
      refreshOutboxCount();
      emit q->outboxChanged();
      emit q->messagesChanged(serviceId);
      return;
    }

    if (type == QLatin1String("chat-error")) {
      ChatSyncMessages::ChatError chatError;
      if (!ChatSyncMessages::decodeChatError(body, &chatError, &decodeError)) {
        return;
      }
      const QString serviceId = chatError.serviceId.isEmpty() ? activeRoom
        : chatError.serviceId;
      lastErrorText = chatError.reason;
      if (!chatError.messageId.isEmpty()) {
        if (isStoreHealthy()) {
          store->markOutboxAttempt(serviceId, chatError.messageId, chatError.reason,
            false, nullptr);
        }
        outboxSentInFlight.remove(chatError.messageId);
        if (!chatError.retryable) {
          rejectedOutboxIds.insert(chatError.messageId, serviceId);
        }
        refreshOutboxCount();
        emit q->messageRejected(serviceId, chatError.messageId, chatError.reason,
          chatError.retryable);
        emit q->errorOccurred(chatError.reason);
        emit q->outboxChanged();
        emit q->messagesChanged(serviceId);
        return;
      }

      emit q->errorOccurred(chatError.reason);
      if (serviceId == activeRoom && currentState == ChatSessionState::Synchronizing) {
        if (!chatError.retryable) {
          cancelHandle(joinWatchdogTask);
          cancelHandle(syncWatchdogTask);
          joinInFlight = false;
          syncPageInFlight = false;
          joinedServiceId.clear();
          liveBuffer.clear();
          const QString failedRoom = activeRoom;
          activeRoom.clear();
          emit q->activeRoomChanged(QString());
          emit q->roomOpenFailed(failedRoom, chatError.reason);
          if (handshakeDone && gateway && gateway->isRunning()) {
            setState(ChatSessionState::Online);
            maybeAutoOpenGuestRoom();
          }
          else {
            handleAttemptFailed(chatError.reason);
          }
        }
        else {
          handleAttemptFailed(chatError.reason);
        }
      }
    }
  }

  void shutdown() {
    ++generation;
    ++attemptSerial;
    cancelAllTasks();
    teardownGatewayObject();
    if (store) {
      store->close();
      store.reset();
    }
    authenticated = false;
    identity.keys.wipe();
    identity.storeKeyHex.fill('0');
    identity.storeKeyHex.clear();
    card = IdentityCard();
    liveBuffer.clear();
    outboxSentInFlight.clear();
    rejectedOutboxIds.clear();
  }
};

ChatClientSession::ChatClientSession(GatewayFactory gatewayFactory,
  StoreFactory storeFactory, std::shared_ptr<IChatScheduler> scheduler,
  QObject* parent)
  : QObject(parent)
  , d(std::make_unique<Private>(this)) {
  d->gatewayFactory = std::move(gatewayFactory);
  d->storeFactory = std::move(storeFactory);
  d->scheduler = scheduler ? std::move(scheduler)
    : std::make_shared<QtChatScheduler>(this);
}

ChatClientSession::~ChatClientSession() {
  d->shutdown();
}

ChatClientSession::GatewayFactory ChatClientSession::defaultGatewayFactory() {
  return [](const ChatClientIdentity& identity, const ChatClientConfig& config)
      -> std::unique_ptr<IChatNetworkGateway> {
    return std::make_unique<CollabNetworkGateway>(identity, config);
  };
}

ChatClientSession::StoreFactory ChatClientSession::defaultStoreFactory() {
  return []() -> std::unique_ptr<IChatClientStore> {
    return std::make_unique<SqlCipherChatClientStore>();
  };
}

QString ChatClientSession::defaultStoreDir() {
  return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
    .filePath(QStringLiteral("chat-store"));
}

bool ChatClientSession::setIdentity(const ChatClientIdentity& identity,
  QString* error) {
  auto failWith = [error](const QString& message) {
    if (error) {
      *error = message;
    }
    return false;
  };
  if (!identity.keys.isValid()) {
    return failWith(QStringLiteral("Ключи идентичности недействительны."));
  }
  if (identity.storeKeyHex.trimmed().isEmpty()) {
    return failWith(QStringLiteral("Ключ локального хранилища чата пуст."));
  }
  if (d->authenticated || d->currentState != ChatSessionState::LoggedOut) {
    logout();
  }

  std::unique_ptr<IChatClientStore> nextStore = d->storeFactory
    ? d->storeFactory() : defaultStoreFactory()();
  if (!nextStore) {
    return failWith(QStringLiteral("Не удалось создать локальное хранилище чата."));
  }
  const QString dir = d->config.storeDir.trimmed().isEmpty() ? defaultStoreDir()
    : d->config.storeDir;
  const QString dbPath = QDir(dir).filePath(
    QStringLiteral("chat_%1.db").arg(identity.keys.userHash));
  QString openError;
  if (!nextStore->open(dbPath, identity.storeKeyHex.trimmed(), &openError)) {
    nextStore->close();
    d->currentState = ChatSessionState::LoggedOut;
    emit errorOccurred(openError.isEmpty()
      ? QStringLiteral("Не удалось открыть зашифрованное хранилище чата.") : openError);
    return failWith(openError);
  }

  d->identity = identity;
  d->card = Identity::createCard(identity.keys, identity.displayName);
  d->store = std::move(nextStore);
  d->authenticated = true;
  d->rejectedOutboxIds.clear();
  d->outboxSentInFlight.clear();
  d->backoffAttempt = 0;
  d->endpointCursor = 0;
  d->notice.clear();
  d->lastErrorText.clear();
  d->activeRoom = d->config.initialServiceId.trimmed();
  d->refreshOutboxCount();
  d->setState(ChatSessionState::Offline);
  emit outboxChanged();
  if (!d->activeRoom.isEmpty()) {
    emit activeRoomChanged(d->activeRoom);
    emit messagesChanged(d->activeRoom);
  }
  return true;
}

void ChatClientSession::logout() {
  d->shutdown();
  d->activeRoom.clear();
  d->rooms.clear();
  d->notice.clear();
  d->lastErrorText.clear();
  d->outboxCount = 0;
  d->backoffAttempt = 0;
  d->endpointCursor = 0;
  emit roomsChanged();
  emit outboxChanged();
  emit activeRoomChanged(QString());
  d->setState(ChatSessionState::LoggedOut);
  emit loggedOut();
}

void ChatClientSession::requestCatalogRefresh() {
  if (!d->authenticated || !d->handshakeDone || d->connectedServerPeer.isEmpty()
      || d->currentState == ChatSessionState::Suspended
      || d->currentState == ChatSessionState::LoggedOut || !d->gateway) {
    return;
  }
  d->catalogRequested = true;
  d->gateway->send(d->connectedServerPeer, kControlChannel,
    CatalogMessages::encodeCatalogRequest(0), nullptr);
}

bool ChatClientSession::isAuthenticated() const {
  return d->authenticated && d->store && d->store->isOpen();
}

bool ChatClientSession::isStoreOpen() const {
  return d->store && d->store->isOpen();
}

IChatClientStore* ChatClientSession::store() const {
  return d->store.get();
}

ChatSessionState ChatClientSession::state() const {
  return d->currentState;
}

QString ChatClientSession::statusText() const {
  return chatSessionStateLabel(d->currentState, d->outboxCount);
}

QString ChatClientSession::lastError() const {
  return d->lastErrorText;
}

bool ChatClientSession::canSendInActiveRoom() const {
  return d->lastJoinedCanSend;
}

QString ChatClientSession::activeServiceId() const {
  return d->activeRoom;
}

QString ChatClientSession::serverPeerIdHex() const {
  return d->connectedServerHex;
}

QVector<ChatRoomInfo> ChatClientSession::availableRooms() const {
  return d->rooms;
}

int ChatClientSession::pendingOutboxCount() const {
  return d->outboxCount;
}

ChatClientConfig ChatClientSession::config() const {
  return d->config;
}

void ChatClientSession::configure(const ChatClientConfig& config) {
  ChatClientConfig next = config;
  next.pageLimit = qBound(1, config.pageLimit, ChatSyncMessages::kMaxSyncPageLimit);
  next.connectTimeoutMs = qMax(100, config.connectTimeoutMs);
  next.handshakeTimeoutMs = qMax(100, config.handshakeTimeoutMs);
  next.reconnectBaseDelayMs = qMax(50, config.reconnectBaseDelayMs);
  next.reconnectMaxDelayMs = qMax(next.reconnectBaseDelayMs,
    config.reconnectMaxDelayMs);
  next.reconnectJitterRatio = qBound(0.0, config.reconnectJitterRatio, 0.95);
  next.joinTimeoutMs = qMax(1, config.joinTimeoutMs);
  next.syncPageTimeoutMs = qMax(1, config.syncPageTimeoutMs);

  const bool dirty = networkSettingsChanged(d->config, next);
  d->config = next;
  if (dirty && d->gateway && d->authenticated) {
    d->gatewayNeedsRebuild = true;
  }
  if (d->activeRoom.isEmpty() && !next.initialServiceId.trimmed().isEmpty()) {
    d->activeRoom = next.initialServiceId.trimmed();
    emit activeRoomChanged(d->activeRoom);
    if (d->handshakeDone && d->currentState == ChatSessionState::Online) {
      d->beginJoinAndSyncForActiveRoom();
    }
  }
}

bool ChatClientSession::connectToServer(QString* error) {
  if (d->currentState == ChatSessionState::Suspended) {
    if (error) {
      *error = QStringLiteral("Клиент приостановлен (приложение неактивно).");
    }
    return false;
  }
  if (!isAuthenticated()) {
    if (error) {
      *error = QStringLiteral("Требуется вход.");
    }
    return false;
  }
  if (d->currentState == ChatSessionState::Connecting
      || d->currentState == ChatSessionState::Synchronizing
      || d->currentState == ChatSessionState::Online) {
    return true;
  }
  d->cancelHandle(d->reconnectTask);
  d->backoffAttempt = 0;
  d->endpointCursor = 0;
  d->startConnectionAttempt();
  return true;
}

bool ChatClientSession::reconnect(QString* error) {
  if (d->currentState == ChatSessionState::Suspended) {
    if (error) {
      *error = QStringLiteral("Клиент приостановлен (приложение неактивно).");
    }
    return false;
  }
  if (!isAuthenticated()) {
    if (error) {
      *error = QStringLiteral("Требуется вход.");
    }
    return false;
  }
  d->cancelHandle(d->reconnectTask);
  d->backoffAttempt = 0;
  d->endpointCursor = 0;
  d->startConnectionAttempt();
  return true;
}

bool ChatClientSession::openRoom(const QString& serviceId) {
  const QString id = serviceId.trimmed();
  if (id.isEmpty()) {
    return false;
  }
  d->openRoomForSession(id);
  return true;
}

void ChatClientSession::closeRoomToList() {
  if (d->activeRoom.isEmpty()) {
    return;
  }
  const QString oldRoom = d->activeRoom;
  d->cancelHandle(d->joinWatchdogTask);
  d->cancelHandle(d->syncWatchdogTask);
  d->joinInFlight = false;
  d->syncPageInFlight = false;
  d->joinedServiceId.clear();
  d->liveBuffer.clear();
  d->notice.clear();
  d->confirmedCursor = 0;

  if (!d->connectedServerPeer.isEmpty() && d->gateway) {
    QJsonObject leave;
    leave.insert(QStringLiteral("v"), 1);
    leave.insert(QStringLiteral("type"), QStringLiteral("service-leave"));
    leave.insert(QStringLiteral("service"), oldRoom);
    d->gateway->send(d->connectedServerPeer, kControlChannel,
      QJsonDocument(leave).toJson(QJsonDocument::Compact), nullptr);
  }
  d->activeRoom.clear();
  emit activeRoomChanged(QString());
  if (d->handshakeDone && d->gateway) {
    d->setState(ChatSessionState::Online);
  }
}

bool ChatClientSession::sendText(const QString& text, QString* error) {
  auto failWith = [this, error](const QString& message) {
    d->lastErrorText = message;
    if (error) {
      *error = message;
    }
    emit errorOccurred(message);
    return false;
  };
  if (!isAuthenticated()) {
    return failWith(QStringLiteral("Требуется вход."));
  }
  if (d->activeRoom.isEmpty()) {
    return failWith(QStringLiteral("Сначала выберите чат."));
  }
  if (!d->lastJoinedCanSend) {
    return failWith(QStringLiteral("Нет права отправки сообщений в этот чат."));
  }
  const QString body = text.trimmed();
  if (body.isEmpty()) {
    return failWith(QStringLiteral("Сообщение не должно быть пустым."));
  }
  if (body.size() > ChatMessages::kMaxTextLength) {
    return failWith(QStringLiteral("Сообщение слишком длинное (максимум %1 символов).")
      .arg(ChatMessages::kMaxTextLength));
  }

  ChatOutboxItem item;
  item.messageId = QUuid::createUuid().toString(QUuid::WithoutBraces);
  item.serviceId = d->activeRoom;
  item.text = body;
  item.createdAtMs = QDateTime::currentMSecsSinceEpoch();
  item.authorName = d->identity.displayName;
  item.attempts = 0;
  item.failed = false;

  QString storeError;
  if (!d->store->enqueueOutbox(item, &storeError)) {
    return failWith(storeError.isEmpty()
      ? QStringLiteral("Не удалось сохранить сообщение локально.") : storeError);
  }
  d->refreshOutboxCount();
  emit outboxChanged();
  emit messagesChanged(item.serviceId);
  if (d->currentState == ChatSessionState::Online) {
    d->flushOutbox();
  }
  return true;
}

void ChatClientSession::retryRejectedOutbox(const QString& serviceId) {
  if (serviceId.isEmpty()) {
    for (auto it = d->rejectedOutboxIds.constBegin();
         it != d->rejectedOutboxIds.constEnd(); ++it) {
      d->outboxSentInFlight.remove(it.key());
    }
    d->rejectedOutboxIds.clear();
  }
  else {
    for (auto it = d->rejectedOutboxIds.begin();
         it != d->rejectedOutboxIds.end();) {
      if (it.value() == serviceId) {
        d->outboxSentInFlight.remove(it.key());
        it = d->rejectedOutboxIds.erase(it);
      }
      else {
        ++it;
      }
    }
  }
  d->flushOutbox();
}

QVector<ChatDisplayMessage> ChatClientSession::displayMessages(
  const QString& serviceId, int limit) {
  QVector<ChatDisplayMessage> result;
  if (!d->store || !d->store->isOpen() || serviceId.isEmpty()) {
    return result;
  }
  QVector<ChatMessage> confirmed;
  if (!d->store->loadHistory(serviceId, limit, &confirmed, nullptr)) {
    return result;
  }
  QSet<QString> confirmedIds;
  confirmedIds.reserve(confirmed.size());
  for (const ChatMessage& message : confirmed) {
    confirmedIds.insert(message.id);
    ChatDisplayMessage entry;
    entry.message = message;
    entry.pending = false;
    entry.failed = false;
    result.append(entry);
  }

  QVector<ChatOutboxItem> outbox;
  if (d->store->listOutbox(serviceId, &outbox, nullptr)) {
    for (const ChatOutboxItem& item : outbox) {
      if (confirmedIds.contains(item.messageId)) {
        continue;
      }
      ChatMessage pendingMessage;
      pendingMessage.id = item.messageId;
      pendingMessage.serviceId = item.serviceId;
      pendingMessage.author = d->ownAuthorSubject();
      pendingMessage.authorName = item.authorName;
      pendingMessage.text = item.text;
      pendingMessage.timestampMs = item.createdAtMs;
      pendingMessage.kind = QStringLiteral("text");
      pendingMessage.version = 1;
      pendingMessage.serverSeq = 0;

      ChatDisplayMessage entry;
      entry.message = pendingMessage;
      entry.pending = true;
      entry.failed = !item.lastError.isEmpty();
      entry.pendingError = item.lastError;
      result.append(entry);
    }
  }
  return result;
}

QString ChatClientSession::historyNotice() const {
  return d->notice;
}

void ChatClientSession::clearHistoryNotice() {
  d->notice.clear();
}

bool ChatClientSession::isLobbyApproved() const {
  return d->lobbyApproved;
}

void ChatClientSession::suspend() {
  if (d->currentState == ChatSessionState::Suspended) {
    return;
  }
  ++d->generation;
  ++d->attemptSerial;
  d->cancelAllTasks();
  d->stopGatewaySafe();
  d->resetConnectionSessionState();
  d->setState(ChatSessionState::Suspended);
}

void ChatClientSession::resume() {
  if (d->currentState != ChatSessionState::Suspended) {
    return;
  }
  d->cancelHandle(d->reconnectTask);
  d->backoffAttempt = 0;
  d->endpointCursor = 0;
  if (!isAuthenticated()) {
    d->resetConnectionSessionState();
    d->setState(ChatSessionState::LoggedOut);
    return;
  }
  d->currentState = ChatSessionState::Offline;
  d->startConnectionAttempt();
}

void ChatClientSession::handleApplicationState(Qt::ApplicationState state) {
  switch (state) {
  case Qt::ApplicationInactive:
  case Qt::ApplicationSuspended:
    suspend();
    break;
  case Qt::ApplicationActive:
    resume();
    break;
  default:
    break;
  }
}
