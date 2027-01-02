#include "Content/ChatClientModule/widgets/chat_client_ui_controller.h"
#include "Content/ChatClientModule/widgets/chat_room_feed_storage.h"
#include "Content/ChatClientModule/widgets/mobile_chat_widget.h"

#include "Libs/ChatWidgets/chat_features.h"
#include "Libs/ChatWidgets/chat_input.h"
#include "Libs/ChatWidgets/chat_widget.h"
#include "Libs/ChatWidgets/collab_chat_message.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/catalog/service_catalog.h"
#include "Libs/Collab/catalog/service_descriptor.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Feed/model/feed_model.h"
#include "Libs/Feed/storage/feed_storage.h"
#include "Libs/UserAuth/user_auth_service.h"

#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>
#include <memory>

namespace {

const PeerId kTestServerPeer = QByteArrayLiteral("11112222333344445555666677778888");

ServiceDescriptor makeService(const QString& id, const QString& name,
  const QString& docId, const QString& ref) {
  ServiceDescriptor desc;
  desc.id = id;
  desc.name = name;
  desc.enabled = true;
  desc.owner = QStringLiteral("owner-test");
  desc.document.id = docId;
  desc.document.title = name;
  desc.document.documentClass = QStringLiteral("collab-chat");
  desc.document.storageKind = QStringLiteral("buffer");
  desc.document.storageRef = ref;
  return desc;
}

void fillCatalog(ServiceCatalog* catalog, const QString& alphaTitle) {
  catalog->clear();
  catalog->addOrUpdate(makeService(QStringLiteral("room-alpha"), alphaTitle,
    QStringLiteral("doc-alpha"), QStringLiteral("ref-alpha")));
  catalog->addOrUpdate(makeService(QStringLiteral("room-beta"),
    QStringLiteral("Бета"), QStringLiteral("doc-beta"), QStringLiteral("ref-beta")));
}

} // namespace

class UiFakeGateway final : public IChatNetworkGateway {
  Q_OBJECT

public:
  explicit UiFakeGateway(QObject* parent = nullptr)
    : IChatNetworkGateway(parent) {
    serverSession.id = kTestServerPeer;
    serverSession.displayName = QStringLiteral("Тестовый сервер");
  }

  bool start(QString* error = nullptr) override {
    Q_UNUSED(error);
    running = true;
    ++startCalls;
    return true;
  }

  void stop() override {
    running = false;
    connected = false;
  }

  bool isRunning() const override {
    return running;
  }

  bool connectToEndpoint(const QString& host, quint16 port,
    const QString& password, QString* error = nullptr) override {
    Q_UNUSED(password);
    Q_UNUSED(error);
    ++connectCalls;
    lastHost = host;
    lastPort = port;
    if (failConnect) {
      if (error) {
        *error = QStringLiteral("Ошибка TCP-сокета при подключении: Connection refused (имитация закрытого порта)");
      }
      return false;
    }
    if (autoConnect) {
      QTimer::singleShot(0, this, [this] {
        if (!running) {
          return;
        }
        connected = true;
        emit peerConnected(serverSession);
      });
    }
    return true;
  }

