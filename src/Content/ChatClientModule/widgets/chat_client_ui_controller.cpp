#include "chat_client_ui_controller.h"

#include "Content/ChatClientModule/widgets/chat_room_feed_storage.h"
#include "Libs/ChatWidgets/collab_chat_message.h"
#include "Libs/Feed/model/feed_model.h"
#include "Libs/UserAuth/user_auth_service.h"

#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QtGlobal>

namespace {

QString tlsModeFromOptions(const TcpTlsOptions& options) {
  if (options.mode == TcpTlsMode::PlainTcp) {
    return QStringLiteral("plain-dev");
  }
  if (options.allowInsecureDev) {
    return QStringLiteral("insecure-tls");
  }
  if (!options.pinnedServerCertSha256.isEmpty()) {
    return QStringLiteral("tls-pin");
  }
  return QStringLiteral("tls-ca");
}

QString formatEndpoint(const ChatServerEndpoint& endpoint) {
  if (endpoint.host.contains(QLatin1Char(':'))) {
    return QStringLiteral("[%1]:%2").arg(endpoint.host).arg(endpoint.port);
  }
  return QStringLiteral("%1:%2").arg(endpoint.host).arg(endpoint.port);
}

ChatServerEndpoint parseEndpointString(const QString& text) {
  const QString trimmed = text.trimmed();
  if (trimmed.startsWith(QLatin1Char('['))) {
    const int close = trimmed.indexOf(QLatin1Char(']'));
    if (close > 1 && trimmed.mid(close + 1).startsWith(QLatin1Char(':'))) {
      bool ok = false;
      const uint port = trimmed.mid(close + 2).toUInt(&ok);
      if (ok && port > 0 && port <= 65535) {
        return {trimmed.mid(1, close - 1), static_cast<quint16>(port)};
      }
    }
    return {};
  }
  const int colon = trimmed.lastIndexOf(QLatin1Char(':'));
  if (colon <= 0) {
    return {};
  }
  bool ok = false;
  const uint port = trimmed.mid(colon + 1).toUInt(&ok);
  if (!ok || port == 0 || port > 65535) {
    return {};
  }
  return {trimmed.left(colon).trimmed(), static_cast<quint16>(port)};
}

QString stripScheme(const QString& rawHost) {
  QString host = rawHost.trimmed();
  if (host.startsWith(QStringLiteral("tcp://"), Qt::CaseInsensitive)) {
    host = host.mid(6);
  } else if (host.startsWith(QStringLiteral("tls://"), Qt::CaseInsensitive)) {
    host = host.mid(6);
  }
  while (host.endsWith(QLatin1Char('/'))) {
    host.chop(1);
  }
  return host.trimmed();
}

} // namespace

class ChatClientUiController::Private {
public:
  ChatClientUiController* q = nullptr;
  QString authRootDir;
  QString storeDir;
  QString settingsFilePath;
  UserAuthService* auth = nullptr;
  ChatClientSession* session = nullptr;
  std::unique_ptr<Feed::Model> model;
  ChatRoomFeedStorage* storageRaw = nullptr;
  QVector<ChatRoomInfo> cachedRooms;
  ChatClientConfig config;
  ChatUiPage page = ChatUiPage::Login;
  QString lastError;
  QString roomPasswordMemory;
  bool handlingLogout = false;

  std::unique_ptr<QSettings> makeSettings() const {
    if (!settingsFilePath.isEmpty()) {
      return std::make_unique<QSettings>(settingsFilePath, QSettings::IniFormat);
    }
    return std::make_unique<QSettings>(QStringLiteral("Hash2000"),
      QStringLiteral("red-complex-chat"));
  }

  ChatClientConfig loadSavedConfig() const {
    ChatClientConfig loaded;
    std::unique_ptr<QSettings> settings = makeSettings();
    loaded.serverHost = settings->value(QStringLiteral("serverHost"),
      QStringLiteral("127.0.0.1")).toString();
    loaded.serverPort = static_cast<quint16>(
      qBound(1, settings->value(QStringLiteral("serverPort"), 49000).toInt(), 65535));
    QVector<ChatServerEndpoint> endpoints;
    const QStringList savedList = settings->value(QStringLiteral("endpoints"))
      .toStringList();
    for (const QString& item : savedList) {
      const ChatServerEndpoint ep = parseEndpointString(item);
      if (!ep.host.isEmpty() && ep.port > 0) {
        endpoints.append(ep);
      }
    }
    loaded.endpoints = endpoints;

    TcpTlsOptions tls;
    const QString mode = settings->value(QStringLiteral("tlsMode"),
      QStringLiteral("tls-ca")).toString();
    const QString caFile = settings->value(QStringLiteral("caCertificateFile"))
      .toString();
    const QString pinHex = settings->value(QStringLiteral("pinnedCertSha256Hex"))
      .toString();
    if (mode == QLatin1String("plain-dev")) {
      tls.mode = TcpTlsMode::PlainTcp;
      tls.allowInsecureDev = true;
    } else if (mode == QLatin1String("insecure-tls")) {
      tls.mode = TcpTlsMode::TlsRequired;
      tls.allowInsecureDev = true;
    } else if (mode == QLatin1String("tls-pin") && !pinHex.isEmpty()) {
      tls.mode = TcpTlsMode::TlsRequired;
      tls.pinnedServerCertSha256 = QByteArray::fromHex(pinHex.toLatin1());
    } else {
      tls.mode = TcpTlsMode::TlsRequired;
      if (!caFile.isEmpty()) {
        tls.caCertificateFiles.append(caFile);
      }
    }
    loaded.tlsOptions = tls;
    loaded.expectedServerPeerIdHex = settings
      ->value(QStringLiteral("expectedServerPeerIdHex")).toString();
    loaded.initialServiceId = settings
      ->value(QStringLiteral("initialServiceId")).toString();
    loaded.storeDir = storeDir;
    return loaded;
  }

  void saveNonSecretConfig(const QString& tlsMode, const QString& caFile,
    const QString& pinHex) {
    std::unique_ptr<QSettings> settings = makeSettings();
    settings->setValue(QStringLiteral("serverHost"), config.serverHost);
    settings->setValue(QStringLiteral("serverPort"), config.serverPort);
    QStringList endpointStrings;
    for (const ChatServerEndpoint& ep : config.endpoints) {
      if (!ep.host.isEmpty() && ep.port > 0) {
        endpointStrings.append(formatEndpoint(ep));
      }
    }
    settings->setValue(QStringLiteral("endpoints"), endpointStrings);
    settings->setValue(QStringLiteral("tlsMode"), tlsMode);
    settings->setValue(QStringLiteral("caCertificateFile"), caFile);
    settings->setValue(QStringLiteral("pinnedCertSha256Hex"), pinHex);
    settings->setValue(QStringLiteral("expectedServerPeerIdHex"),
      config.expectedServerPeerIdHex);
    settings->setValue(QStringLiteral("initialServiceId"),
      config.initialServiceId);
    settings->remove(QStringLiteral("roomPassword"));
    settings->sync();
  }

  void saveInitialRoom() {
    std::unique_ptr<QSettings> settings = makeSettings();
    settings->setValue(QStringLiteral("initialServiceId"),
      config.initialServiceId);
    settings->sync();
  }

  void setPage(ChatUiPage next) {
    page = next;
    emit q->pageChanged(static_cast<int>(next));
  }

  void fail(const QString& message, QString* error) {
    lastError = message;
    if (error) {
      *error = message;
    }
    emit q->errorOccurred(message);
    emit q->statusChanged();
  }