  bool send(const PeerId& peer, ChannelId channel,
    const QByteArray& payload, QString* error = nullptr) override {
    Q_UNUSED(peer);
    Q_UNUSED(channel);
    Q_UNUSED(error);
    sentPayloads.append(payload);
    if (!autoAnswer) {
      return true;
    }

    QString decodeError;
    const auto envelope = CollabMessages::decode(payload, &decodeError);
    if (!envelope) {
      return true;
    }
    const QString type = envelope->type;
    const QJsonObject body = envelope->body;

    if (type == QLatin1String("catalog-request")) {
      QTimer::singleShot(0, this, [this] {
        if (running) {
          emit messageReceived(kTestServerPeer, 0,
            CatalogMessages::encodeCatalogResponse(catalog));
        }
      });
      return true;
    }

    if (type == QLatin1String("chat-join")) {
      QString serviceId;
      if (ChatSyncMessages::decodeChatJoin(body, &serviceId, nullptr)) {
        QTimer::singleShot(0, this, [this, serviceId] {
          if (running) {
            emit messageReceived(kTestServerPeer, 0,
              ChatSyncMessages::encodeChatJoined(serviceId,
                QStringLiteral("member"), true, maxSeqForService(serviceId), 1));
          }
        });
      }
      return true;
    }

    if (type == QLatin1String("chat-sync-request")) {
      ChatSyncMessages::ChatSyncRequest req;
      if (ChatSyncMessages::decodeChatSyncRequest(body, &req, nullptr)) {
        QTimer::singleShot(0, this, [this, req] {
          if (!running) {
            return;
          }
          QVector<ChatMessage> matching;
          for (const ChatMessage& m : storedServerMessages) {
            if (m.serviceId == req.serviceId && m.serverSeq > req.afterSeq) {
              matching.append(m);
            }
          }
          std::sort(matching.begin(), matching.end(),
            [](const ChatMessage& a, const ChatMessage& b) {
              return a.serverSeq < b.serverSeq;
            });
          // Сервер отдаёт не более maxPageSize записей за страницу, чтобы проверить
          // многостраничную догрузку и перечитывание модели UI по messagesChanged.
          const int pageSize = qMin(qMin(qMax(1, req.limit), maxPageSize),
            matching.size());
          QVector<ChatMessage> pageItems = matching.mid(0, pageSize);
          const qint64 nextCursor = pageItems.isEmpty()
            ? req.afterSeq : pageItems.last().serverSeq;
          const bool hasMore = pageSize < matching.size();
          emit messageReceived(kTestServerPeer, 0,
            ChatSyncMessages::encodeChatSyncPage(req.serviceId, pageItems,
              nextCursor, hasMore, 1));
        });
      }
      return true;
    }

    if (type == QLatin1String("chat-message")) {
      auto parsed = ChatMessage::fromJson(body, nullptr);
      if (!parsed) {
        return true;
      }
      ChatMessage confirmed = *parsed;
      confirmed.serverSeq = ++nextSeq;
      confirmed.fromAuthor = true;
      confirmed.sync = false;
      confirmed.timestampMs = QDateTime::currentMSecsSinceEpoch();
      storedServerMessages.append(confirmed);
      QTimer::singleShot(0, this, [this, confirmed] {
        if (running && connected) {
          emit messageReceived(kTestServerPeer, 0, ChatMessages::encode(confirmed));
        }
      });
      QTimer::singleShot(0, this, [this, confirmed] {
        if (running) {
          emit messageReceived(kTestServerPeer, 0,
            ChatSyncMessages::encodeChatAck(confirmed.serviceId, confirmed.id,
              confirmed.serverSeq));
        }
      });
      return true;
    }

    return true;
  }

  void disconnectAll() override {
    connected = false;
  }

  QVector<PeerSessionInfo> peers() const override {
    return connected ? QVector<PeerSessionInfo>{serverSession}
      : QVector<PeerSessionInfo>();
  }

  bool isE2EEnabled() const override {
    return true;
  }

  void disconnectFromServer() {
    connected = false;
    emit peerDisconnected(kTestServerPeer, DisconnectReason::TransportError);
  }

  qint64 maxSeqForService(const QString& serviceId) const {
    qint64 maxSeq = 0;
    for (const ChatMessage& m : storedServerMessages) {
      if (m.serviceId == serviceId) {
        maxSeq = qMax(maxSeq, m.serverSeq);
      }
    }
    return maxSeq;
  }

  void preloadMessages(const QString& serviceId, int count) {
    for (int i = 0; i < count; ++i) {
      ChatMessage m;
      m.id = QStringLiteral("pre-%1-%2").arg(serviceId).arg(i + 1);
      m.serviceId = serviceId;
      m.storageId = serviceId;
      m.author = QStringLiteral("user:bob");
      m.authorName = QStringLiteral("Bob");
      m.text = QStringLiteral("История %1 сообщение %2").arg(serviceId).arg(i + 1);
      m.timestampMs = 1700000000000LL + (i + 1) * 1000;
      m.serverSeq = ++nextSeq;
      storedServerMessages.append(m);
    }
  }

  bool running = false;
  bool connected = false;
  bool autoConnect = true;
  bool autoAnswer = true;
  bool failConnect = false;
  int connectCalls = 0;
  int startCalls = 0;
  int maxPageSize = 2;
  qint64 nextSeq = 0;
  QString lastHost;
  quint16 lastPort = 0;
  QVector<QByteArray> sentPayloads;
  QVector<ChatMessage> storedServerMessages;
  PeerSessionInfo serverSession;
  ServiceCatalog catalog;
};

struct UiFakeHolder {
  QVector<UiFakeGateway*> all;
  UiFakeGateway* last = nullptr;
  bool defaultAutoConnect = true;
  std::function<void(UiFakeGateway*)> customize;

  std::unique_ptr<IChatNetworkGateway> create() {
    auto gateway = std::make_unique<UiFakeGateway>();
    gateway->autoConnect = defaultAutoConnect;
    if (customize) {
      customize(gateway.get());
    }
    last = gateway.get();
    all.append(last);
    return std::unique_ptr<IChatNetworkGateway>(std::move(gateway));
  }
};