  bool onAuthenticatedSuccess(bool keepOnLoginPageForSeed) {
    const std::shared_ptr<const UserAuthSession> us = auth->session();
    if (!us) {
      fail(QStringLiteral("Сессия входа не создана."), nullptr);
      return false;
    }
    config.storeDir = storeDir;
    config.roomPassword = roomPasswordMemory;
    config.initialServiceId.clear();
    session->configure(config);

    ChatClientIdentity identity;
    identity.keys = us->keys;
    identity.displayName = us->displayName;
    identity.storeKeyHex = us->storeKey.toHex();
    QString err;
    if (!session->setIdentity(identity, &err)) {
      session->logout();
      auth->logout();
      fail(err.isEmpty()
        ? QStringLiteral("Не удалось открыть локальную базу чата.") : err, nullptr);
      return false;
    }
    config = session->config();
    lastError.clear();
    storageRaw->setOwnAuthor(ownAuthorSubject());
    storageRaw->setRoomId(session->activeServiceId());
    model->reload();
    setPage(keepOnLoginPageForSeed ? ChatUiPage::Login
      : ChatUiPage::ServerConnect);
    emit q->configChanged();
    emit q->statusChanged();
    return true;
  }

  QString ownAuthorSubject() const {
    const std::shared_ptr<const UserAuthSession> us = auth->session();
    if (!us) {
      return {};
    }
    return QStringLiteral("user:") + us->userHash;
  }

  void doLogoutCleanup() {
    if (handlingLogout) {
      return;
    }
    handlingLogout = true;
    session->logout();
    if (auth->isAuthenticated()) {
      auth->logout();
    }
    handlingLogout = false;
    roomPasswordMemory.clear();
    lastError.clear();
    cachedRooms.clear();
    config.initialServiceId.clear();
    config.roomPassword.clear();
    storageRaw->setRoomId(QString());
    storageRaw->setOwnAuthor(QString());
    model->reload();
    emit q->roomsChanged();
    emit q->configChanged();
    emit q->statusChanged();
    setPage(ChatUiPage::Login);
  }
};