class TestChatClientUi : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void init();
  void cleanup();

  void initialLoginStateAndRegisterSeedBackupFlow();
  void connectCatalogRoomOpenChatAndLiveEchoDedup();
  void offlineOutboxIndicatorAndBackNavigationAndInsecureBanner();
  void qsettingsStoresNoSecretsAndLogoutClosesStore();
  void portraitLandscapeKeyboardFontScaleAndFontFallbackLayout();
  void applicationLifecycleMappingThroughController();
  void connectionFailureReasonShownInErrorLabelAndLog();
  void logDialogOpensSeparatelyFromMainWindow();
  void serverSettingsReturnsToChatsAndSkipsRedundantReconnect();
  void desktopWindowFocusLossDoesNotSuspendSession();

private:
  std::unique_ptr<QTemporaryDir> tempDir;
  bool insideRoot(QWidget* child, QWidget* root, int margin = 4) const;
};

void TestChatClientUi::initTestCase() {
  qRegisterMetaType<CollabChatMessage>();
  qRegisterMetaType<ChatSessionState>("ChatSessionState");
}

void TestChatClientUi::init() {
  tempDir = std::make_unique<QTemporaryDir>();
  QVERIFY(tempDir->isValid());
}

void TestChatClientUi::cleanup() {
  tempDir.reset();
}

bool TestChatClientUi::insideRoot(QWidget* child, QWidget* root,
  int margin) const {
  if (!child || !root) {
    return false;
  }
  const QRect r(child->mapTo(root, QPoint(0, 0)), child->size());
  return r.left() >= -margin && r.top() >= -margin
    && r.right() <= root->width() + margin
    && r.bottom() <= root->height() + margin;
}

void TestChatClientUi::initialLoginStateAndRegisterSeedBackupFlow() {
  UiFakeHolder holder;
  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.show();

  QCOMPARE(controller.currentPageIndex(), 0);
  QCOMPARE(controller.currentPage(), ChatUiPage::Login);
  QCOMPARE(controller.session()->state(), ChatSessionState::LoggedOut);
  QVERIFY(!controller.session()->isStoreOpen());
  QCOMPARE(w.stackWidget()->currentIndex(), 0);
  QVERIFY(!w.seedBackupBox()->isVisibleTo(&w));

  QStringList words;
  QString err;
  QVERIFY2(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), &words, &err),
    qPrintable(err));
  QCOMPARE(words.size(), 12);
  QCOMPARE(controller.currentPageIndex(), 0);
  QVERIFY(w.seedBackupBox()->isVisibleTo(&w));
  QVERIFY(!w.seedWordsLabel()->text().isEmpty());
  QVERIFY(controller.session()->isStoreOpen());
  QCOMPARE(controller.ownAuthorSubject(), QStringLiteral("user:")
    + controller.auth()->session()->userHash);

  w.seedBackupContinueButton()->click();
  QCOMPARE(controller.currentPageIndex(), 1);
  QCOMPARE(w.stackWidget()->currentIndex(), 1);
  QVERIFY(!w.seedBackupBox()->isVisibleTo(&w));

  controller.logout();
  QCOMPARE(controller.session()->state(), ChatSessionState::LoggedOut);
  QVERIFY(!controller.session()->isStoreOpen());
  QVERIFY(!controller.auth()->isAuthenticated());
  QCOMPARE(controller.currentPageIndex(), 0);
  QCOMPARE(w.stackWidget()->currentIndex(), 0);

  QVERIFY(!controller.login(QStringLiteral("alice"), QStringLiteral("bad-pass"), &err));
  QVERIFY(!err.isEmpty());
  QCOMPARE(controller.currentPageIndex(), 0);
  QVERIFY(!controller.session()->isStoreOpen());

  QVERIFY2(controller.login(QStringLiteral("alice"),
    QStringLiteral("pass12345"), &err), qPrintable(err));
  QCOMPARE(controller.currentPageIndex(), 1);
  QVERIFY(controller.session()->isStoreOpen());

  // UserAuthService запрещает повторный импорт уже зарегистрированного ключа,
  // поэтому импортируем seed отдельной свежей учётной записи.
  QStringList otherWords;
  {
    UserAuthService generator(tempDir->filePath(QStringLiteral("gen-auth")),
      QStringLiteral(RED_TEST_BIP39_WORDLIST));
    QVERIFY(generator.registerUser(QStringLiteral("generator"), QStringLiteral("genpass123"),
      &otherWords, QStringLiteral("Gen")));
    generator.logout();
  }
  QVERIFY2(controller.importSeedPhrase(otherWords.join(QLatin1Char(' ')),
    QStringLiteral("pass12345"), QStringLiteral("imported-bob"), &err),
    qPrintable(err));
  QCOMPARE(controller.currentPageIndex(), 1);
  QVERIFY(controller.session()->isStoreOpen());
}