ChatClientUiController::ChatClientUiController(const ChatClientUiDeps& deps,
  QObject* parent)
  : QObject(parent)
  , d(std::make_unique<Private>()) {
  qRegisterMetaType<CollabChatMessage>();
  d->q = this;
  d->authRootDir = deps.authRootDir.trimmed().isEmpty()
    ? UserAuthService::defaultRootDir() : deps.authRootDir;
  d->storeDir = deps.storeDir.trimmed().isEmpty()
    ? QDir(d->authRootDir).filePath(QStringLiteral("chat-db")) : deps.storeDir;
  d->settingsFilePath = deps.settingsFilePath;

  d->auth = new UserAuthService(d->authRootDir, deps.wordlistPath, this);
  d->session = new ChatClientSession(deps.gatewayFactory, deps.storeFactory,
    deps.scheduler, this);

  d->model = std::make_unique<Feed::Model>(nullptr);
  Feed::Options options;
  options.maxDepth = 100000;
  options.pageSize = 500;
  d->model->setOptions(options);
  auto storage = std::make_unique<ChatRoomFeedStorage>(
    [this](const QString& roomId) {
      if (d->session->isStoreOpen()) {
        return d->session->displayMessages(roomId, 0);
      }
      return QVector<ChatDisplayMessage>();
    }, QString());
  d->storageRaw = storage.get();
  d->model->setStorage(std::move(storage));
  connect(d->model.get(), &Feed::Model::destroyed, this, [this] {
    d->storageRaw = nullptr;
  });

  d->config = d->loadSavedConfig();

  connect(d->session, &ChatClientSession::stateChanged, this, [this] {
    const ChatSessionState state = d->session->state();
    if (state == ChatSessionState::Online) {
      d->lastError.clear();
    }
    if (state == ChatSessionState::Online && d->session->activeServiceId().isEmpty()
        && (d->page == ChatUiPage::ServerConnect || d->page == ChatUiPage::RoomList)) {
      d->cachedRooms = d->session->availableRooms();
      emit roomsChanged();
      d->setPage(ChatUiPage::RoomList);
    } else if (state == ChatSessionState::LoggedOut
        && d->page != ChatUiPage::Login && d->auth->isAuthenticated() == false) {
      d->setPage(ChatUiPage::Login);
    }
    emit statusChanged();
  });
  connect(d->session, &ChatClientSession::roomsChanged, this, [this] {
    d->cachedRooms = d->session->availableRooms();
    emit roomsChanged();
  });
  connect(d->session, &ChatClientSession::lobbyAccessChanged, this, [this] {
    d->cachedRooms = d->session->availableRooms();
    emit roomsChanged();
    if (d->session->isLobbyApproved()
        && d->session->activeServiceId().isEmpty()
        && d->auth->isAuthenticated()) {
      d->setPage(ChatUiPage::RoomList);
    }
    emit statusChanged();
  });
  connect(d->session, &ChatClientSession::activeRoomChanged, this,
    [this](const QString& serviceId) {
      if (d->storageRaw) {
        d->storageRaw->setRoomId(serviceId);
        d->storageRaw->setOwnAuthor(ownAuthorSubject());
      }
      d->model->reload();
      if (serviceId.isEmpty()) {
        if (d->page == ChatUiPage::Room) {
          d->setPage(ChatUiPage::RoomList);
        }
      } else if (d->page == ChatUiPage::RoomList || d->page == ChatUiPage::Room) {
        d->setPage(ChatUiPage::Room);
      }
      emit statusChanged();
    });
  connect(d->session, &ChatClientSession::messagesChanged, this,
    [this](const QString& serviceId) {
      if (!d->session->activeServiceId().isEmpty()
          && (serviceId.isEmpty() || serviceId == d->session->activeServiceId())) {
        d->model->reload();
      }
      emit statusChanged();
    });
  connect(d->session, &ChatClientSession::outboxChanged, this, [this] {
    d->model->reload();
    emit statusChanged();
  });
  connect(d->session, &ChatClientSession::errorOccurred, this,
    [this](const QString& message) {
      d->lastError = message;
      emit errorOccurred(message);
      emit statusChanged();
    });
  connect(d->session, &ChatClientSession::roomOpenFailed, this,
    [this](const QString& serviceId, const QString& reason) {
      const QString message = QStringLiteral("Не удалось открыть комнату %1: %2")
        .arg(serviceId, reason);
      d->lastError = message;
      emit errorOccurred(message);
      emit statusChanged();
    });
  connect(d->session, &ChatClientSession::historyGapNotice, this,
    [this](const QString&, const QString&) {
      emit historyGapChanged();
      emit statusChanged();
    });
  connect(d->session, &ChatClientSession::logMessage, this,
    &ChatClientUiController::logAppended);
  connect(d->session, &ChatClientSession::loggedOut, this, [this] {
    if (!d->handlingLogout && d->auth->isAuthenticated()) {
      d->doLogoutCleanup();
    }
  });

  if (auto* guiApp = qobject_cast<QGuiApplication*>(
        QCoreApplication::instance())) {
    connect(guiApp, &QGuiApplication::applicationStateChanged, this,
      [this](Qt::ApplicationState state) {
#ifdef Q_OS_ANDROID
        handleApplicationState(state);
#else
        // На desktop переключение фокуса между окнами (ApplicationInactive)
        // не является сном устройства и не должно разрывать сессию чата.
        if (state != Qt::ApplicationInactive) {
          handleApplicationState(state);
        }
#endif
      });
  }
}

ChatClientUiController::~ChatClientUiController() = default;

UserAuthService* ChatClientUiController::auth() const {
  return d->auth;
}

ChatClientSession* ChatClientUiController::session() const {
  return d->session;
}

int ChatClientUiController::currentPageIndex() const {
  return static_cast<int>(d->page);
}

ChatUiPage ChatClientUiController::currentPage() const {
  return d->page;
}

ChatClientConfig ChatClientUiController::clientConfig() const {
  return d->config;
}

QVector<ChatRoomInfo> ChatClientUiController::rooms() const {
  return d->cachedRooms;
}

Feed::Model* ChatClientUiController::chatModel() const {
  return d->model.get();
}