void TestChatClientUi::connectCatalogRoomOpenChatAndLiveEchoDedup() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral("Альфа"));
    g->preloadMessages(QStringLiteral("room-alpha"), 5);
  };

  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.show();

  QString err;
  QVERIFY2(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), nullptr, &err),
    qPrintable(err));
  controller.confirmSeedBackup();

  QVERIFY2(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000,
    {ChatServerEndpoint{QStringLiteral("127.0.0.2"), 49001}},
    QStringLiteral("room-pass"), QStringLiteral("tls-ca"), QString(), QString(),
    QString(), &err), qPrintable(err));
  QVERIFY(!controller.isInsecureConnectionConfig());
  QVERIFY(!w.insecureBanner()->isVisibleTo(&w));

  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(), 2, 10000);
  QTRY_COMPARE_WITH_TIMEOUT(w.stackWidget()->currentIndex(), 2, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(controller.rooms().size(), 2, 5000);
  QCOMPARE(w.roomListWidget()->count(), 2);

  controller.openRoom(QStringLiteral("room-alpha"));
  QCOMPARE(controller.currentPageIndex(), 3);
  QCOMPARE(w.stackWidget()->currentIndex(), 3);
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Online, 10000);
  QTRY_COMPARE_WITH_TIMEOUT(controller.chatModel()->count(), 5, 10000);
  QCOMPARE(w.roomTitleLabel()->text(), QStringLiteral("Альфа"));

  const ChatFeatures features = w.chatWidget()->features();
  QVERIFY(!features.attachments);
  QVERIFY(!features.stickers);
  QVERIFY(!features.externalEditor);
  QVERIFY(!features.editDelete);
  QVERIFY(!w.chatWidget()->inputWidget()->insertFileMedia(
    QStringLiteral("/tmp/no-such-image.png")));
  QCOMPARE(w.chatWidget()->inputWidget()->attachmentCount(), 0);

  UiFakeGateway* gw = holder.last;
  QVERIFY(gw);
  emit w.chatWidget()->messageSubmitted(QStringLiteral("Привет мобильный"));
  QCOMPARE(w.chatWidget()->inputText(), QString());
  QVERIFY(w.chatWidget()->inputText().isEmpty());

  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->pendingOutboxCount(), 0, 5000);
  QTRY_COMPARE_WITH_TIMEOUT(controller.chatModel()->count(), 6, 5000);
  QVERIFY(gw->storedServerMessages.size() == 6);

  QSet<QString> ids;
  for (const Feed::Entry& entry : controller.chatModel()->entries()) {
    QVERIFY2(!ids.contains(entry.id), "Дубликат записи в модели ленты");
    ids.insert(entry.id);
  }
  QCOMPARE(ids.size(), 6);

  QVector<ChatMessage> history;
  QVERIFY(controller.session()->store()->loadHistory(QStringLiteral("room-alpha"),
    0, &history, &err));
  QCOMPARE(history.size(), 6);
  int ownCount = 0;
  for (const ChatMessage& m : history) {
    if (m.text == QStringLiteral("Привет мобильный")) {
      ++ownCount;
      QCOMPARE(m.author, controller.ownAuthorSubject());
    }
  }
  QCOMPARE(ownCount, 1);

  // Подгрузка старых страниц из хранилища ленты не создаёт дублей и уважает границу.
  Feed::Request olderReq;
  olderReq.direction = Feed::Direction::Older;
  olderReq.limit = 2;
  const QVector<Feed::Entry> newest = controller.roomFeedStorage()->load(olderReq);
  QCOMPARE(newest.size(), 2);
  olderReq.anchorSequence = newest.first().sequence;
  const QVector<Feed::Entry> prev = controller.roomFeedStorage()->load(olderReq);
  QCOMPARE(prev.size(), 2);
  QVERIFY(prev.last().sequence < newest.first().sequence);
}

void TestChatClientUi::offlineOutboxIndicatorAndBackNavigationAndInsecureBanner() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral("Альфа"));
  };

  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.show();

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), nullptr, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QStringLiteral("room-pass"), QStringLiteral("tls-ca"), QString(), QString(),
    QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(), 2, 10000);

  controller.openRoom(QStringLiteral("room-alpha"));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Online, 10000);

  UiFakeGateway* gw = holder.last;
  QVERIFY(gw);
  holder.defaultAutoConnect = false;
  gw->autoConnect = false;
  gw->disconnectFromServer();
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Offline, 5000);

  emit w.chatWidget()->messageSubmitted(QStringLiteral("offline-1"));
  emit w.chatWidget()->messageSubmitted(QStringLiteral("offline-2"));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->pendingOutboxCount(), 2, 5000);
  QVERIFY(controller.sessionStatusText().contains(QStringLiteral("Offline")));
  QVERIFY(controller.sessionStatusText().contains(QStringLiteral("сохранены локально")));
  QCOMPARE(w.statusLabel()->text(), controller.sessionStatusText());
  QVERIFY(w.outboxStatusLabel()->text().contains(QStringLiteral("2")));
  QVERIFY(w.roomOutboxLabel()->text().contains(QStringLiteral("2")));

  QVector<ChatOutboxItem> outbox;
  QVERIFY(controller.session()->store()->listOutbox(QStringLiteral("room-alpha"),
    &outbox, &err));
  QCOMPARE(outbox.size(), 2);

  w.backToRoomListButton()->click();
  QCOMPARE(w.stackWidget()->currentIndex(), 2);
  QCOMPARE(controller.currentPageIndex(), 2);
  QVERIFY(controller.session()->activeServiceId().isEmpty());

  // Переключение в plain-dev с выключенным autoConnect шлюза удерживает Offline/Connecting
  // и сразу включает баннер небезопасного соединения.
  QVERIFY(controller.connectWithParams(QStringLiteral("10.0.2.2"), 49000, {},
    QStringLiteral("room-pass"), QStringLiteral("plain-dev"), QString(), QString(),
    QString(), &err));
  QVERIFY(controller.isInsecureConnectionConfig());
  QTRY_VERIFY_WITH_TIMEOUT(w.insecureBanner()->isVisibleTo(&w), 2000);

  QVERIFY(controller.connectWithParams(QStringLiteral("10.0.2.2"), 49001, {},
    QStringLiteral("room-pass"), QStringLiteral("insecure-tls"), QString(), QString(),
    QString(), &err));
  QVERIFY(controller.isInsecureSessionActiveOrConfigured());
  QVERIFY(w.insecureBanner()->isVisibleTo(&w));

  holder.defaultAutoConnect = true;
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QStringLiteral("room-pass"), QStringLiteral("tls-ca"), QString(), QString(),
    QString(), &err));
  QVERIFY(!controller.isInsecureConnectionConfig());
  QTRY_VERIFY_WITH_TIMEOUT(!w.insecureBanner()->isVisibleTo(&w), 5000);
}

void TestChatClientUi::qsettingsStoresNoSecretsAndLogoutClosesStore() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral("Альфа"));
  };

  const QString settingsPath = tempDir->filePath(QStringLiteral("settings.ini"));
  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = settingsPath;
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  const QString userPass = QStringLiteral("MyUserPass!999");
  const QString roomPass = QStringLiteral("MyRoomSecret!888");

  QStringList words;
  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("secretuser"), userPass,
    QStringLiteral("SecretUser"), &words, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49077,
    {ChatServerEndpoint{QStringLiteral("127.0.0.8"), 49078}}, roomPass,
    QStringLiteral("tls-ca"), QStringLiteral("C:/ca/test-ca.pem"), QString(),
    QStringLiteral("11112222333344445555666677778888"), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(), 2, 10000);

  controller.openRoom(QStringLiteral("room-alpha"));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Online, 10000);
  QVERIFY(controller.sendCurrentText(QStringLiteral("сохранённое секретное история"), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->pendingOutboxCount(), 0, 5000);

  const QByteArray storeKeyHex = controller.auth()->session()->storeKey.toHex();
  QFile file(settingsPath);
  QVERIFY2(file.open(QIODevice::ReadOnly), "Файл QSettings должен быть создан");
  const QString rawSettings = QString::fromUtf8(file.readAll());
  QVERIFY(rawSettings.contains(QStringLiteral("127.0.0.1")));
  QVERIFY(!rawSettings.contains(userPass));
  QVERIFY(!rawSettings.contains(roomPass));
  QVERIFY(!rawSettings.contains(words.join(QLatin1Char(' '))));
  QVERIFY(!rawSettings.contains(QString::fromLatin1(storeKeyHex), Qt::CaseInsensitive));

  controller.logout();
  QCOMPARE(controller.session()->state(), ChatSessionState::LoggedOut);
  QVERIFY(!controller.session()->isStoreOpen());
  QVERIFY(controller.session()->store() == nullptr);
  QVERIFY(!controller.auth()->isAuthenticated());
  QCOMPARE(controller.currentPageIndex(), 0);

  QVERIFY2(controller.login(QStringLiteral("secretuser"), userPass, &err),
    qPrintable(err));
  QVERIFY(controller.session()->isStoreOpen());
  QVector<ChatMessage> restored;
  QVERIFY(controller.session()->store()->loadHistory(QStringLiteral("room-alpha"),
    0, &restored, &err));
  bool found = false;
  for (const ChatMessage& m : restored) {
    if (m.text == QStringLiteral("сохранённое секретное история")) {
      found = true;
    }
  }
  QVERIFY2(found, qPrintable(QStringLiteral("После повторного входа локальная история не найдена: rows=%1")
    .arg(restored.size())));

  const ChatClientConfig savedCfg = controller.clientConfig();
  QVERIFY(savedCfg.serverHost == QLatin1String("127.0.0.1"));
  QCOMPARE(savedCfg.serverPort, static_cast<quint16>(49077));
  QCOMPARE(savedCfg.endpoints.size(), 1);
  QVERIFY(savedCfg.roomPassword.isEmpty());
}