ChatRoomFeedStorage* ChatClientUiController::roomFeedStorage() const {
  return d->storageRaw;
}

bool ChatClientUiController::isInsecureConnectionConfig() const {
  return d->config.tlsOptions.mode == TcpTlsMode::PlainTcp
    || d->config.tlsOptions.allowInsecureDev;
}

bool ChatClientUiController::isInsecureSessionActiveOrConfigured() const {
  return isInsecureConnectionConfig();
}

QString ChatClientUiController::ownAuthorSubject() const {
  return d->ownAuthorSubject();
}

QString ChatClientUiController::sessionStatusText() const {
  return d->session->statusText();
}

int ChatClientUiController::pendingOutboxCount() const {
  return d->session->pendingOutboxCount();
}

QString ChatClientUiController::defaultSessionLogFilePath() {
  return QDir(UserAuthService::defaultRootDir())
    .filePath(QStringLiteral("logs/red-complex-chat.log"));
}

QString ChatClientUiController::lastErrorText() const {
  return d->lastError;
}

QString ChatClientUiController::historyNotice() const {
  return d->session->historyNotice();
}

QString ChatClientUiController::roomPasswordInMemory() const {
  return d->roomPasswordMemory;
}

QString ChatClientUiController::activeRoomTitle() const {
  const QString activeId = d->session->activeServiceId();
  if (activeId.isEmpty()) {
    return {};
  }
  for (const ChatRoomInfo& info : d->cachedRooms) {
    if (info.serviceId == activeId) {
      return info.title.isEmpty() ? info.serviceId : info.title;
    }
  }
  return activeId;
}

bool ChatClientUiController::login(const QString& username,
  const QString& password, QString* error) {
  d->lastError.clear();
  QString err;
  if (!d->auth->login(username, password, &err)) {
    d->fail(err, error);
    return false;
  }
  if (!d->onAuthenticatedSuccess(false)) {
    if (error) {
      *error = d->lastError;
    }
    return false;
  }
  emit statusChanged();
  return true;
}

bool ChatClientUiController::registerUser(const QString& username,
  const QString& password, const QString& displayName,
  QStringList* outSeedPhrase, QString* error) {
  d->lastError.clear();
  QStringList words;
  QString err;
  if (!d->auth->registerUser(username, password, &words, displayName, {}, &err)) {
    d->fail(err, error);
    return false;
  }
  if (outSeedPhrase) {
    *outSeedPhrase = words;
  }
  if (!d->onAuthenticatedSuccess(true)) {
    if (error) {
      *error = d->lastError;
    }
    return false;
  }
  emit seedBackupReady(words);
  emit statusChanged();
  return true;
}

bool ChatClientUiController::importSeedPhrase(const QString& seedWords,
  const QString& password, const QString& username, QString* error) {
  d->lastError.clear();
  QString err;
  if (!d->auth->importSeedPhrase(seedWords, password, username, {}, &err)) {
    d->fail(err, error);
    return false;
  }
  if (!d->onAuthenticatedSuccess(false)) {
    if (error) {
      *error = d->lastError;
    }
    return false;
  }
  emit statusChanged();
  return true;
}

void ChatClientUiController::confirmSeedBackup() {
  if (!d->auth->isAuthenticated() || !d->session->isStoreOpen()) {
    return;
  }
  d->setPage(ChatUiPage::ServerConnect);
  emit statusChanged();
}