void TestChatClientUi::portraitLandscapeKeyboardFontScaleAndFontFallbackLayout() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral(
      "ОченьДлинноеНазваниеКомнатыБезПробеловКотороеНеДолжноРастягиватьОкноИнтерфейса123456789"));
    g->preloadMessages(QStringLiteral("room-alpha"), 6);
  };

  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);

  QVERIFY(w.minimumWidth() < 600);
  QVERIFY(w.minimumHeight() < 600);
  QVERIFY(w.maximumWidth() > 1400);
  QVERIFY(w.maximumHeight() > 900);

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), nullptr, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(), 2, 10000);
  controller.openRoom(QStringLiteral("room-alpha"));
  QTRY_COMPARE_WITH_TIMEOUT(controller.chatModel()->count(), 6, 10000);

  emit w.chatWidget()->messageSubmitted(QString(200, QChar(0x044B)));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->pendingOutboxCount(), 0, 5000);

  QVERIFY(w.minimumSizeHint().width() < 340);
  QVERIFY2(w.minimumSizeHint().height() < 340,
    qPrintable(QStringLiteral("minimumSizeHint=%1x%2")
      .arg(w.minimumSizeHint().width()).arg(w.minimumSizeHint().height())));
  const QList<QSize> sizes = {
    QSize(360, 740),   // портрет
    QSize(740, 360),   // альбомная
    QSize(360, 340),   // открытая экранная клавиатура
    QSize(320, 480),   // узкий экран
  };
  for (const QSize& sz : sizes) {
    w.resize(sz);
    w.show();
    QTest::qWait(40);
    QVERIFY2(w.size() == sz,
      qPrintable(QStringLiteral("Окно ограничено minimumSizeHint: запрошено %1x%2, фактически %3x%4")
        .arg(sz.width()).arg(sz.height()).arg(w.width()).arg(w.height())));
    QVERIFY2(insideRoot(w.backToRoomListButton(), &w, 4),
      qPrintable(QStringLiteral("Кнопка «Назад» вне окна при %1x%2")
        .arg(sz.width()).arg(sz.height())));
    QVERIFY2(insideRoot(w.chatWidget()->inputWidget(), &w, 4),
      qPrintable(QStringLiteral("Поле ввода вне окна при %1x%2")
        .arg(sz.width()).arg(sz.height())));
    QVERIFY2(w.chatWidget()->inputWidget()->mapTo(&w, QPoint(0, 0)).y()
        < w.height(), "Поле ввода должно оставаться видимым");
  }

  QFont scaledFont = w.font();
  scaledFont.setPointSize(qMax(12, scaledFont.pointSize() + 4));
  w.setFont(scaledFont);
  w.resize(360, 420);
  QTest::qWait(40);
  QVERIFY(w.minimumSizeHint().width() < 600);
  QVERIFY(insideRoot(w.backToRoomListButton(), &w, 4));
  QVERIFY(insideRoot(w.chatWidget()->inputWidget(), &w, 4));

  w.setFont(QFont(QStringLiteral("sans-serif")));
  w.resize(360, 360);
  QTest::qWait(40);
  QVERIFY(insideRoot(w.backToRoomListButton(), &w, 4));
  QVERIFY(insideRoot(w.chatWidget()->inputWidget(), &w, 4));
}

void TestChatClientUi::applicationLifecycleMappingThroughController() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral("Альфа"));
  };

  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.show();

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), nullptr, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Online, 10000);

  UiFakeGateway* gw = holder.last;
  QVERIFY(gw);
  const int connectsBefore = gw->connectCalls;

  controller.handleApplicationState(Qt::ApplicationInactive);
  QCOMPARE(controller.session()->state(), ChatSessionState::Suspended);
  QCOMPARE(w.statusLabel()->text(), controller.sessionStatusText());

  controller.handleApplicationState(Qt::ApplicationSuspended);
  QCOMPARE(controller.session()->state(), ChatSessionState::Suspended);
  QTest::qWait(120);
  QCOMPARE(gw->connectCalls, connectsBefore);

  controller.handleApplicationState(Qt::ApplicationActive);
  QVERIFY2(gw->connectCalls >= connectsBefore + 1,
    qPrintable(QStringLiteral("Возобновление должно сразу начать соединение: state=%1, calls=%2, before=%3")
      .arg(static_cast<int>(controller.session()->state())).arg(gw->connectCalls).arg(connectsBefore)));
  QVERIFY(controller.session()->state() != ChatSessionState::Suspended);
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(),
    ChatSessionState::Online, 10000);
}

void TestChatClientUi::connectionFailureReasonShownInErrorLabelAndLog() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* gateway) {
    gateway->failConnect = true;
  };

  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.resize(360, 740);
  w.show();

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("bob"),
    QStringLiteral("pass12345"), QStringLiteral("Bob"), nullptr, &err));
  controller.confirmSeedBackup();
  QCOMPARE(controller.currentPageIndex(), static_cast<int>(ChatUiPage::ServerConnect));

  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49123, {},
    QString(), QStringLiteral("plain-dev"), QString(), QString(), QString(), &err));
  QVERIFY(holder.last != nullptr);

  QCOMPARE(controller.session()->state(), ChatSessionState::Offline);
  QVERIFY2(controller.lastErrorText().contains(QStringLiteral("Connection refused")),
    qPrintable(controller.lastErrorText()));
  QVERIFY2(w.errorStatusLabel()->text().contains(QStringLiteral("Connection refused")),
    qPrintable(w.errorStatusLabel()->text()));
  QVERIFY(w.errorStatusLabel()->isVisibleTo(&w));

  const QString logText = w.connectionLogView()->toPlainText();
  QVERIFY2(logText.contains(QStringLiteral("49123")), qPrintable(logText));
  QVERIFY2(logText.contains(QStringLiteral("Причина отказа:")), qPrintable(logText));
  QVERIFY2(logText.contains(QStringLiteral("Connection refused")), qPrintable(logText));
  QVERIFY(w.logFilePathLabel()->text().contains(QStringLiteral("red-complex-chat.log")));
}

void TestChatClientUi::logDialogOpensSeparatelyFromMainWindow() {
  UiFakeHolder holder;
  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth-log"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store-log"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings-log.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.resize(360, 740);
  w.show();
  QTest::qWait(30);

  // На экране сервера больше нет большого журнала и подписи пути к файлу.
  auto* serverPage = w.pageWidget(static_cast<int>(ChatUiPage::ServerConnect));
  QVERIFY(serverPage != nullptr);
  QCOMPARE(serverPage->findChild<QPlainTextEdit*>(QStringLiteral("connectionLogView")),
    nullptr);
  auto* logButton = w.openLogButton();
  QVERIFY(logButton != nullptr);
  QCOMPARE(logButton->text(), QStringLiteral("Лог"));

  const QPoint statusPos = w.statusLabel()->mapTo(&w, QPoint(0, 0));
  const QPoint buttonPos = logButton->mapTo(&w, QPoint(0, 0));
  QVERIFY2(buttonPos.x() >= statusPos.x() + w.statusLabel()->width() - 2,
    qPrintable(QStringLiteral("Кнопка «Лог» должна быть правее надписи подключения: %1 vs %2")
      .arg(buttonPos.x()).arg(statusPos.x() + w.statusLabel()->width())));

  auto* dialog = w.findChild<QWidget*>(QStringLiteral("connectionLogDialog"));
  QVERIFY(dialog != nullptr);
  QVERIFY(!dialog->isVisible());

  w.connectionLogView()->appendPlainText(QStringLiteral("log-entry-marker"));
  logButton->click();
  QTRY_VERIFY_WITH_TIMEOUT(dialog->isVisible(), 3000);
  QVERIFY(w.connectionLogView()->toPlainText().contains(QStringLiteral("log-entry-marker")));
  // Текст занимает практически всю площадь окна журнала.
  QVERIFY(w.connectionLogView()->height() >= int(dialog->height() * 0.85));

  dialog->close();
  QTRY_VERIFY_WITH_TIMEOUT(!dialog->isVisible(), 3000);
  QVERIFY(w.isVisible());
}