bool ChatClientUiController::connectWithParams(const QString& host,
  quint16 port, const QVector<ChatServerEndpoint>& extraEndpoints,
  const QString& roomPassword, const QString& tlsMode,
  const QString& caCertificateFile, const QString& pinnedCertSha256Hex,
  const QString& expectedServerPeerIdHex, QString* error) {
  const QString cleanHost = stripScheme(host);
  if (cleanHost.isEmpty()) {
    d->fail(QStringLiteral("Укажите адрес сервера."), error);
    return false;
  }
  if (port == 0) {
    d->fail(QStringLiteral("Порт сервера должен быть в диапазоне 1–65535."), error);
    return false;
  }

  TcpTlsOptions tls;
  const QString caClean = caCertificateFile.trimmed();
  const QString pinClean = pinnedCertSha256Hex.trimmed();
  if (tlsMode == QLatin1String("tls-ca")) {
    tls.mode = TcpTlsMode::TlsRequired;
    if (!caClean.isEmpty()) {
      tls.caCertificateFiles.append(caClean);
    }
  } else if (tlsMode == QLatin1String("tls-pin")) {
    if (pinClean.isEmpty()) {
      d->fail(QStringLiteral("Укажите отпечаток SHA-256 сертификата сервера для режима pin."),
        error);
      return false;
    }
    if (pinClean.size() != 64) {
      d->fail(QStringLiteral("Отпечаток SHA-256 должен содержать 64 hex-символа."), error);
      return false;
    }
    tls.mode = TcpTlsMode::TlsRequired;
    tls.pinnedServerCertSha256 = QByteArray::fromHex(pinClean.toLatin1());
    if (tls.pinnedServerCertSha256.size() != 32) {
      d->fail(QStringLiteral("Отпечаток SHA-256 содержит недопустимые hex-символы."), error);
      return false;
    }
  } else if (tlsMode == QLatin1String("insecure-tls")) {
    tls.mode = TcpTlsMode::TlsRequired;
    tls.allowInsecureDev = true;
  } else if (tlsMode == QLatin1String("plain-dev")) {
    tls.mode = TcpTlsMode::PlainTcp;
    tls.allowInsecureDev = true;
  } else {
    d->fail(QStringLiteral("Неизвестный режим TLS: %1").arg(tlsMode), error);
    return false;
  }

  QVector<ChatServerEndpoint> endpoints;
  for (const ChatServerEndpoint& ep : extraEndpoints) {
    const QString epHost = stripScheme(ep.host);
    if (!epHost.isEmpty() && ep.port > 0) {
      endpoints.append({epHost, ep.port});
    }
  }

  ChatClientConfig nextConfig = d->config;
  nextConfig.serverHost = cleanHost;
  nextConfig.serverPort = port;
  nextConfig.endpoints = endpoints;
  nextConfig.roomPassword = roomPassword;
  nextConfig.tlsOptions = tls;
  nextConfig.expectedServerPeerIdHex = expectedServerPeerIdHex.trimmed();
  nextConfig.storeDir = d->storeDir;
  nextConfig.initialServiceId.clear();

  const ChatClientConfig prev = d->session->config();
  const auto sameTls = [](const TcpTlsOptions& a, const TcpTlsOptions& b) {
    return a.mode == b.mode
      && a.caCertificateFiles == b.caCertificateFiles
      && a.pinnedServerCertSha256 == b.pinnedServerCertSha256
      && a.allowInsecureDev == b.allowInsecureDev;
  };
  const bool settingsDirty = prev.serverHost != nextConfig.serverHost
    || prev.serverPort != nextConfig.serverPort
    || prev.endpoints != nextConfig.endpoints
    || prev.roomPassword != nextConfig.roomPassword
    || prev.expectedServerPeerIdHex != nextConfig.expectedServerPeerIdHex
    || !sameTls(prev.tlsOptions, nextConfig.tlsOptions);

  const ChatSessionState st = d->session->state();
  const bool active = st == ChatSessionState::Online
    || st == ChatSessionState::Connecting
    || st == ChatSessionState::Synchronizing;

  // Уже подключены с теми же параметрами — сокет/рукопожатие не трогаем,
  // сразу переходим к списку чатов и только обновляем каталог.
  if (active && !settingsDirty) {
    d->roomPasswordMemory = roomPassword;
    d->lastError.clear();
    emit logAppended(QStringLiteral(
      "Уже подключены к %1:%2 — повторное подключение не нужно, открываю список чатов.")
      .arg(cleanHost).arg(port));
    d->session->requestCatalogRefresh();
    backToRoomList();
    return true;
  }

  d->roomPasswordMemory = roomPassword;
  d->config = nextConfig;
  d->saveNonSecretConfig(tlsMode, caClean, pinClean);
  d->session->configure(d->config);

  emit configChanged();

  emit logAppended(QStringLiteral("Подключение: %1:%2; режим %3; доп. адресов: %4; ожидаемый ID сервера: %5; пароль комнаты задан: %6")
    .arg(cleanHost).arg(port).arg(tlsMode).arg(endpoints.size())
    .arg(expectedServerPeerIdHex.trimmed().isEmpty()
      ? QStringLiteral("не задан") : expectedServerPeerIdHex.trimmed())
    .arg(roomPassword.isEmpty() ? QStringLiteral("нет") : QStringLiteral("да")));

  d->lastError.clear();
  emit statusChanged();

  QString connectError;
  if (active) {
    // Сменились сетевые параметры на активной сессии: connectToServer() для неё
    // no-op, поэтому закрываем текущую комнату и явно делаем reconnect.
    d->session->closeRoomToList();
    if (!d->session->reconnect(&connectError)) {
      d->fail(connectError.isEmpty()
        ? QStringLiteral("Не удалось переподключиться.") : connectError, error);
      return false;
    }
    emit statusChanged();
    return true;
  }

  if (!d->session->connectToServer(&connectError)) {
    d->fail(connectError.isEmpty()
      ? QStringLiteral("Не удалось начать подключение к серверу.") : connectError, error);
    return false;
  }
  if (d->session->state() == ChatSessionState::Online
      && d->session->activeServiceId().isEmpty()) {
    backToRoomList();
    return true;
  }
  emit statusChanged();
  return true;
}