void TestChatClientUi::serverSettingsReturnsToChatsAndSkipsRedundantReconnect() {
  UiFakeHolder holder;
  holder.customize = [](UiFakeGateway* g) {
    fillCatalog(&g->catalog, QStringLiteral("Альфа"));
  };
  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth-nav"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store-nav"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings-nav.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.resize(360, 740);
  w.show();

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("alice"),
    QStringLiteral("pass12345"), QStringLiteral("Alice"), nullptr, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(),
    static_cast<int>(ChatUiPage::RoomList), 10000);

  controller.openRoom(QStringLiteral("room-alpha"));
  QTRY_COMPARE_WITH_TIMEOUT(controller.currentPageIndex(),
    static_cast<int>(ChatUiPage::Room), 5000);
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(), ChatSessionState::Online, 5000);

  controller.showServerSettings();
  QCOMPARE(controller.currentPageIndex(), static_cast<int>(ChatUiPage::ServerConnect));
  QCOMPARE(controller.session()->state(), ChatSessionState::Online);
  QVERIFY(w.serverBackToRoomsButton()->isVisibleTo(&w));
  QVERIFY(controller.hasActiveConnection());

  UiFakeGateway* gw = holder.last;
  QVERIFY(gw != nullptr);
  const int connectsBefore = gw->connectCalls;

  // Повторный «Подключиться» с теми же параметрами — без задумывания/переподключения.
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QCOMPARE(controller.currentPageIndex(), static_cast<int>(ChatUiPage::RoomList));
  QCOMPARE(gw->connectCalls, connectsBefore);
  QCOMPARE(controller.session()->state(), ChatSessionState::Online);

  // Прямая кнопка «← К чатам» с экрана сервера тоже возвращает к чатам без разрыва.
  controller.showServerSettings();
  QVERIFY(w.serverBackToRoomsButton()->isVisibleTo(&w));
  w.serverBackToRoomsButton()->click();
  QCOMPARE(controller.currentPageIndex(), static_cast<int>(ChatUiPage::RoomList));
  QCOMPARE(controller.session()->state(), ChatSessionState::Online);
  QVERIFY(!w.serverBackToRoomsButton()->isVisibleTo(&w));

  // Смена параметров подключения на активной сессии запускает настоящий reconnect.
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49111, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(holder.last->lastPort, quint16(49111), 5000);
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(), ChatSessionState::Online, 5000);
}

void TestChatClientUi::desktopWindowFocusLossDoesNotSuspendSession() {
  UiFakeHolder holder;
  ChatClientUiDeps deps;
  deps.authRootDir = tempDir->filePath(QStringLiteral("auth-focus"));
  deps.storeDir = tempDir->filePath(QStringLiteral("store-focus"));
  deps.wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
  deps.settingsFilePath = tempDir->filePath(QStringLiteral("settings-focus.ini"));
  deps.gatewayFactory = [&holder](const ChatClientIdentity&, const ChatClientConfig&) {
    return holder.create();
  };

  ChatClientUiController controller(deps);
  MobileChatWidget w(&controller);
  w.resize(360, 740);
  w.show();

  QString err;
  QVERIFY(controller.registerUser(QStringLiteral("focususer"),
    QStringLiteral("pass12345"), QStringLiteral("Focus"), nullptr, &err));
  controller.confirmSeedBackup();
  QVERIFY(controller.connectWithParams(QStringLiteral("127.0.0.1"), 49000, {},
    QString(), QStringLiteral("tls-ca"), QString(), QString(), QString(), &err));
  QTRY_COMPARE_WITH_TIMEOUT(controller.session()->state(), ChatSessionState::Online, 10000);

#ifndef Q_OS_ANDROID
  // Симулируем сигнал ОС о потере фокуса главным окном (клик по другому окну на ПК).
  Qt::ApplicationState inactive = Qt::ApplicationInactive;
  QVERIFY(QMetaObject::invokeMethod(qApp, "applicationStateChanged",
    Qt::DirectConnection, QGenericArgument("Qt::ApplicationState", &inactive)));
  QCOMPARE(controller.session()->state(), ChatSessionState::Online);
  QVERIFY(holder.last && holder.last->isRunning());
#endif

  // Явный программный lifecycle остаётся строгим (используется мобильным lifecycle).
  controller.handleApplicationState(Qt::ApplicationInactive);
  QCOMPARE(controller.session()->state(), ChatSessionState::Suspended);
}

QTEST_MAIN(TestChatClientUi)
#include "test_chat_client_ui.moc"