void ChatClientUiController::refreshRoomList() {
  d->session->requestCatalogRefresh();
  d->cachedRooms = d->session->availableRooms();
  emit roomsChanged();
  emit statusChanged();
}

void ChatClientUiController::openRoom(const QString& serviceId) {
  const QString clean = serviceId.trimmed();
  if (clean.isEmpty()) {
    d->fail(QStringLiteral("Не указан идентификатор комнаты."), nullptr);
    return;
  }
  if (!d->session->openRoom(clean)) {
    d->fail(QStringLiteral("Не удалось открыть комнату %1.").arg(clean), nullptr);
    return;
  }
  if (d->storageRaw) {
    d->storageRaw->setRoomId(clean);
    d->storageRaw->setOwnAuthor(ownAuthorSubject());
  }
  d->model->reload();
  d->config.initialServiceId = clean;
  d->saveInitialRoom();
  d->lastError.clear();
  d->setPage(ChatUiPage::Room);
  emit statusChanged();
}

void ChatClientUiController::backToRoomList() {
  d->session->closeRoomToList();
  d->config.initialServiceId.clear();
  d->saveInitialRoom();
  if (d->storageRaw) {
    d->storageRaw->setRoomId(QString());
  }
  d->model->reload();
  d->cachedRooms = d->session->availableRooms();
  emit roomsChanged();
  d->setPage(ChatUiPage::RoomList);
  emit statusChanged();
}

void ChatClientUiController::showServerSettings() {
  d->setPage(ChatUiPage::ServerConnect);
  emit statusChanged();
}

bool ChatClientUiController::hasActiveConnection() const {
  const ChatSessionState st = d->session->state();
  return st == ChatSessionState::Online
    || st == ChatSessionState::Connecting
    || st == ChatSessionState::Synchronizing;
}

bool ChatClientUiController::sendCurrentText(const QString& text,
  QString* error) {
  QString err;
  if (!d->session->sendText(text, &err)) {
    if (error) {
      *error = err;
    }
    d->lastError = err;
    emit statusChanged();
    return false;
  }
  d->lastError.clear();
  return true;
}

void ChatClientUiController::logout() {
  d->doLogoutCleanup();
}

void ChatClientUiController::handleApplicationState(Qt::ApplicationState state) {
  d->session->handleApplicationState(state);
}
