#include "Content/ChatClientModule/session/chat_client_session.h"
#include "Content/ChatClientModule/session/chat_client_types.h"
#include "Content/ChatClientModule/session/chat_network_gateway.h"
#include "Content/ChatClientModule/session/collab_network_gateway.h"

#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/access/room_board_rules.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Content/ChatClientModule/store/in_memory_chat_client_store.h"
#include "Content/ChatClientModule/store/sqlcipher_chat_client_store.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"
#include "Libs/UserAuth/auth_kdf.h"
#include "Libs/UserAuth/user_auth_service.h"

#include "Servers/CollabRoom/collab_room_server.h"
#include "Libs/CollabRoomStore/sqlcipher_room_store.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QtTest>

#include <sqlite3.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

namespace {

constexpr char kDbKeyHex[] =
  "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
constexpr char kRoomOpen[] = "room-open";
constexpr char kRoomPrivate[] = "room-private";
constexpr char kRoomViewDenied[] = "room-view-denied";
constexpr qint64 kBaseTs = 1750000000000LL;

QString fixturePath(const QString& name) {
  const QDir here(QFileInfo(QStringLiteral(__FILE__)).absolutePath());
  return QDir::cleanPath(here.filePath(QStringLiteral("../tcp/fixtures/") + name));
}

QByteArray makeSeed(int tag) {
  QByteArray seed(32, '\0');
  for (int i = 0; i < 32; ++i) {
    seed[i] = static_cast<char>((tag * 37 + i * 13 + 1) & 0xFF);
  }
  return seed;
}

ChatClientIdentity makeIdentity(int tag, const QString& displayName) {
  const auto keys = Identity::fromMasterSeed(makeSeed(tag));
  ChatClientIdentity id;
  id.keys = *keys;
  id.displayName = displayName;
  id.storeKeyHex = QCryptographicHash::hash(
    makeSeed(tag) + QByteArrayLiteral("-chat-store-key"),
    QCryptographicHash::Sha256).toHex();
  return id;
}

QString subjectOf(const ChatClientIdentity& id) {
  return QStringLiteral("user:") + id.keys.userHash;
}

PeerSessionInfo makeFakeServerSession(int tag) {
  const auto keys = Identity::fromMasterSeed(makeSeed(tag));
  PeerSessionInfo s;
  s.id = Identity::peerId(keys->signPublicKey).toLatin1();
  s.displayName = QStringLiteral("FakeServer");
  s.role = PeerRole::Host;
  s.features = CollabDefaults::defaultCollabFeatures();
  s.identity = Identity::createCard(*keys, s.displayName);
  return s;
}

QString fakeServerHex(const PeerSessionInfo& session) {
  return QString::fromLatin1(normalizePeerId(session.id));
}

ChatMessage makeChat(const QString& id, const QString& serviceId, qint64 seq,
  const QString& text, const QString& author = QStringLiteral("user:author")) {
  ChatMessage m;
  m.id = id;
  m.serviceId = serviceId;
  m.author = author;
  m.authorName = QStringLiteral("Author");
  m.text = text;
  m.timestampMs = kBaseTs + seq;
  m.serverSeq = seq;
  m.kind = QStringLiteral("text");
  return m;
}

QVector<ChatMessage> makeSeqMessages(const QString& idPrefix,
  const QString& serviceId, int firstSeq, int lastSeq) {
  QVector<ChatMessage> result;
  for (int s = firstSeq; s <= lastSeq; ++s) {
    result.append(makeChat(QStringLiteral("%1%2").arg(idPrefix).arg(s),
      serviceId, s, QStringLiteral("msg-%1").arg(s)));
  }
  return result;
}

QString chatTypeOf(const QByteArray& payload) {
  const QJsonDocument doc = QJsonDocument::fromJson(payload);
  return doc.object().value(QStringLiteral("type")).toString();
}

QByteArray joinedBytes(const QString& room, bool canSend, qint64 latestSeq,
  qint64 oldestSeq = 1) {
  return ChatSyncMessages::encodeChatJoined(room, QStringLiteral("member"),
    canSend, latestSeq, oldestSeq);
}

AccessRule allowRule(const QString& subject, const QString& key) {
  AccessRule r;
  r.subject = subject;
  r.scope = QStringLiteral("service");
  r.key = key;
  r.value = QStringLiteral("allow");
  return r;
}

AccessRule denyRule(const QString& subject, const QString& key) {
  AccessRule r;
  r.subject = subject;
  r.scope = QStringLiteral("service");
  r.key = key;
  r.value = QStringLiteral("deny");
  return r;
}

AccessPolicy chatPolicy(const QVector<AccessRule>& rules) {
  AccessPolicy policy;
  const auto decls = DocumentRights::declarationsFor(QStringLiteral("collab-chat"));
  for (const auto& rule : rules) {
    policy.setRule(rule, decls, nullptr);
  }
  return policy;
}

struct RoomSpec {
  QString id = QString::fromLatin1(kRoomOpen);
  QString title = QStringLiteral("Общий чат");
  QString trustMode = QStringLiteral("open");
  QHash<QString, QString> roles;
  QVector<AccessRule> rules;
};

QString writeRoomConfig(const QString& path, const QVector<RoomSpec>& specs) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QJsonArray rooms;
  for (const RoomSpec& spec : specs) {
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), spec.id);
    obj.insert(QStringLiteral("name"), spec.title);
    obj.insert(QStringLiteral("enabled"), true);
    obj.insert(QStringLiteral("owner"), QStringLiteral("user:room-owner"));
    obj.insert(QStringLiteral("trustMode"), spec.trustMode);
    QJsonObject roles;
    for (auto it = spec.roles.constBegin(); it != spec.roles.constEnd(); ++it) {
      roles.insert(it.key(), it.value());
    }
    obj.insert(QStringLiteral("roles"), roles);
    QJsonObject doc;
    doc.insert(QStringLiteral("id"), spec.id + QStringLiteral("-chat"));
    doc.insert(QStringLiteral("class"), QStringLiteral("collab-chat"));
    doc.insert(QStringLiteral("title"), spec.title);
    obj.insert(QStringLiteral("document"), doc);
    obj.insert(QStringLiteral("policy"), chatPolicy(spec.rules).toJson());
    rooms.append(obj);
  }
  QJsonObject root;
  root.insert(QStringLiteral("rooms"), rooms);
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return QString();
  }
  f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
  f.close();
  return path;
}

bool writeBinaryFile(const QString& path, const QByteArray& data) {
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  return f.write(data) == data.size();
}

CollabRoomServer::Options baseServerOptions(const QString& dataDir, quint16 port,
  bool plainTcp) {
  CollabRoomServer::Options o;
  o.name = QStringLiteral("ChatTestRoom");
  o.port = port;
  o.discovery = false;
  o.upnp = false;
  o.dataDir = dataDir;
  o.keyFile = QDir(dataDir).filePath(QStringLiteral("server.seed"));
  o.dbKeyHex = QString::fromLatin1(kDbKeyHex);
  o.transport = QStringLiteral("tcp");
  o.bindAddress = QStringLiteral("127.0.0.1");
  o.insecureDev = plainTcp;
  if (!plainTcp) {
    o.tlsCertFile = fixturePath(QStringLiteral("server1.pem"));
    o.tlsKeyFile = fixturePath(QStringLiteral("server1.key"));
  }
  return o;
}

TcpTlsOptions plainTcpClientTls() {
  TcpTlsOptions t;
  t.mode = TcpTlsMode::PlainTcp;
  t.allowInsecureDev = true;
  return t;
}

TcpTlsOptions ca1ClientTls() {
  TcpTlsOptions t;
  t.mode = TcpTlsMode::TlsRequired;
  t.caCertificateFiles = { fixturePath(QStringLiteral("ca1.pem")) };
  return t;
}

bool seedServerChat(const QString& dataDir, const RoomSpec& spec,
  const QVector<ChatMessage>& messages, QString* error = nullptr) {
  SqlCipherRoomStore store;
  const QString dbPath = QDir(dataDir).filePath(QStringLiteral("room.db"));
  if (!store.open(dbPath, QString::fromLatin1(kDbKeyHex), error)) {
    return false;
  }
  ServiceDescriptor descriptor;
  descriptor.id = spec.id;
  descriptor.name = spec.title;
  descriptor.kind = QStringLiteral("document-room");
  descriptor.enabled = true;
  descriptor.owner = QStringLiteral("user:room-owner");
  descriptor.authority.owner = descriptor.owner;
  descriptor.trustMode = spec.trustMode == QLatin1String("open")
    ? ServiceTrustMode::Open : ServiceTrustMode::GuestRoom;
  descriptor.document.id = spec.id + QStringLiteral("-chat");
  descriptor.document.documentClass = QStringLiteral("collab-chat");
  descriptor.document.title = spec.title;
  descriptor.document.storageKind = QStringLiteral("buffer");
  descriptor.document.storageRef = QStringLiteral("room:") + spec.id;
  const bool savedMeta = store.saveService(descriptor, error)
    && store.saveAccessPolicy(spec.id, chatPolicy(spec.rules), error);
  bool ok = savedMeta;
  for (auto it = spec.roles.constBegin(); it != spec.roles.constEnd(); ++it) {
    if (!store.saveRole(spec.id, it.key(), it.value(), error)) {
      ok = false;
    }
  }
  if (ok) {
    for (ChatMessage m : messages) {
      m.serviceId = spec.id;
      m.storageId = QStringLiteral("room:") + spec.id;
      if (!store.appendChatMessage(m, error)) {
        ok = false;
        break;
      }
    }
  }
  store.close();
  return ok;
}

class FakeChatScheduler final : public IChatScheduler {
public:
  struct Task {
    qint64 dueMs;
    TaskHandle id;
    std::function<void()> fn;
  };

  qint64 now = 100000;
  QVector<Task> tasks;
  TaskHandle nextId = 1;
  bool overflowed = false;

  qint64 nowMs() const override { return now; }

  TaskHandle schedule(int delayMs, std::function<void()> callback) override {
    const TaskHandle id = nextId++;
    tasks.append({now + qMax(0, delayMs), id, std::move(callback)});
    return id;
  }

  void cancel(TaskHandle handle) override {
    if (handle == 0) {
      return;
    }
    for (int i = tasks.size() - 1; i >= 0; --i) {
      if (tasks.at(i).id == handle) {
        tasks.removeAt(i);
      }
    }
  }

  void advanceBy(qint64 ms) {
    now += qMax<qint64>(0, ms);
    int iterations = 0;
    while (!overflowed) {
      int best = -1;
      for (int i = 0; i < tasks.size(); ++i) {
        if (tasks.at(i).dueMs > now) {
          continue;
        }
        if (best < 0 || tasks.at(i).dueMs < tasks.at(best).dueMs
            || (tasks.at(i).dueMs == tasks.at(best).dueMs
              && tasks.at(i).id < tasks.at(best).id)) {
          best = i;
        }
      }
      if (best < 0) {
        break;
      }
      if (++iterations > 10000) {
        overflowed = true;
        break;
      }
      Task chosen = tasks.at(best);
      tasks.removeAt(best);
      if (chosen.fn) {
        chosen.fn();
      }
    }
  }
};

class FakeChatGateway final : public IChatNetworkGateway {
  Q_OBJECT
public:
  int startCalls = 0;
  int stopCalls = 0;
  int connectCalls = 0;
  bool running = false;
  bool startShouldSucceed = true;
  bool connectShouldSucceed = true;
  bool sendShouldFail = false;
  bool e2e = true;

  QString lastHost;
  quint16 lastPort = 0;
  QStringList attemptedHosts;
  QVector<ChannelId> sentChannels;
  QVector<QByteArray> sent;
  int chatJoinCount = 0;
  int syncRequestCount = 0;
  int chatMessageSendCount = 0;
  int serviceLeaveCount = 0;
  int catalogRequestCount = 0;
  QVector<qint64> syncAfterSeqs;
  QVector<QString> sentChatIds;
  PeerSessionInfo serverSession;
  std::function<void(ChannelId, const QByteArray&)> onSendPayload;

  explicit FakeChatGateway(const PeerSessionInfo& serverSessionIn,
    QObject* parent = nullptr)
    : IChatNetworkGateway(parent)
    , serverSession(serverSessionIn) {}

  bool start(QString* error = nullptr) override {
    ++startCalls;
    if (!startShouldSucceed) {
      if (error) *error = QStringLiteral("fake start failed");
      return false;
    }
    running = true;
    return true;
  }

  void stop() override {
    ++stopCalls;
    running = false;
  }

  bool isRunning() const override { return running; }

  bool connectToEndpoint(const QString& host, quint16 port,
    const QString& password, QString* error = nullptr) override {
    Q_UNUSED(password);
    ++connectCalls;
    lastHost = host;
    lastPort = port;
    attemptedHosts.append(QStringLiteral("%1:%2").arg(host).arg(port));
    if (!connectShouldSucceed) {
      if (error) *error = QStringLiteral("fake connect failed");
      return false;
    }
    return true;
  }

  bool send(const PeerId& peer, ChannelId channel, const QByteArray& payload,
    QString* error = nullptr) override {
    Q_UNUSED(peer);
    sentChannels.append(channel);
    sent.append(payload);
    if (sendShouldFail) {
      if (error) *error = QStringLiteral("fake send failed");
      return false;
    }
    const QString type = chatTypeOf(payload);
    if (type == QLatin1String("chat-join")) {
      ++chatJoinCount;
    }
    else if (type == QLatin1String("chat-sync-request")) {
      ++syncRequestCount;
      const auto env = CollabMessages::decode(payload);
      if (env) {
        syncAfterSeqs.append(env->body.value(QStringLiteral("afterSeq")).toInteger());
      }
    }
    else if (type == QLatin1String("chat-message")) {
      ++chatMessageSendCount;
      const auto m = ChatMessage::fromJson(QJsonDocument::fromJson(payload).object());
      if (m) sentChatIds.append(m->id);
    }
    else if (type == QLatin1String("service-leave")) {
      ++serviceLeaveCount;
    }
    else if (type == QLatin1String("catalog-request")) {
      ++catalogRequestCount;
    }
    if (onSendPayload) onSendPayload(channel, payload);
    return true;
  }

  void disconnectAll() override {}

  QVector<PeerSessionInfo> peers() const override {
    return running ? QVector<PeerSessionInfo>{serverSession}
      : QVector<PeerSessionInfo>{};
  }

  bool isE2EEnabled() const override { return e2e; }

  void simulatePeerConnected() { emit peerConnected(serverSession); }
  void simulateMessage(const QByteArray& payload, ChannelId channel = 0) {
    emit messageReceived(serverSession.id, channel, payload);
  }
  void simulateDisconnected(
    DisconnectReason reason = DisconnectReason::TransportError) {
    emit peerDisconnected(serverSession.id, reason);
  }

  QVector<QByteArray> sentOfType(const QString& type) const {
    QVector<QByteArray> result;
    for (const QByteArray& payload : sent) {
      if (chatTypeOf(payload) == type) result.append(payload);
    }
    return result;
  }
};

// Декоратор реального сетевого шлюза: собирает статистику пакетов по каналу wire.
struct GatewayWireStats {
  int chatJoinSent = 0;
  int chatSyncRequestSent = 0;
  int chatMessageSent = 0;
  int syncPagesReceived = 0;
  QVector<qint64> syncAfterSeqs;
};

class CountingGateway final : public IChatNetworkGateway {
  Q_OBJECT
public:
  std::unique_ptr<CollabNetworkGateway> inner;
  std::shared_ptr<GatewayWireStats> stats;

  CountingGateway(const ChatClientIdentity& id, const ChatClientConfig& cfg,
    std::shared_ptr<GatewayWireStats> sharedStats)
    : inner(std::make_unique<CollabNetworkGateway>(id, cfg))
    , stats(std::move(sharedStats)) {
    QObject::connect(inner.get(), &IChatNetworkGateway::peerConnected, this,
      &CountingGateway::peerConnected);
    QObject::connect(inner.get(), &IChatNetworkGateway::peerDisconnected, this,
      &CountingGateway::peerDisconnected);
    QObject::connect(inner.get(), &IChatNetworkGateway::transportError, this,
      &CountingGateway::transportError);
    QObject::connect(inner.get(), &IChatNetworkGateway::messageReceived, this,
      [this](const PeerId& peer, ChannelId ch, const QByteArray& payload) {
        if (chatTypeOf(payload) == QLatin1String("chat-sync-page")) {
          ++stats->syncPagesReceived;
        }
        emit messageReceived(peer, ch, payload);
      });
  }

  ~CountingGateway() override { inner.reset(); }

  bool start(QString* error = nullptr) override { return inner->start(error); }
  void stop() override { inner->stop(); }
  bool isRunning() const override { return inner->isRunning(); }
  bool connectToEndpoint(const QString& host, quint16 port,
    const QString& password, QString* error = nullptr) override {
    return inner->connectToEndpoint(host, port, password, error);
  }
  bool send(const PeerId& peer, ChannelId channel, const QByteArray& payload,
    QString* error = nullptr) override {
    const QString type = chatTypeOf(payload);
    if (type == QLatin1String("chat-join")) ++stats->chatJoinSent;
    else if (type == QLatin1String("chat-message")) ++stats->chatMessageSent;
    else if (type == QLatin1String("chat-sync-request")) {
      ++stats->chatSyncRequestSent;
      const auto env = CollabMessages::decode(payload);
      if (env) {
        stats->syncAfterSeqs.append(
          env->body.value(QStringLiteral("afterSeq")).toInteger());
      }
    }
    return inner->send(peer, channel, payload, error);
  }
  void disconnectAll() override { inner->disconnectAll(); }
  QVector<PeerSessionInfo> peers() const override { return inner->peers(); }
  bool isE2EEnabled() const override { return inner->isE2EEnabled(); }
};

// Обёртка SQLCipher store с инъекцией сбоев записи страницы.
class FaultyStore final : public IChatClientStore {
public:
  std::unique_ptr<SqlCipherChatClientStore> inner =
    std::make_unique<SqlCipherChatClientStore>();
  bool failPageWrites = false;
  int failedPageWrites = 0;

  bool open(const QString& p, const QByteArray& k, QString* e) override {
    return inner->open(p, k, e);
  }
  void close() override { inner->close(); }
  bool isOpen() const override { return inner->isOpen(); }
  bool saveMessagesPage(const ChatCursorKey& key,
    const QVector<ChatMessage>& msgs, qint64 newCursor, QString* e) override {
    if (failPageWrites) {
      ++failedPageWrites;
      if (e) *e = QStringLiteral("injected page write failure");
      return false;
    }
    return inner->saveMessagesPage(key, msgs, newCursor, e);
  }
  bool loadCursor(const ChatCursorKey& k, qint64* afterSeq, QString* e) override {
    return inner->loadCursor(k, afterSeq, e);
  }
  bool loadHistory(const QString& s, int limit, QVector<ChatMessage>* out,
    QString* e) override {
    return inner->loadHistory(s, limit, out, e);
  }
  bool containsMessage(const QString& s, const QString& id,
    qint64* seq) override {
    return inner->containsMessage(s, id, seq);
  }
  bool enqueueOutbox(const ChatOutboxItem& item, QString* e) override {
    return inner->enqueueOutbox(item, e);
  }
  bool listOutbox(const QString& s, QVector<ChatOutboxItem>* out,
    QString* e) override {
    return inner->listOutbox(s, out, e);
  }
  bool markOutboxAttempt(const QString& s, const QString& id,
    const QString& err, bool perm, QString* e) override {
    return inner->markOutboxAttempt(s, id, err, perm, e);
  }
  bool removeOutbox(const QString& s, const QString& id, QString* e) override {
    return inner->removeOutbox(s, id, e);
  }
};

// Прямой клиент старого протокола поверх CollabNetworkService (как CollabHostService:
// E2E send, каналы control=0/document=1, sync-request + chat-message без chat-join).
struct LegacyTcpClient {
  IdentityKeys keys;
  QString displayName;
  TcpTlsOptions tlsOptions;
  QString password;
  std::shared_ptr<CommandContext> context;
  std::unique_ptr<CollabNetworkService> net;
  PeerId serverPeer;
  QVector<QByteArray> payloads;
  QVector<ChannelId> channels;
  QVector<ChatMessage> chatMessages;
  QVector<QJsonObject> catalogResponses;

  LegacyTcpClient(const ChatClientIdentity& id, const TcpTlsOptions& tls,
    const QString& roomPassword)
    : keys(id.keys), displayName(id.displayName), tlsOptions(tls),
      password(roomPassword) {
    context = std::make_shared<CommandContext>(nullptr, nullptr,
      QStringLiteral("legacy.test.client"), nullptr);
    auto crypto = std::make_shared<IdentityCollabCrypto>(id.keys);
    const IdentityCard card = Identity::createCard(id.keys, id.displayName);
    const QByteArray roomPass = roomPassword.toUtf8();

    CollabNetworkService::TransportFactory tf = [tls]() {
      auto t = std::make_unique<TcpPeerTransport>(false);
      t->setTlsOptions(tls);
      t->setConnectTimeoutMs(5000);
      return std::unique_ptr<IPeerTransport>(std::move(t));
    };
    net = std::make_unique<CollabNetworkService>(context, tf,
      [card, roomPass, keyCopy = id.keys](TransportConfig& c, QString*) mutable {
        c.appId = QByteArrayLiteral("redcomplex.tools");
        c.displayName = card.displayName;
        c.role = PeerRole::Guest;
        c.listenPort = 0;
        c.lanDiscovery = false;
        c.discoveryAnnounce = false;
        c.roomPassword = roomPass;
        c.channels = CollabDefaults::defaultChannelSpecs();
        c.features = CollabDefaults::defaultCollabFeatures();
        c.identity = card;
        c.signTranscript = [keyCopy](const QByteArray& transcript) {
          return Identity::sign(keyCopy, transcript);
        };
        c.handshakeTimeoutMs = 5000;
        return true;
      }, crypto, nullptr);
    net->setRoomPassword(password);
    QObject::connect(net.get(), &CollabNetworkService::peerConnected, net.get(),
      [this](const PeerSessionInfo& s) {
        if (serverPeer.isEmpty()) serverPeer = s.id;
      });
    QObject::connect(net.get(), &CollabNetworkService::messageReceived,
      net.get(), [this](const PeerId&, ChannelId ch, const QByteArray& p) {
        channels.append(ch);
        payloads.append(p);
        const auto env = CollabMessages::decode(p);
        if (!env) return;
        if (env->type == QLatin1String("chat-message")) {
          const auto m = ChatMessage::fromJson(env->body);
          if (m) chatMessages.append(*m);
        }
        else if (env->type == QLatin1String("catalog-response")) {
          catalogResponses.append(env->body);
        }
      });
  }

  ~LegacyTcpClient() { stop(); }

  bool connectToServer(const QString& host, quint16 port, QString* error = nullptr) {
    QString e;
    if (!net->setEnabled(true, &e)) {
      if (error) *error = e;
      return false;
    }
    if (!net->connectTo(QStringLiteral("%1:%2").arg(host).arg(port), password,
        &e)) {
      if (error) *error = e;
      return false;
    }
    return true;
  }

  bool sendRaw(ChannelId ch, const QByteArray& payload) {
    if (serverPeer.isEmpty()) return false;
    return net->send(serverPeer, ch, payload, nullptr);
  }

  void stop() {
    if (net) {
      net->setEnabled(false, nullptr);
      net.reset();
    }
    serverPeer.clear();
  }

  int countChatText(const QString& text, bool onlySync, bool* syncFlagFilterSet = nullptr) const {
    Q_UNUSED(syncFlagFilterSet);
    int count = 0;
    for (const ChatMessage& m : chatMessages) {
      if (m.text == text && (!onlySync || m.sync)) ++count;
    }
    return count;
  }
};

ChatCursorKey cursorFor(const ChatClientIdentity& id, const QString& serverHex,
  const QString& room) {
  ChatCursorKey k;
  k.accountUserHash = id.keys.userHash;
  k.serverIdentity = serverHex;
  k.roomId = room;
  return k;
}

// Отвечает на один outstanding sync-request срезом messages по курсору afterSeq.
bool fakeServeNextPage(ChatClientSession& session, FakeChatGateway& gateway,
  const QVector<ChatMessage>& messages, int pageLimit,
  qint64* lastAfterSeqServed = nullptr) {
  if (gateway.syncRequestCount == 0 || gateway.syncAfterSeqs.isEmpty()) {
    return false;
  }
  const qint64 afterSeq = gateway.syncAfterSeqs.last();
  if (lastAfterSeqServed) *lastAfterSeqServed = afterSeq;
  QVector<ChatMessage> slice;
  qint64 nextCursor = afterSeq;
  bool hasMore = false;
  for (const ChatMessage& m : messages) {
    if (m.serverSeq <= afterSeq) continue;
    if (slice.size() < pageLimit) {
      slice.append(m);
      nextCursor = m.serverSeq;
    }
    else {
      hasMore = true;
      break;
    }
  }
  if (slice.isEmpty()) {
    hasMore = false;
    nextCursor = qMax<qint64>(0, afterSeq);
  }
  gateway.simulateMessage(ChatSyncMessages::encodeChatSyncPage(
    session.activeServiceId(), slice, nextCursor, hasMore, 0));
  return true;
}

} // namespace

class TestChatClient : public QObject {
  Q_OBJECT

private slots:
  void init();
  void cleanup();

  void statusLabelsAndConfigDefaults();
  void offlineOutboxPersistsAcrossSessionKillAndSendsInFifoOrderOnAck();
  void multiPageCatchUpBeyond1000MessagesExactlyOnceOverTcp();
  void duplicatePageAndDuplicateLiveChatMessageNoDuplicates();
  void lostAckRetrySameMessageIdSingleRowAndSameServerSeq();
  void storeWriteFailureDoesNotAdvanceCursorAndLaterRecovers();
  void liveMessagesDuringMultiPageSyncBufferedAndMergedWithoutLossOrDuplicates();
  void serverRestartKeepsServerSeqAndClientCatchesUpFromOldCursorOverTcp();
  void twoAccountsAndTwoServersDoNotShareCursor();
  void unauthorizedOrCanViewDeniedPeerCannotJoinOrSync();
  void expectedServerPeerIdPinMismatchBlocksJoinAndOutbox();
  void tlsRealSessionExchangeAndWrongCaFails();
  void wrongRoomPasswordRejectedByServer();
  void suspendStopsAllNetworkActivityAndResumeConnectsImmediately();
  void activeBackoffGrowsWithJitterScheduleAndResetsOnOnline();
  void repeatedResumeAndConnectSignalsDoNotDuplicateJoinOrTransports();
  void cursorGapOldestAvailableSeqSurfacesHistoryGapNotice();
  void chatErrorRejectionMarksOutboxWithoutTightLoopAndRetryButtonWorks();
  void authServiceGatesEncryptedStoreAndSurvivesRelogin();
  void legacyProtocolClientAndNewSessionExchangeLiveTextOnTcpRoom();
  void endpointRotationDeduplicatesAndAdvancesOnFailure();

private:
  QString tempPath(const QString& name) const {
    return QDir(tempDir->path()).filePath(name);
  }
  std::unique_ptr<QTemporaryDir> tempDir;
};

void TestChatClient::init() {
  tempDir = std::make_unique<QTemporaryDir>();
  QVERIFY2(tempDir->isValid(), "QTemporaryDir не создан");
  qRegisterMetaType<PeerSessionInfo>();
}

void TestChatClient::cleanup() {
  tempDir.reset();
}

void TestChatClient::statusLabelsAndConfigDefaults() {
  const ChatClientConfig defaults;
  QCOMPARE(defaults.tlsOptions.mode, TcpTlsMode::TlsRequired);
  QCOMPARE(defaults.pageLimit, ChatSyncMessages::kDefaultSyncPageLimit);

  QCOMPARE(chatSessionStateName(ChatSessionState::LoggedOut),
    QStringLiteral("LoggedOut"));
  QCOMPARE(chatSessionStateName(ChatSessionState::Online),
    QStringLiteral("Online"));
  QCOMPARE(chatSessionStateName(ChatSessionState::Suspended),
    QStringLiteral("Suspended"));
  QCOMPARE(chatSessionStateLabel(ChatSessionState::LoggedOut, 0),
    QStringLiteral("Требуется вход"));
  QCOMPARE(chatSessionStateLabel(ChatSessionState::Connecting, 0),
    QStringLiteral("Подключение…"));
  QCOMPARE(chatSessionStateLabel(ChatSessionState::Synchronizing, 0),
    QStringLiteral("Синхронизация истории…"));
  QCOMPARE(chatSessionStateLabel(ChatSessionState::Online, 3),
    QStringLiteral("В сети"));
  QCOMPARE(chatSessionStateLabel(ChatSessionState::Offline, 2),
    QStringLiteral("Offline — исходящие сохранены локально (2)"));
  QVERIFY(chatSessionStateLabel(ChatSessionState::Offline, 0).contains(
    QStringLiteral("Offline")));
  QVERIFY(chatSessionStateLabel(ChatSessionState::Suspended, 0).contains(
    QStringLiteral("фоне")));

  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session([](const ChatClientIdentity&, const ChatClientConfig&) {
    return std::unique_ptr<IChatNetworkGateway>(
      std::make_unique<FakeChatGateway>(makeFakeServerSession(91)));
  }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.storeDir = tempPath(QStringLiteral("store-clamp"));
  cfg.pageLimit = 99999;
  session.configure(cfg);
  QCOMPARE(session.config().pageLimit, ChatSyncMessages::kMaxSyncPageLimit);
  cfg.pageLimit = 0;
  session.configure(cfg);
  QCOMPARE(session.config().pageLimit, 1);
  QCOMPARE(session.statusText(), QStringLiteral("Требуется вход"));
}

void TestChatClient::offlineOutboxPersistsAcrossSessionKillAndSendsInFifoOrderOnAck() {
  const QString serverDir = tempPath(QStringLiteral("srv-outbox"));
  RoomSpec openSpec;
  openSpec.id = QString::fromLatin1(kRoomOpen);
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});

  auto opts = baseServerOptions(serverDir, 0, true);
  opts.configFile = cfgPath;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  const ChatClientIdentity userA = makeIdentity(11, QStringLiteral("Алиса"));
  const QString storeDir = tempPath(QStringLiteral("client-store"));

  QStringList originalIds;
  {
    ChatClientSession sessionA({}, ChatClientSession::defaultStoreFactory());
    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("127.0.0.1");
    cfg.serverPort = port;
    cfg.storeDir = storeDir;
    cfg.tlsOptions = plainTcpClientTls();
    sessionA.configure(cfg);
    QVERIFY2(sessionA.setIdentity(userA, &error), qPrintable(error));
    QCOMPARE(sessionA.state(), ChatSessionState::Offline);

    QVERIFY(sessionA.openRoom(QString::fromLatin1(kRoomOpen)));
    QCOMPARE(sessionA.activeServiceId(), QString::fromLatin1(kRoomOpen));
    QCOMPARE(sessionA.state(), ChatSessionState::Offline);

    QVERIFY2(sessionA.sendText(QStringLiteral("first"), &error), qPrintable(error));
    QVERIFY2(sessionA.sendText(QStringLiteral("second"), &error), qPrintable(error));
    QVERIFY2(sessionA.sendText(QStringLiteral("third"), &error), qPrintable(error));
    QCOMPARE(sessionA.pendingOutboxCount(), 3);
    QCOMPARE(sessionA.statusText(),
      QStringLiteral("Offline — исходящие сохранены локально (3)"));

    const auto disp = sessionA.displayMessages(QString::fromLatin1(kRoomOpen));
    QCOMPARE(disp.size(), 3);
    for (int i = 0; i < disp.size(); ++i) {
      QVERIFY(disp.at(i).pending);
      QVERIFY(!disp.at(i).failed);
      originalIds.append(disp.at(i).message.id);
    }
    QCOMPARE(QSet<QString>(originalIds.begin(), originalIds.end()).size(), 3);
    // Завершаем сессию без logout(): имитация убийства процесса.
  }

  {
    ChatClientSession sessionB({}, ChatClientSession::defaultStoreFactory());
    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("127.0.0.1");
    cfg.serverPort = port;
    cfg.storeDir = storeDir;
    cfg.initialServiceId = QString::fromLatin1(kRoomOpen);
    cfg.tlsOptions = plainTcpClientTls();
    cfg.reconnectJitterRatio = 0.0;
    sessionB.configure(cfg);
    QVERIFY2(sessionB.setIdentity(userA, &error), qPrintable(error));
    QCOMPARE(sessionB.pendingOutboxCount(), 3);
    QCOMPARE(sessionB.activeServiceId(), QString::fromLatin1(kRoomOpen));

    QVector<ChatOutboxItem> items;
    QVERIFY(sessionB.store()->listOutbox(QString::fromLatin1(kRoomOpen), &items,
      &error));
    QCOMPARE(items.size(), 3);
    QCOMPARE(items.at(0).text, QStringLiteral("first"));
    QCOMPARE(items.at(1).text, QStringLiteral("second"));
    QCOMPARE(items.at(2).text, QStringLiteral("third"));
    for (int i = 0; i < 3; ++i) QCOMPARE(items.at(i).messageId, originalIds.at(i));

    QVERIFY2(sessionB.connectToServer(&error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(sessionB.state(), ChatSessionState::Online, 20000);
    QTRY_COMPARE_WITH_TIMEOUT(sessionB.pendingOutboxCount(), 0, 20000);

    QVector<ChatMessage> history;
    QVERIFY(sessionB.store()->loadHistory(QString::fromLatin1(kRoomOpen), 0,
      &history, &error));
    QCOMPARE(history.size(), 3);
    const QStringList expectedTexts{QStringLiteral("first"),
      QStringLiteral("second"), QStringLiteral("third")};
    for (int i = 0; i < 3; ++i) {
      QCOMPARE(history.at(i).text, expectedTexts.at(i));
      QCOMPARE(history.at(i).id, originalIds.at(i));
      QCOMPARE(history.at(i).serverSeq, static_cast<qint64>(i + 1));
    }
    const auto disp = sessionB.displayMessages(QString::fromLatin1(kRoomOpen));
    QCOMPARE(disp.size(), 3);
    for (const auto& d : disp) QVERIFY(!d.pending);
    sessionB.logout();
    QCOMPARE(sessionB.state(), ChatSessionState::LoggedOut);
    QVERIFY(!sessionB.isStoreOpen());
  }

  server->stop();
  server.reset();
  SqlCipherRoomStore verifyStore;
  QVERIFY2(verifyStore.open(QDir(serverDir).filePath(QStringLiteral("room.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));
  ChatSyncStorePage page;
  QVERIFY(verifyStore.loadChatPage(QString::fromLatin1(kRoomOpen), 0, 100, &page,
    &error));
  QCOMPARE(page.messages.size(), 3);
  QCOMPARE(page.messages.at(0).text, QStringLiteral("first"));
  QCOMPARE(page.messages.at(1).text, QStringLiteral("second"));
  QCOMPARE(page.messages.at(2).text, QStringLiteral("third"));
  for (const auto& m : page.messages) {
    QCOMPARE(m.author, subjectOf(userA));
  }
  verifyStore.close();
}

void TestChatClient::multiPageCatchUpBeyond1000MessagesExactlyOnceOverTcp() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-big"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});
  QVERIFY(QDir().mkpath(serverDir));

  const QVector<ChatMessage> seeded = makeSeqMessages(QStringLiteral("seed-"),
    room, 1, 1250);
  QVERIFY2(seedServerChat(serverDir, openSpec, seeded), "seed failed");

  auto opts = baseServerOptions(serverDir, 0, true);
  opts.configFile = cfgPath;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  const ChatClientIdentity userA = makeIdentity(12, QStringLiteral("Reader"));

  for (const int pageLimit : {200, 500}) {
    auto stats = std::make_shared<GatewayWireStats>();
    ChatClientSession::GatewayFactory gwFactory =
      [stats](const ChatClientIdentity& id, const ChatClientConfig& cfg) {
        return std::unique_ptr<IChatNetworkGateway>(
          std::make_unique<CountingGateway>(id, cfg, stats));
      };
    ChatClientSession session(gwFactory, ChatClientSession::defaultStoreFactory());
    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("127.0.0.1");
    cfg.serverPort = port;
    cfg.storeDir = tempPath(QStringLiteral("store-big-%1").arg(pageLimit));
    cfg.initialServiceId = room;
    cfg.pageLimit = pageLimit;
    cfg.reconnectJitterRatio = 0.0;
    cfg.tlsOptions = plainTcpClientTls();
    session.configure(cfg);
    QVERIFY2(session.setIdentity(userA, &error), qPrintable(error));
    QVERIFY2(session.connectToServer(&error), qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 30000);

    const int expectedPages = pageLimit == 200 ? 7 : 3;
    QVERIFY(stats->syncPagesReceived >= expectedPages);

    QVector<ChatMessage> history;
    QVERIFY(session.store()->loadHistory(room, 0, &history, &error));
    QCOMPARE(history.size(), 1250);
    QSet<QString> ids;
    for (int i = 0; i < 1250; ++i) {
      ids.insert(history.at(i).id);
      QCOMPARE(history.at(i).serverSeq, static_cast<qint64>(i + 1));
    }
    QCOMPARE(ids.size(), 1250);
    QVERIFY(session.store()->containsMessage(room, QStringLiteral("seed-1")));
    QVERIFY(session.store()->containsMessage(room, QStringLiteral("seed-1250")));

    const QString serverHex = session.serverPeerIdHex();
    QCOMPARE(serverHex, QString::fromLatin1(server->localPeerIdHex()));
    qint64 cursor = -1;
    QVERIFY(session.store()->loadCursor(cursorFor(userA, serverHex, room),
      &cursor, &error));
    QCOMPARE(cursor, 1250);

    // Повторная синхронизация с ненулевым курсором не создаёт дублей.
    QVERIFY(session.reconnect(&error));
    QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 30000);
    QVERIFY(!stats->syncAfterSeqs.isEmpty());
    QCOMPARE(stats->syncAfterSeqs.last(), 1250);
    QVector<ChatMessage> afterRe;
    QVERIFY(session.store()->loadHistory(room, 0, &afterRe, &error));
    QCOMPARE(afterRe.size(), 1250);
    session.logout();
  }
}

void TestChatClient::duplicatePageAndDuplicateLiveChatMessageNoDuplicates() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(13, QStringLiteral("DupUser"));
  const PeerSessionInfo serverPeer = makeFakeServerSession(93);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&gw, serverPeer](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverPeer);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.pageLimit = 2;
  cfg.storeDir = tempPath(QStringLiteral("store-dup"));
  session.configure(cfg);
  QString error;
  QVERIFY2(session.setIdentity(user, &error), qPrintable(error));

  QVERIFY(session.connectToServer());
  gw->simulatePeerConnected();
  QCOMPARE(session.state(), ChatSessionState::Synchronizing);
  QCOMPARE(gw->chatJoinCount, 1);
  gw->simulateMessage(joinedBytes(room, true, 4, 1));
  QCOMPARE(gw->syncAfterSeqs.last(), 0);

  // Живые сообщения (seq 5, дважды) приходят во время Synchronizing и идут в буфер.
  const ChatMessage live5 = makeChat(QStringLiteral("m5"), room, 5,
    QStringLiteral("live five"));
  gw->simulateMessage(ChatMessages::encode(live5));
  gw->simulateMessage(ChatMessages::encode(live5));

  QVector<ChatMessage> page1{makeChat(QStringLiteral("m1"), room, 1, QStringLiteral("one")),
    makeChat(QStringLiteral("m2"), room, 2, QStringLiteral("two"))};
  QVector<ChatMessage> page2{makeChat(QStringLiteral("m3"), room, 3, QStringLiteral("three")),
    makeChat(QStringLiteral("m4"), room, 4, QStringLiteral("four"))};

  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page1, 2, true, 1));
  QCOMPARE(gw->syncAfterSeqs.last(), 2);
  const int reqBeforeDup = gw->syncRequestCount;
  // Повторная доставка той же страницы 1: дубль игнорируется, курсор не двигается.
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page1, 2, true, 1));
  QCOMPARE(gw->syncRequestCount, reqBeforeDup);
  QCOMPARE(session.state(), ChatSessionState::Synchronizing);

  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page2, 4, false, 1));
  QCOMPARE(session.state(), ChatSessionState::Online);

  QVector<ChatMessage> stored;
  QVERIFY(session.store()->loadHistory(room, 0, &stored, &error));
  QCOMPARE(stored.size(), 5);
  QSet<QString> ids;
  for (const auto& m : stored) ids.insert(m.id);
  QCOMPARE(ids.size(), 5);
  qint64 cursor = -1;
  const QString serverHex = fakeServerHex(serverPeer);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 5);
  QVERIFY(session.store()->loadHistory(room, 0, &stored, &error));
  QCOMPARE(stored.size(), 5);
  ids.clear();
  for (const auto& m : stored) ids.insert(m.id);
  QCOMPARE(ids.size(), 5);

  // Повторные живые chat-message в Online не плодят строки.
  gw->simulateMessage(ChatMessages::encode(live5));
  const ChatMessage live6 = makeChat(QStringLiteral("m6"), room, 6,
    QStringLiteral("six"));
  gw->simulateMessage(ChatMessages::encode(live6));
  gw->simulateMessage(ChatMessages::encode(live6));

  QVERIFY(session.store()->loadHistory(room, 0, &stored, &error));
  QCOMPARE(stored.size(), 6);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 6);
  QCOMPARE(session.displayMessages(room).size(), 6);
}

void TestChatClient::lostAckRetrySameMessageIdSingleRowAndSameServerSeq() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(14, QStringLiteral("AckUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(94);
  const PeerId clientPeer = Identity::peerId(user.keys.signPublicKey).toLatin1();

  SqlCipherRoomStore roomStore;
  QString error;
  QVERIFY2(roomStore.open(tempPath(QStringLiteral("core-room.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));

  CollabRoomCoreConfig coreCfg;
  coreCfg.serverPeerIdHex = fakeServerHex(serverSession);
  coreCfg.serverName = QStringLiteral("CoreTest");

  QVector<ChatSyncMessages::ChatAck> droppedAcks;
  QVector<qint64> allAckServerSeqs;
  bool dropAcks = false;
  FakeChatGateway* gw = nullptr;

  CollabRoomCallbacks cb;
  cb.sendToPeer = [&](const PeerId& to, ChannelId channel,
      const QByteArray& payload) {
    if (to != clientPeer) return;
    const auto env = CollabMessages::decode(payload);
    if (!env) return;
    if (env->type == QLatin1String("chat-ack")) {
      ChatSyncMessages::ChatAck ack;
      if (ChatSyncMessages::decodeChatAck(env->body, &ack, nullptr)) {
        allAckServerSeqs.append(ack.serverSeq);
        if (dropAcks) {
          droppedAcks.append(ack);
          return; // ACK теряется ПОСЛЕ коммита сервера в room.db
        }
      }
    }
    QPointer<FakeChatGateway> guard = gw;
    if (guard) {
      QMetaObject::invokeMethod(guard.data(),
        [guard, channel, payload]() {
          if (guard) guard->simulateMessage(payload, channel);
        }, Qt::QueuedConnection);
    }
  };
  cb.isPeerConnected = [](const PeerId&) { return true; };
  cb.userHashForPeer = [&](const PeerId&) { return user.keys.userHash; };
  cb.subjectForPeer = [&](const PeerId&) { return subjectOf(user); };

  CollabRoomCore core(coreCfg, &roomStore, cb);
  QVERIFY2(core.initialize(&error), qPrintable(error));
  ServiceDescriptor desc;
  desc.id = room;
  desc.name = QStringLiteral("AckRoom");
  desc.enabled = true;
  desc.owner = QStringLiteral("user:room-owner");
  desc.authority.owner = desc.owner;
  desc.trustMode = ServiceTrustMode::Open;
  desc.document.id = room + QStringLiteral("-chat");
  desc.document.documentClass = QStringLiteral("collab-chat");
  desc.document.title = QStringLiteral("AckRoom");
  QVERIFY2(core.addOrUpdateService(desc, chatPolicy({
    allowRule(QStringLiteral("all"), QStringLiteral("chat.read")),
    allowRule(QStringLiteral("all"), QStringLiteral("chat.send")),
  }), {}, &error), qPrintable(error));

  {
    auto sched = std::make_shared<FakeChatScheduler>();
    ChatClientSession session(
      [&](const ChatClientIdentity&, const ChatClientConfig&) {
        auto p = std::make_unique<FakeChatGateway>(serverSession);
        gw = p.get();
        p->onSendPayload = [&, corePtr = &core](ChannelId ch,
            const QByteArray& payload) {
          QPointer<FakeChatGateway> guard = gw;
          if (guard) {
            QMetaObject::invokeMethod(guard.data(),
              [corePtr, ch, payload, clientPeer]() {
                corePtr->handleMessage(clientPeer, ch, payload);
              }, Qt::QueuedConnection);
          }
        };
        return std::unique_ptr<IChatNetworkGateway>(std::move(p));
      }, ChatClientSession::defaultStoreFactory(), sched);

    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("fake.test");
    cfg.serverPort = 4242;
    cfg.initialServiceId = room;
    cfg.storeDir = tempPath(QStringLiteral("client-ack-store"));
    cfg.pageLimit = 50;
    cfg.reconnectBaseDelayMs = 1000;
    cfg.reconnectMaxDelayMs = 1000;
    cfg.reconnectJitterRatio = 0.0;
    session.configure(cfg);
    QVERIFY2(session.setIdentity(user, &error), qPrintable(error));

    PeerSessionInfo clientSession;
    clientSession.id = clientPeer;
    clientSession.displayName = user.displayName;
    clientSession.identity = Identity::createCard(user.keys, user.displayName);

    QVERIFY(session.connectToServer(&error));
    core.onPeerConnected(clientSession);
    gw->simulatePeerConnected();
    QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 5000);
    QVERIFY(gw->chatJoinCount >= 1);

    dropAcks = true;
    QVERIFY2(session.sendText(QStringLiteral("msg-need-ack"), &error),
      qPrintable(error));
    QCOMPARE(session.pendingOutboxCount(), 1);

    QTRY_COMPARE_WITH_TIMEOUT(droppedAcks.size(), 1, 5000);
    QTest::qWait(80);
    QCOMPARE(session.pendingOutboxCount(), 1);

    QVector<ChatOutboxItem> pendingItems;
    QVERIFY(session.store()->listOutbox(room, &pendingItems, &error));
    QCOMPARE(pendingItems.size(), 1);
    const QString immutableId = pendingItems.first().messageId;
    QCOMPARE(droppedAcks.first().messageId, immutableId);
    const qint64 firstSeq = droppedAcks.first().serverSeq;
    QVERIFY(firstSeq > 0);

    ChatSyncStorePage serverPage;
    QVERIFY(roomStore.loadChatPage(room, 0, 100, &serverPage, &error));
    QCOMPARE(serverPage.messages.size(), 1);
    QCOMPARE(serverPage.messages.first().id, immutableId);
    QCOMPARE(serverPage.messages.first().serverSeq, firstSeq);

    QVector<ChatMessage> localHist;
    QVERIFY(session.store()->loadHistory(room, 0, &localHist, &error));
    QCOMPARE(localHist.size(), 1);
    // UI-лента показывает одно сообщение (подтверждённое + outbox без дубля).
    QCOMPARE(session.displayMessages(room).size(), 1);

    // Переподключение и повторная отправка из outbox с тем же messageId.
    dropAcks = false;
    core.onPeerDisconnected(clientPeer);
    gw->simulateDisconnected();
    QCOMPARE(session.state(), ChatSessionState::Offline);
    sched->advanceBy(1000);
    QCOMPARE(session.state(), ChatSessionState::Connecting);
    QCOMPARE(gw->connectCalls, 2);

    core.onPeerConnected(clientSession);
    gw->simulatePeerConnected();
    QTRY_COMPARE_WITH_TIMEOUT(session.pendingOutboxCount(), 0, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 5000);

    QVERIFY(roomStore.loadChatPage(room, 0, 100, &serverPage, &error));
    QCOMPARE(serverPage.messages.size(), 1);
    QCOMPARE(serverPage.messages.first().serverSeq, firstSeq);
    QVERIFY(session.store()->loadHistory(room, 0, &localHist, &error));
    QCOMPARE(localHist.size(), 1);

    QVERIFY(allAckServerSeqs.size() >= 2);
    QCOMPARE(allAckServerSeqs.last(), firstSeq);
    QCOMPARE(gw->sentChatIds.count(immutableId), 2);
    session.logout();
  }
  roomStore.close();
}

void TestChatClient::storeWriteFailureDoesNotAdvanceCursorAndLaterRecovers() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(15, QStringLiteral("StoreUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(95);
  const QString serverHex = fakeServerHex(serverSession);

  FaultyStore* faulty = nullptr;
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    },
    [&faulty]() -> std::unique_ptr<IChatClientStore> {
      auto p = std::make_unique<FaultyStore>();
      faulty = p.get();
      return std::unique_ptr<IChatClientStore>(std::move(p));
    }, sched);

  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-fail"));
  cfg.pageLimit = 2;
  cfg.reconnectBaseDelayMs = 1000;
  cfg.reconnectMaxDelayMs = 1000;
  cfg.reconnectJitterRatio = 0.0;
  session.configure(cfg);
  QString error;
  QVERIFY2(session.setIdentity(user, &error), qPrintable(error));
  QVERIFY(faulty != nullptr);

  QVERIFY(session.connectToServer());
  gw->simulatePeerConnected();
  gw->simulateMessage(joinedBytes(room, true, 6, 1));
  const QVector<ChatMessage> page1{
    makeChat(QStringLiteral("m1"), room, 1, QStringLiteral("one")),
    makeChat(QStringLiteral("m2"), room, 2, QStringLiteral("two"))};
  const QVector<ChatMessage> page2{
    makeChat(QStringLiteral("m3"), room, 3, QStringLiteral("three")),
    makeChat(QStringLiteral("m4"), room, 4, QStringLiteral("four"))};
  const QVector<ChatMessage> page3{
    makeChat(QStringLiteral("m5"), room, 5, QStringLiteral("five")),
    makeChat(QStringLiteral("m6"), room, 6, QStringLiteral("six"))};

  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page1, 2, true, 1));
  QCOMPARE(session.state(), ChatSessionState::Synchronizing);
  qint64 cursor = -1;
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 2);
  QCOMPARE(gw->syncAfterSeqs.last(), 2);

  faulty->failPageWrites = true;
  QSignalSpy errorSpy(&session, &ChatClientSession::errorOccurred);
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page2, 4, true, 1));
  QCOMPARE(faulty->failedPageWrites, 1);
  QVERIFY(!errorSpy.isEmpty());
  QCOMPARE(session.state(), ChatSessionState::Offline);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 2); // Курсор НЕ продвинулся на упавшей странице
  QVERIFY(!session.store()->containsMessage(room, QStringLiteral("m3")));
  QVERIFY(!session.store()->containsMessage(room, QStringLiteral("m4")));
  QVERIFY(session.store()->containsMessage(room, QStringLiteral("m1")));

  // Фоновый backoff через fake scheduler поднимает новую попытку.
  faulty->failPageWrites = false;
  const int connectsBefore = gw->connectCalls;
  sched->advanceBy(1000);
  QCOMPARE(gw->connectCalls, connectsBefore + 1);
  QCOMPARE(session.state(), ChatSessionState::Connecting);
  gw->simulatePeerConnected();
  QCOMPARE(gw->chatJoinCount, 2);
  gw->simulateMessage(joinedBytes(room, true, 6, 1));
  // После reconnect сервер снова отдаёт страницу начиная с курсора 2.
  QCOMPARE(gw->syncAfterSeqs.last(), 2);

  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page2, 4, true, 1));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page3, 6, false, 1));
  QCOMPARE(session.state(), ChatSessionState::Online);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 6);
  QVector<ChatMessage> all;
  QVERIFY(session.store()->loadHistory(room, 0, &all, &error));
  QCOMPARE(all.size(), 6);
  for (int i = 0; i < 6; ++i) {
    QCOMPARE(all.at(i).id, QStringLiteral("m%1").arg(i + 1));
  }
}

void TestChatClient::liveMessagesDuringMultiPageSyncBufferedAndMergedWithoutLossOrDuplicates() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(16, QStringLiteral("LiveUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(96);
  const QString serverHex = fakeServerHex(serverSession);

  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-live-merge"));
  cfg.pageLimit = 100;
  session.configure(cfg);
  QString error;
  QVERIFY2(session.setIdentity(user, &error), qPrintable(error));

  const QVector<ChatMessage> allBase = makeSeqMessages(QStringLiteral("m"), room, 1, 600);
  auto slice = [&](int fromSeq, int toSeq) {
    return makeSeqMessages(QStringLiteral("m"), room, fromSeq, toSeq);
  };

  const ChatMessage live601 = makeChat(QStringLiteral("live-601"), room, 601, QStringLiteral("l601"));
  const ChatMessage live602 = makeChat(QStringLiteral("live-602"), room, 602, QStringLiteral("l602"));
  const ChatMessage live603 = makeChat(QStringLiteral("live-603"), room, 603, QStringLiteral("l603"));
  const ChatMessage live606 = makeChat(QStringLiteral("live-606"), room, 606, QStringLiteral("l606"));

  QVERIFY(session.connectToServer());
  gw->simulatePeerConnected();
  // Живое сообщение до chat-joined — тоже в буфере, не теряется.
  gw->simulateMessage(ChatMessages::encode(live601));
  gw->simulateMessage(joinedBytes(room, true, 603, 1));
  QCOMPARE(gw->syncAfterSeqs.last(), 0);

  gw->simulateMessage(ChatMessages::encode(live601));
  gw->simulateMessage(ChatMessages::encode(live602));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(1, 100), 100, true, 1));
  qint64 cursor = -1;
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 100); // курсор двигается только по страницам, не по live 601/602
  QVERIFY(!session.store()->containsMessage(room, QStringLiteral("live-601")));
  QCOMPARE(session.state(), ChatSessionState::Synchronizing);

  gw->simulateMessage(ChatMessages::encode(live603));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(101, 200), 200, true, 1));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(201, 300), 300, true, 1));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(301, 400), 400, true, 1));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(401, 500), 500, true, 1));

  // Live 606 приходит с дырой 604..605 перед финальной страницей.
  gw->simulateMessage(ChatMessages::encode(live606));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, slice(501, 600), 600, false, 1));

  // После слияния непрерывный префикс = 603; 606 ждёт догонки дыры с сервера.
  QCOMPARE(session.state(), ChatSessionState::Synchronizing);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 603);
  QVERIFY(session.store()->containsMessage(room, QStringLiteral("live-601")));
  QVERIFY(session.store()->containsMessage(room, QStringLiteral("live-606")));
  QCOMPARE(gw->syncAfterSeqs.last(), 603);

  // На сервере доехали недостающие 604 и 605 — catch-up страница закрывает дыру.
  QVector<ChatMessage> catchUp = slice(604, 605);
  catchUp.append(live606);
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, catchUp, 606, false, 1));
  QCOMPARE(session.state(), ChatSessionState::Online);

  QVector<ChatMessage> stored;
  QVERIFY(session.store()->loadHistory(room, 0, &stored, &error));
  QCOMPARE(stored.size(), 606);
  QSet<QString> ids;
  for (int i = 0; i < 606; ++i) {
    QCOMPARE(stored.at(i).serverSeq, static_cast<qint64>(i + 1));
    ids.insert(stored.at(i).id);
  }
  QCOMPARE(ids.size(), 606);
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 606);
}

void TestChatClient::serverRestartKeepsServerSeqAndClientCatchesUpFromOldCursorOverTcp() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-restart"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});
  QVERIFY(QDir().mkpath(serverDir));
  QVERIFY2(seedServerChat(serverDir, openSpec,
    makeSeqMessages(QStringLiteral("srv-"), room, 1, 20)), "seed failed");

  CollabRoomServer::Options o1 = baseServerOptions(serverDir, 0, true);
  o1.configFile = cfgPath;
  auto server1 = std::make_unique<CollabRoomServer>(o1);
  QString error;
  QVERIFY2(server1->start(&error), qPrintable(error));
  const quint16 port = server1->localPort();
  const QByteArray serverPeerBytes = server1->localPeerIdHex();

  const ChatClientIdentity userA = makeIdentity(17, QStringLiteral("Resumer"));
  const ChatClientIdentity legacyUser = makeIdentity(18, QStringLiteral("LegacySender"));
  auto stats = std::make_shared<GatewayWireStats>();

  ChatClientSession::GatewayFactory gwFactory =
    [stats](const ChatClientIdentity& id, const ChatClientConfig& cfg) {
      return std::unique_ptr<IChatNetworkGateway>(
        std::make_unique<CountingGateway>(id, cfg, stats));
    };
  ChatClientSession session(gwFactory, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.serverHost = QStringLiteral("127.0.0.1");
  cfg.serverPort = port;
  cfg.storeDir = tempPath(QStringLiteral("client-restart-store"));
  cfg.initialServiceId = room;
  cfg.pageLimit = 200;
  cfg.reconnectBaseDelayMs = 500;
  cfg.reconnectMaxDelayMs = 1000;
  cfg.reconnectJitterRatio = 0.0;
  cfg.tlsOptions = plainTcpClientTls();
  session.configure(cfg);
  QVERIFY2(session.setIdentity(userA, &error), qPrintable(error));
  QVERIFY(session.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 20000);

  QVector<ChatMessage> initial;
  QVERIFY(session.store()->loadHistory(room, 0, &initial, &error));
  QCOMPARE(initial.size(), 20);
  qint64 cursor = -1;
  QVERIFY(session.store()->loadCursor(cursorFor(userA, session.serverPeerIdHex(), room),
    &cursor, &error));
  QCOMPARE(cursor, 20);
  QCOMPARE(session.serverPeerIdHex(), QString::fromLatin1(serverPeerBytes));

  session.suspend();
  QCOMPARE(session.state(), ChatSessionState::Suspended);
  server1->stop();
  server1.reset();

  CollabRoomServer::Options o2 = baseServerOptions(serverDir, port, true);
  o2.configFile = cfgPath;
  auto server2 = std::make_unique<CollabRoomServer>(o2);
  QVERIFY2(server2->start(&error), qPrintable(error));
  QCOMPARE(server2->localPeerIdHex(), serverPeerBytes); // Тот же server.seed → тот же serverPeerId

  {
    LegacyTcpClient legacy(legacyUser, plainTcpClientTls(), QString());
    QVERIFY(legacy.connectToServer(QStringLiteral("127.0.0.1"), port, &error));
    QTRY_VERIFY_WITH_TIMEOUT(!legacy.serverPeer.isEmpty(), 10000);

    // Старый протокол sync-request на канале 1 получает историю после рестарта.
    legacy.sendRaw(1, CollabMessages::encodeSyncRequest(room,
      room + QStringLiteral("-chat"), 0));
    QTRY_VERIFY_WITH_TIMEOUT([&]() {
      int n = 0;
      for (const auto& m : legacy.chatMessages) if (m.sync) ++n;
      return n >= 20;
    }(), 10000);

    for (int i = 1; i <= 15; ++i) {
      ChatMessage m = makeChat(QStringLiteral("leg-%1").arg(20 + i), room, 0,
        QStringLiteral("after-restart-%1").arg(i), subjectOf(legacyUser));
      m.timestampMs = kBaseTs + 10000 + i;
      QVERIFY(legacy.sendRaw(0, ChatMessages::encode(m)));
    }
    QTRY_VERIFY_WITH_TIMEOUT([&]() {
      QSet<int> seen;
      for (const auto& m : legacy.chatMessages) {
        if (!m.sync && m.text.startsWith(QLatin1String("after-restart-"))) {
          seen.insert(m.text.section(QLatin1Char('-'), 2).toInt());
        }
      }
      return seen.size() == 15;
    }(), 10000);
    legacy.stop();
  }

  const int syncRequestsBeforeResume = stats->syncAfterSeqs.size();
  session.resume();
  // Первая попытка соединения началась немедленно внутри resume(), без ожидания backoff.
  QCOMPARE(session.state(), ChatSessionState::Connecting);
  QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 20000);

  QVERIFY(stats->syncAfterSeqs.size() > syncRequestsBeforeResume);
  QCOMPARE(stats->syncAfterSeqs.at(syncRequestsBeforeResume), 20); // догон с курсора 20

  QVector<ChatMessage> history;
  QVERIFY(session.store()->loadHistory(room, 0, &history, &error));
  QCOMPARE(history.size(), 35);
  QSet<QString> ids;
  for (int i = 0; i < 35; ++i) {
    QCOMPARE(history.at(i).serverSeq, static_cast<qint64>(i + 1));
    ids.insert(history.at(i).id);
  }
  QCOMPARE(ids.size(), 35);
  for (int i = 1; i <= 15; ++i) {
    QCOMPARE(history.at(20 + i - 1).text,
      QStringLiteral("after-restart-%1").arg(i));
  }
  QCOMPARE(session.serverPeerIdHex(), QString::fromLatin1(serverPeerBytes));
  QVERIFY(session.store()->loadCursor(cursorFor(userA, session.serverPeerIdHex(), room),
    &cursor, &error));
  QCOMPARE(cursor, 35);
  session.logout();
}

void TestChatClient::twoAccountsAndTwoServersDoNotShareCursor() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const PeerSessionInfo s1Session = makeFakeServerSession(51);
  const PeerSessionInfo s2Session = makeFakeServerSession(52);
  const QString s1Hex = fakeServerHex(s1Session);
  const QString s2Hex = fakeServerHex(s2Session);
  QVERIFY(s1Hex != s2Hex);

  const ChatClientIdentity user1 = makeIdentity(21, QStringLiteral("UserOne"));
  const ChatClientIdentity user2 = makeIdentity(22, QStringLiteral("UserTwo"));
  const QString sharedStoreDir = tempPath(QStringLiteral("shared-stores"));

  // Фабрики создают fake-шлюзы; для A храним список текущих инстансов.
  QVector<FakeChatGateway*> aGateways;
  ChatClientSession sessionA(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(s1Session);
      aGateways.append(p.get());
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfgA;
  cfgA.serverHost = QStringLiteral("host-s1");
  cfgA.serverPort = 1111;
  cfgA.storeDir = sharedStoreDir;
  cfgA.initialServiceId = room;
  cfgA.pageLimit = 50;
  sessionA.configure(cfgA);
  QString error;
  QVERIFY(sessionA.setIdentity(user1, &error));

  FakeChatGateway* bGw = nullptr;
  ChatClientSession sessionB(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(s1Session);
      bGw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfgB = cfgA;
  cfgB.storeDir = sharedStoreDir;
  sessionB.configure(cfgB);
  QVERIFY(sessionB.setIdentity(user2, &error));

  auto syncOnePage = [](ChatClientSession& s, FakeChatGateway* gw,
      const QVector<ChatMessage>& page, qint64 expectedAfterSeq) {
    QCOMPARE(s.state(), ChatSessionState::Synchronizing);
    QCOMPARE(gw->syncAfterSeqs.last(), expectedAfterSeq);
    const qint64 nextCursor = page.isEmpty() ? expectedAfterSeq : page.last().serverSeq;
    gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(
      page.isEmpty() ? s.activeServiceId() : page.first().serviceId, page,
      nextCursor, false, 0));
    QCOMPARE(s.state(), ChatSessionState::Online);
  };

  // 1. U1 на сервере S1: догон с 0 до 10.
  QVERIFY(sessionA.connectToServer());
  aGateways.last()->simulatePeerConnected();
  aGateways.last()->simulateMessage(joinedBytes(room, true, 10, 1));
  syncOnePage(sessionA, aGateways.last(), makeSeqMessages(QStringLiteral("s1-"), room, 1, 10), 0);

  // В той же SQL-БД курсор другого пользователя отсутствует (0), у U1 — 10.
  qint64 c1 = -1, cOther = -1;
  QVERIFY(sessionA.store()->loadCursor(cursorFor(user1, s1Hex, room), &c1));
  QVERIFY(sessionA.store()->loadCursor(cursorFor(user2, s1Hex, room), &cOther));
  QCOMPARE(c1, 10);
  QCOMPARE(cOther, 0);

  // 2. U2 подключается к S1: его первый sync-request идёт с afterSeq = 0.
  QVERIFY(sessionB.connectToServer());
  bGw->simulatePeerConnected();
  bGw->simulateMessage(joinedBytes(room, true, 10, 1));
  syncOnePage(sessionB, bGw, makeSeqMessages(QStringLiteral("s1-"), room, 1, 10), 0);
  QVERIFY(sessionB.store()->loadCursor(cursorFor(user2, s1Hex, room), &cOther));
  QCOMPARE(cOther, 10);

  // 3. Тот же U1 переключается на сервер S2 (другой serverPeerId) — курсор S1 = 10
  //    НЕ применяется к S2, запрос идёт с 0 и получает собственные 2 сообщения S2.
  ChatClientConfig cfgToS2 = cfgA;
  cfgToS2.serverHost = QStringLiteral("host-s2");
  cfgToS2.serverPort = 2222;
  sessionA.configure(cfgToS2);
  const int gatewayCountBefore = aGateways.size();
  QVERIFY(sessionA.reconnect(&error));
  QCOMPARE(aGateways.size(), gatewayCountBefore + 1); // пересоздан под новые настройки
  FakeChatGateway* gwS2 = aGateways.last();
  gwS2->serverSession = s2Session;
  gwS2->simulatePeerConnected();
  gwS2->simulateMessage(joinedBytes(room, true, 2, 1));
  syncOnePage(sessionA, gwS2, makeSeqMessages(QStringLiteral("s2-"), room, 1, 2), 0);

  QVERIFY(sessionA.store()->loadCursor(cursorFor(user1, s1Hex, room), &c1));
  QCOMPARE(c1, 10);
  qint64 c2 = -1;
  QVERIFY(sessionA.store()->loadCursor(cursorFor(user1, s2Hex, room), &c2));
  QCOMPARE(c2, 2);

  // 4. Возврат на S1: продолжение с собственного курсора S1 (10), а не S2 (2).
  sessionA.configure(cfgA);
  QVERIFY(sessionA.reconnect(&error));
  FakeChatGateway* gwBackS1 = aGateways.last();
  gwBackS1->serverSession = s1Session;
  gwBackS1->simulatePeerConnected();
  gwBackS1->simulateMessage(joinedBytes(room, true, 10, 1));
  QCOMPARE(gwBackS1->syncAfterSeqs.last(), 10);

  // Обе истории с разными messageId лежат в локальной базе без взаимного затирания.
  QVector<ChatMessage> h1;
  QVERIFY(sessionA.store()->loadHistory(room, 0, &h1));
  QVERIFY(h1.size() >= 12);
}

void TestChatClient::unauthorizedOrCanViewDeniedPeerCannotJoinOrSync() {
  const ChatClientIdentity userA = makeIdentity(31, QStringLiteral("AllowedA"));
  const ChatClientIdentity userB = makeIdentity(32, QStringLiteral("DeniedB"));

  RoomSpec openSpec;
  openSpec.id = QString::fromLatin1(kRoomOpen);
  openSpec.trustMode = QStringLiteral("open");
  openSpec.rules = {allowRule(QStringLiteral("all"), QStringLiteral("chat.read")),
    allowRule(QStringLiteral("all"), QStringLiteral("chat.send"))};

  RoomSpec privateSpec;
  privateSpec.id = QString::fromLatin1(kRoomPrivate);
  privateSpec.title = QStringLiteral("Приватный чат");
  privateSpec.trustMode = QStringLiteral("guest-room");
  privateSpec.roles.insert(subjectOf(userA), QStringLiteral("member"));
  privateSpec.rules = openSpec.rules;

  RoomSpec denyViewSpec;
  denyViewSpec.id = QString::fromLatin1(kRoomViewDenied);
  denyViewSpec.title = QStringLiteral("Запрещён просмотр B");
  denyViewSpec.trustMode = QStringLiteral("open");
  denyViewSpec.rules = {allowRule(QStringLiteral("all"), QStringLiteral("chat.read")),
    allowRule(QStringLiteral("all"), QStringLiteral("chat.send")),
    denyRule(subjectOf(userB), QStringLiteral("chat.read"))};

  // Sanity: RoomBoardRules::canView действительно пропускает A и не пропускает B.
  ServiceDescriptor viewCheckDesc;
  viewCheckDesc.id = denyViewSpec.id;
  viewCheckDesc.trustMode = ServiceTrustMode::Open;
  viewCheckDesc.document.id = denyViewSpec.id + QStringLiteral("-chat");
  viewCheckDesc.document.documentClass = QStringLiteral("collab-chat");
  const AccessPolicy denyPolicy = chatPolicy(denyViewSpec.rules);
  QVERIFY(RoomBoardRules::canView(viewCheckDesc, denyPolicy, subjectOf(userA),
    viewCheckDesc.document.id));
  QVERIFY(!RoomBoardRules::canView(viewCheckDesc, denyPolicy, subjectOf(userB),
    viewCheckDesc.document.id));

  const QString serverDir = tempPath(QStringLiteral("srv-acl"));
  QVERIFY(QDir().mkpath(serverDir));
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")),
    {openSpec, privateSpec, denyViewSpec});

  QVector<ChatMessage> privateSeed, denySeed;
  for (int i = 1; i <= 5; ++i) {
    privateSeed.append(makeChat(QStringLiteral("priv-%1").arg(i),
      privateSpec.id, i, QStringLiteral("secret-private-%1").arg(i)));
  }
  for (int i = 1; i <= 3; ++i) {
    denySeed.append(makeChat(QStringLiteral("deny-%1").arg(i),
      denyViewSpec.id, i, QStringLiteral("secret-deny-%1").arg(i)));
  }
  QVERIFY2(seedServerChat(serverDir, privateSpec, privateSeed), "seed private failed");
  QVERIFY2(seedServerChat(serverDir, denyViewSpec, denySeed), "seed deny failed");

  auto opts = baseServerOptions(serverDir, 0, true);
  opts.configFile = cfgPath;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  // Разрешённый пользователь A входит в приватную комнату и читает 5 сообщений.
  {
    ChatClientSession allowed({}, ChatClientSession::defaultStoreFactory());
    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("127.0.0.1");
    cfg.serverPort = port;
    cfg.storeDir = tempPath(QStringLiteral("store-acl-a"));
    cfg.initialServiceId = privateSpec.id;
    cfg.tlsOptions = plainTcpClientTls();
    allowed.configure(cfg);
    QVERIFY(allowed.setIdentity(userA, &error));
    QVERIFY(allowed.connectToServer(&error));
    QTRY_COMPARE_WITH_TIMEOUT(allowed.state(), ChatSessionState::Online, 15000);
    QVector<ChatMessage> hist;
    QVERIFY(allowed.store()->loadHistory(privateSpec.id, 0, &hist, &error));
    QCOMPARE(hist.size(), 5);
    allowed.logout();
  }

  // Пользователь B: transport Online, но ни join, ни sync приватных комнат не проходят.
  {
    ChatClientSession denied({}, ChatClientSession::defaultStoreFactory());
    ChatClientConfig cfg;
    cfg.serverHost = QStringLiteral("127.0.0.1");
    cfg.serverPort = port;
    cfg.storeDir = tempPath(QStringLiteral("store-acl-b"));
    cfg.tlsOptions = plainTcpClientTls();
    denied.configure(cfg);
    QVERIFY(denied.setIdentity(userB, &error));
    QVERIFY(denied.connectToServer(&error));
    QTRY_COMPARE_WITH_TIMEOUT(denied.state(), ChatSessionState::Online, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(!denied.availableRooms().isEmpty(), 10000);

    QSignalSpy failedSpy(&denied, &ChatClientSession::roomOpenFailed);

    QVERIFY(denied.openRoom(privateSpec.id));
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, 10000);
    QVERIFY(denied.activeServiceId().isEmpty());
    QCOMPARE(denied.state(), ChatSessionState::Online);
    QVector<ChatMessage> leaked;
    QVERIFY(denied.store()->loadHistory(privateSpec.id, 0, &leaked, &error));
    QVERIFY(leaked.isEmpty());
    QCOMPARE(failedSpy.at(0).at(0).toString(), privateSpec.id);

    QVERIFY(denied.openRoom(denyViewSpec.id));
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 2, 10000);
    QVERIFY(denied.activeServiceId().isEmpty());
    QCOMPARE(denied.state(), ChatSessionState::Online);
    QVERIFY(denied.store()->loadHistory(denyViewSpec.id, 0, &leaked, &error));
    QVERIFY(leaked.isEmpty());

    QVERIFY(denied.openRoom(QStringLiteral("room-does-not-exist")));
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 3, 10000);
    QVERIFY(denied.activeServiceId().isEmpty());
    QCOMPARE(denied.state(), ChatSessionState::Online);

    QVERIFY(denied.openRoom(openSpec.id));
    QTRY_VERIFY_WITH_TIMEOUT(denied.activeServiceId() == openSpec.id
      && denied.state() == ChatSessionState::Online, 10000);
    denied.logout();
  }

  // Проверка самого сервера против клиента, игнорирующего фильтры сессии:
  // сырой пир B шлёт chat-join и chat-sync-request напрямую — получает chat-error
  // и НИ одной страницы/сообщения приватной истории.
  {
    LegacyTcpClient rawB(userB, plainTcpClientTls(), QString());
    QVERIFY(rawB.connectToServer(QStringLiteral("127.0.0.1"), port, &error));
    QTRY_VERIFY_WITH_TIMEOUT(!rawB.serverPeer.isEmpty(), 10000);
    QVERIFY(rawB.sendRaw(0, ChatSyncMessages::encodeChatJoin(privateSpec.id)));
    QVERIFY(rawB.sendRaw(0, ChatSyncMessages::encodeChatSyncRequest(
      privateSpec.id, 0, 100)));
    QVERIFY(rawB.sendRaw(0, ChatSyncMessages::encodeChatJoin(denyViewSpec.id)));
    QVERIFY(rawB.sendRaw(0, ChatSyncMessages::encodeChatSyncRequest(
      denyViewSpec.id, 0, 100)));

    QTRY_VERIFY_WITH_TIMEOUT([&]() {
      int errs = 0;
      for (const auto& p : rawB.payloads) {
        if (chatTypeOf(p) == QLatin1String("chat-error")) ++errs;
      }
      return errs >= 4;
    }(), 10000);

    for (const QByteArray& p : rawB.payloads) {
      const QString type = chatTypeOf(p);
      QVERIFY(type != QLatin1String("chat-sync-page"));
      QVERIFY(type != QLatin1String("chat-message"));
      QVERIFY(type != QLatin1String("chat-joined"));
    }
    rawB.stop();
  }
}

void TestChatClient::expectedServerPeerIdPinMismatchBlocksJoinAndOutbox() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-pin"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});

  auto opts = baseServerOptions(serverDir, 0, false); // TLS сервер
  opts.configFile = cfgPath;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();
  const QString correctPin = QString::fromLatin1(server->localPeerIdHex());
  const auto otherKeys = Identity::fromMasterSeed(makeSeed(999));
  const QString wrongPin = Identity::peerId(otherKeys->signPublicKey);
  QVERIFY(wrongPin.size() == 32 && wrongPin != correctPin);

  const ChatClientIdentity user = makeIdentity(33, QStringLiteral("PinUser"));
  auto stats = std::make_shared<GatewayWireStats>();
  ChatClientSession session(
    [stats](const ChatClientIdentity& id, const ChatClientConfig& cfg) {
      return std::unique_ptr<IChatNetworkGateway>(
        std::make_unique<CountingGateway>(id, cfg, stats));
    }, ChatClientSession::defaultStoreFactory());

  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.serverHost = QStringLiteral("127.0.0.1");
  cfg.serverPort = port;
  cfg.storeDir = tempPath(QStringLiteral("store-pin"));
  cfg.initialServiceId = room;
  cfg.tlsOptions = ca1ClientTls();
  cfg.expectedServerPeerIdHex = wrongPin;
  cfg.reconnectBaseDelayMs = 30000;
  cfg.reconnectMaxDelayMs = 30000;
  cfg.reconnectJitterRatio = 0.0;
  session.configure(cfg);
  QVERIFY2(session.setIdentity(user, &error), qPrintable(error));
  QVERIFY2(session.sendText(QStringLiteral("queued-while-pinned"), &error),
    qPrintable(error));
  QCOMPARE(session.pendingOutboxCount(), 1);

  QSignalSpy errorSpy(&session, &ChatClientSession::errorOccurred);
  QVERIFY(session.connectToServer(&error));
  QTRY_VERIFY_WITH_TIMEOUT(!errorSpy.isEmpty(), 10000);
  QVERIFY(session.lastError().contains(QStringLiteral("serverPeerId")));
  QTest::qWait(300);
  QCOMPARE(session.state(), ChatSessionState::Offline);
  QCOMPARE(session.pendingOutboxCount(), 1);
  // Ни chat-join, ни sync-request, ни outbox не ушли на чужой сервер.
  QCOMPARE(stats->chatJoinSent, 0);
  QCOMPARE(stats->chatSyncRequestSent, 0);
  QCOMPARE(stats->chatMessageSent, 0);

  // С правильным pin клиент входит в комнату и доставляет отложенный outbox.
  cfg.expectedServerPeerIdHex = correctPin;
  cfg.reconnectBaseDelayMs = 1000;
  session.configure(cfg);
  QVERIFY(session.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(session.state(), ChatSessionState::Online, 15000);
  QTRY_COMPARE_WITH_TIMEOUT(session.pendingOutboxCount(), 0, 15000);
  QCOMPARE(stats->chatJoinSent, 1);
  QCOMPARE(stats->chatMessageSent, 1);
  session.logout();

  server->stop();
  server.reset();
  SqlCipherRoomStore verifyStore;
  QVERIFY2(verifyStore.open(QDir(serverDir).filePath(QStringLiteral("room.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));
  ChatSyncStorePage page;
  QVERIFY(verifyStore.loadChatPage(room, 0, 100, &page, &error));
  QCOMPARE(page.messages.size(), 1);
  QCOMPARE(page.messages.first().text, QStringLiteral("queued-while-pinned"));
  QCOMPARE(page.messages.first().author, subjectOf(user));
  verifyStore.close();
}

void TestChatClient::tlsRealSessionExchangeAndWrongCaFails() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-tls"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});
  const QString passFile = QDir(serverDir).filePath(QStringLiteral("room.pw"));
  QVERIFY(QDir().mkpath(serverDir));
  QVERIFY(writeBinaryFile(passFile, QByteArray("s3cret-room-pw\n")));

  auto opts = baseServerOptions(serverDir, 0, false);
  opts.configFile = cfgPath;
  opts.roomPasswordFile = passFile;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  const ChatClientIdentity userA = makeIdentity(41, QStringLiteral("SecureA"));
  const ChatClientIdentity userB = makeIdentity(42, QStringLiteral("SecureB"));
  const QString pinHex = QString::fromLatin1(server->localPeerIdHex());

  ChatClientConfig cfgA;
  cfgA.serverHost = QStringLiteral("127.0.0.1");
  cfgA.serverPort = port;
  cfgA.storeDir = tempPath(QStringLiteral("store-tls-a"));
  cfgA.initialServiceId = room;
  cfgA.pageLimit = 50;
  cfgA.tlsOptions = ca1ClientTls();
  cfgA.roomPassword = QStringLiteral("s3cret-room-pw");
  cfgA.expectedServerPeerIdHex = pinHex;

  ChatClientSession a({}, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfgB = cfgA;
  cfgB.storeDir = tempPath(QStringLiteral("store-tls-b"));
  cfgB.expectedServerPeerIdHex = pinHex;
  ChatClientSession b({}, ChatClientSession::defaultStoreFactory());

  a.configure(cfgA);
  QVERIFY2(a.setIdentity(userA, &error), qPrintable(error));
  QVERIFY(a.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(a.state(), ChatSessionState::Online, 15000);

  b.configure(cfgB);
  QVERIFY2(b.setIdentity(userB, &error), qPrintable(error));
  QVERIFY(b.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(b.state(), ChatSessionState::Online, 15000);
  QTRY_VERIFY_WITH_TIMEOUT(!a.availableRooms().isEmpty()
    && !b.availableRooms().isEmpty(), 10000);

  for (int i = 1; i <= 5; ++i) {
    QVERIFY2(a.sendText(QStringLiteral("A-%1").arg(i), &error), qPrintable(error));
  }
  QVERIFY2(b.sendText(QStringLiteral("B-hello"), &error), qPrintable(error));

  QTRY_COMPARE_WITH_TIMEOUT(a.pendingOutboxCount(), 0, 15000);
  QTRY_COMPARE_WITH_TIMEOUT(b.pendingOutboxCount(), 0, 15000);

  auto checkSixOnStore = [&](ChatClientSession& s) {
    QVector<ChatMessage> h;
    if (!s.store()->loadHistory(room, 0, &h, &error)) return false;
    return h.size() == 6;
  };
  QTRY_VERIFY_WITH_TIMEOUT(checkSixOnStore(a) && checkSixOnStore(b), 15000);

  QVector<ChatMessage> ha, hb;
  QVERIFY(a.store()->loadHistory(room, 0, &ha));
  QVERIFY(b.store()->loadHistory(room, 0, &hb));
  int foundA = 0, foundB = 0;
  for (const auto& m : ha) {
    if (m.text == QStringLiteral("B-hello")) {
      ++foundB;
      QCOMPARE(m.author, subjectOf(userB));
    }
  }
  for (const auto& m : hb) {
    if (m.text.startsWith(QLatin1String("A-"))) ++foundA;
    if (m.text == QStringLiteral("A-1")) {
      QCOMPARE(m.author, subjectOf(userA));
    }
  }
  QCOMPARE(foundA, 5);
  QCOMPARE(foundB, 1);
  for (const auto& d : a.displayMessages(room)) QVERIFY(!d.pending);
  for (const auto& d : b.displayMessages(room)) QVERIFY(!d.pending);

  // Неверный CA (ca2 вместо ca1): TLS отклоняется, ни catalog-, ни chat-пакетов.
  {
    auto badCaStats = std::make_shared<GatewayWireStats>();
    ChatClientSession wrongCa(
      [badCaStats](const ChatClientIdentity& id, const ChatClientConfig& cfg) {
        return std::unique_ptr<IChatNetworkGateway>(
          std::make_unique<CountingGateway>(id, cfg, badCaStats));
      }, ChatClientSession::defaultStoreFactory());
    ChatClientConfig badCfg = cfgA;
    badCfg.storeDir = tempPath(QStringLiteral("store-tls-badca"));
    badCfg.reconnectBaseDelayMs = 15000;
    badCfg.reconnectMaxDelayMs = 15000;
    badCfg.reconnectJitterRatio = 0.0;
    badCfg.tlsOptions = ca1ClientTls();
    badCfg.tlsOptions.caCertificateFiles = { fixturePath(QStringLiteral("ca2.pem")) };
    badCfg.tlsOptions.allowInsecureDev = false;
    wrongCa.configure(badCfg);
    QVERIFY(wrongCa.setIdentity(makeIdentity(43, QStringLiteral("WrongCA")), &error));
    QVERIFY(wrongCa.connectToServer(&error));
    QTRY_COMPARE_WITH_TIMEOUT(wrongCa.state(), ChatSessionState::Offline, 10000);
    QTest::qWait(200);
    QVERIFY(wrongCa.state() != ChatSessionState::Online);
    QCOMPARE(badCaStats->chatJoinSent, 0);
    QVERIFY(wrongCa.availableRooms().isEmpty());
    QVector<ChatMessage> none;
    QVERIFY(wrongCa.store()->loadHistory(room, 0, &none, &error));
    QVERIFY(none.isEmpty());
    wrongCa.logout();
  }

  a.logout();
  b.logout();
}

void TestChatClient::wrongRoomPasswordRejectedByServer() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-pass"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});
  const QString passFile = QDir(serverDir).filePath(QStringLiteral("room.pw"));
  QVERIFY(QDir().mkpath(serverDir));
  QVERIFY(writeBinaryFile(passFile, QByteArray("correct-pass\n")));

  auto opts = baseServerOptions(serverDir, 0, true);
  opts.configFile = cfgPath;
  opts.roomPasswordFile = passFile;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  auto stats = std::make_shared<GatewayWireStats>();
  ChatClientSession badPass(
    [stats](const ChatClientIdentity& id, const ChatClientConfig& cfg) {
      return std::unique_ptr<IChatNetworkGateway>(
        std::make_unique<CountingGateway>(id, cfg, stats));
    }, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.serverHost = QStringLiteral("127.0.0.1");
  cfg.serverPort = port;
  cfg.storeDir = tempPath(QStringLiteral("store-bad-pass"));
  cfg.initialServiceId = room;
  cfg.roomPassword = QStringLiteral("wrong-pass");
  cfg.tlsOptions = plainTcpClientTls();
  cfg.reconnectBaseDelayMs = 15000;
  cfg.reconnectMaxDelayMs = 15000;
  cfg.reconnectJitterRatio = 0.0;
  badPass.configure(cfg);
  QVERIFY(badPass.setIdentity(makeIdentity(44, QStringLiteral("BadPass")), &error));
  QVERIFY(badPass.connectToServer(&error));

  QTRY_COMPARE_WITH_TIMEOUT(badPass.state(), ChatSessionState::Offline, 10000);
  QTest::qWait(200);
  QVERIFY(badPass.state() != ChatSessionState::Online);
  QCOMPARE(stats->chatJoinSent, 0);
  QCOMPARE(stats->chatMessageSent, 0);
  QVERIFY(badPass.availableRooms().isEmpty());
  badPass.logout();

  // С правильным паролем — подключается к тому же серверу.
  ChatClientSession okPass({}, ChatClientSession::defaultStoreFactory());
  cfg.storeDir = tempPath(QStringLiteral("store-good-pass"));
  cfg.roomPassword = QStringLiteral("correct-pass");
  okPass.configure(cfg);
  QVERIFY(okPass.setIdentity(makeIdentity(44, QStringLiteral("BadPass")), &error));
  QVERIFY(okPass.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(okPass.state(), ChatSessionState::Online, 15000);
  okPass.logout();
}

void TestChatClient::suspendStopsAllNetworkActivityAndResumeConnectsImmediately() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(51, QStringLiteral("LifeUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(97);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);

  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-life"));
  cfg.reconnectBaseDelayMs = 1000;
  cfg.reconnectMaxDelayMs = 1000;
  cfg.reconnectJitterRatio = 0.0;
  cfg.connectTimeoutMs = 500;
  cfg.handshakeTimeoutMs = 500;
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  auto finishHandshakeOnline = [&]() {
    gw->simulatePeerConnected();
    gw->simulateMessage(joinedBytes(room, true, 0, 0));
    gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, {}, 0, false, 0));
  };

  QVERIFY(session.connectToServer());
  finishHandshakeOnline();
  QCOMPARE(session.state(), ChatSessionState::Online);
  const int joinsAfterFirst = gw->chatJoinCount;

  // Переход в фон через handleApplicationState (как сигнал QGuiApplication).
  session.handleApplicationState(Qt::ApplicationInactive);
  QCOMPARE(session.state(), ChatSessionState::Suspended);
  const int connectCallsAtSuspend = gw->connectCalls;
  const int startCallsAtSuspend = gw->startCalls;
  session.suspend(); // идемпотентно
  QVERIFY(sched->tasks.isEmpty());
  sched->advanceBy(24LL * 60 * 60 * 1000);
  QVERIFY(!sched->overflowed);
  QCOMPARE(session.state(), ChatSessionState::Suspended);
  QCOMPARE(gw->connectCalls, connectCallsAtSuspend);
  QCOMPARE(gw->startCalls, startCallsAtSuspend);

  // Возврат из фона: первая попытка немедленно, синхронно внутри resume().
  session.handleApplicationState(Qt::ApplicationActive);
  QCOMPARE(session.state(), ChatSessionState::Connecting);
  QCOMPARE(gw->connectCalls, connectCallsAtSuspend + 1);
  finishHandshakeOnline();
  QCOMPARE(session.state(), ChatSessionState::Online);
  QCOMPARE(gw->chatJoinCount, joinsAfterFirst + 1);
  // Старых таймеров (join/sync/connect watchdog) после Online не осталось.
  QVERIFY(sched->tasks.isEmpty());

  // Теперь backoff, частично прошедший до ухода в фон: старый дедлайн не стреляет.
  gw->simulateDisconnected();
  QCOMPARE(session.state(), ChatSessionState::Offline);
  sched->advanceBy(400);
  session.suspend();
  QCOMPARE(session.state(), ChatSessionState::Suspended);
  const int connectBeforeLongSleep = gw->connectCalls;
  sched->advanceBy(24LL * 60 * 60 * 1000);
  QCOMPARE(gw->connectCalls, connectBeforeLongSleep);

  session.resume();
  QCOMPARE(gw->connectCalls, connectBeforeLongSleep + 1);
  QCOMPARE(session.state(), ChatSessionState::Connecting);
  gw->simulatePeerConnected();
  // Повторные resume()/Active/connectToServer во время попытки не плодят ни join, ни connect.
  for (int i = 0; i < 5; ++i) {
    session.resume();
    session.handleApplicationState(Qt::ApplicationActive);
    QVERIFY(session.connectToServer());
  }
  QCOMPARE(gw->connectCalls, connectBeforeLongSleep + 1);
  QCOMPARE(gw->chatJoinCount, joinsAfterFirst + 2);
}

void TestChatClient::activeBackoffGrowsWithJitterScheduleAndResetsOnOnline() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(52, QStringLiteral("BackoffUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(98);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      p->connectShouldSucceed = false;
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);

  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-backoff"));
  cfg.reconnectBaseDelayMs = 1000;
  cfg.reconnectMaxDelayMs = 30000;
  cfg.reconnectJitterRatio = 0.0;
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  QVERIFY(session.connectToServer());
  QCOMPARE(session.state(), ChatSessionState::Offline);
  QCOMPARE(gw->connectCalls, 1);
  QCOMPARE(sched->tasks.size(), 1); // ровно один таймер backoff, без утечек watchdog

  sched->advanceBy(999);
  QCOMPARE(gw->connectCalls, 1);
  sched->advanceBy(1);
  QCOMPARE(gw->connectCalls, 2);

  sched->advanceBy(1999);
  QCOMPARE(gw->connectCalls, 2);
  sched->advanceBy(1);
  QCOMPARE(gw->connectCalls, 3);

  sched->advanceBy(3999);
  QCOMPARE(gw->connectCalls, 3);
  sched->advanceBy(1);
  QCOMPARE(gw->connectCalls, 4);
  QCOMPARE(sched->tasks.size(), 1);

  // Пятая попытка через 8000 мс успешно идёт в транспорт и поднимается до Online.
  gw->connectShouldSucceed = true;
  sched->advanceBy(7999);
  QCOMPARE(gw->connectCalls, 4);
  sched->advanceBy(1);
  QCOMPARE(gw->connectCalls, 5);
  QCOMPARE(session.state(), ChatSessionState::Connecting);
  gw->simulatePeerConnected();
  gw->simulateMessage(joinedBytes(room, true, 0, 0));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, {}, 0, false, 0));
  QCOMPARE(session.state(), ChatSessionState::Online);
  QVERIFY(sched->tasks.isEmpty());

  // После Online backoff сброшен: следующий обрыв снова ждёт ровно base 1000 мс.
  gw->simulateDisconnected();
  QCOMPARE(session.state(), ChatSessionState::Offline);
  QCOMPARE(sched->tasks.size(), 1);
  sched->advanceBy(999);
  QCOMPARE(gw->connectCalls, 5);
  sched->advanceBy(1);
  QCOMPARE(gw->connectCalls, 6);
}

void TestChatClient::repeatedResumeAndConnectSignalsDoNotDuplicateJoinOrTransports() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString room2 = QStringLiteral("room-two");
  const ChatClientIdentity user = makeIdentity(53, QStringLiteral("DedupUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(99);
  FakeChatGateway* gw = nullptr;
  int factoryCalls = 0;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      ++factoryCalls;
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-dedup"));
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  QVERIFY(session.connectToServer());
  for (int i = 0; i < 4; ++i) {
    QVERIFY(session.connectToServer());
    session.resume();
    session.handleApplicationState(Qt::ApplicationActive);
  }
  QCOMPARE(gw->connectCalls, 1);
  QCOMPARE(factoryCalls, 1);

  gw->simulatePeerConnected();
  gw->simulatePeerConnected(); // повторный сигнал того же пира — дедуплицируется
  QCOMPARE(gw->chatJoinCount, 1);
  gw->simulateMessage(joinedBytes(room, true, 0, 0));
  gw->simulateMessage(joinedBytes(room, true, 0, 0)); // дубль chat-joined тоже игнорируется
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, {}, 0, false, 0));
  QCOMPARE(session.state(), ChatSessionState::Online);

  QVERIFY(session.openRoom(room)); // та же комната уже открыта — без повторного chat-join
  QCOMPARE(gw->chatJoinCount, 1);

  QVERIFY(session.openRoom(room2)); // смена комнаты — ровно один новый chat-join
  QCOMPARE(gw->chatJoinCount, 2);
  QVERIFY(session.openRoom(room2));
  QCOMPARE(gw->chatJoinCount, 2);
  session.closeRoomToList();
  QVERIFY(session.activeServiceId().isEmpty());
  QCOMPARE(session.state(), ChatSessionState::Online);
  QCOMPARE(gw->serviceLeaveCount, 2); // leave для room при смене и для room2 при закрытии
  QVERIFY(session.openRoom(room));
  QCOMPARE(gw->chatJoinCount, 3);
}

void TestChatClient::cursorGapOldestAvailableSeqSurfacesHistoryGapNotice() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString normalRoom = QStringLiteral("room-normal");
  const QString emptyRoom = QStringLiteral("room-empty");
  const ChatClientIdentity user = makeIdentity(61, QStringLiteral("GapUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(101);
  const QString serverHex = fakeServerHex(serverSession);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-gap"));
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  QSignalSpy gapSpy(&session, &ChatClientSession::historyGapNotice);
  QVERIFY(session.connectToServer());
  gw->simulatePeerConnected();

  // Курсор 0, а первая доступная запись сервера №50 — недоступный хвост истории.
  gw->simulateMessage(joinedBytes(room, true, 52, 50));
  QCOMPARE(gapSpy.count(), 1);
  QVERIFY(!session.historyNotice().isEmpty());
  QVector<ChatMessage> page50to52{
    makeChat(QStringLiteral("g50"), room, 50, QStringLiteral("50")),
    makeChat(QStringLiteral("g51"), room, 51, QStringLiteral("51")),
    makeChat(QStringLiteral("g52"), room, 52, QStringLiteral("52"))};
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, page50to52, 52, false, 50));
  QCOMPARE(session.state(), ChatSessionState::Online);
  QVector<ChatMessage> hist;
  QVERIFY(session.store()->loadHistory(room, 0, &hist, &error));
  QCOMPARE(hist.size(), 3);
  qint64 cursor = -1;
  QVERIFY(session.store()->loadCursor(cursorFor(user, serverHex, room), &cursor));
  QCOMPARE(cursor, 52);

  // Обычная комната с oldestAvailableSeq = 1 при курсоре 0 — НЕ ложная тревога.
  QVERIFY(session.openRoom(normalRoom));
  QVERIFY(session.historyNotice().isEmpty()); // очищается при открытии новой комнаты
  gw->simulateMessage(joinedBytes(normalRoom, true, 2, 1));
  QVector<ChatMessage> p12{
    makeChat(QStringLiteral("n1"), normalRoom, 1, QStringLiteral("n1")),
    makeChat(QStringLiteral("n2"), normalRoom, 2, QStringLiteral("n2"))};
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(normalRoom, p12, 2, false, 1));
  QCOMPARE(session.state(), ChatSessionState::Online);
  QVERIFY(session.historyNotice().isEmpty());
  QCOMPARE(gapSpy.count(), 1);

  // Пустая БД сервера (oldestAvailableSeq = 0) — тоже без ложного уведомления.
  QVERIFY(session.openRoom(emptyRoom));
  gw->simulateMessage(joinedBytes(emptyRoom, true, 0, 0));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(emptyRoom, {}, 0, false, 0));
  QCOMPARE(session.state(), ChatSessionState::Online);
  QVERIFY(session.historyNotice().isEmpty());
  QCOMPARE(gapSpy.count(), 1);
}

void TestChatClient::chatErrorRejectionMarksOutboxWithoutTightLoopAndRetryButtonWorks() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(62, QStringLiteral("SendUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(102);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-reject"));
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  QVERIFY(session.connectToServer());
  gw->simulatePeerConnected();
  gw->simulateMessage(joinedBytes(room, true, 0, 0));
  gw->simulateMessage(ChatSyncMessages::encodeChatSyncPage(room, {}, 0, false, 0));
  QCOMPARE(session.state(), ChatSessionState::Online);

  QVERIFY(session.sendText(QStringLiteral("will-stay"), &error));
  QVERIFY(session.sendText(QStringLiteral("will-reject"), &error));
  QCOMPARE(session.pendingOutboxCount(), 2);

  QVector<ChatOutboxItem> items;
  QVERIFY(session.store()->listOutbox(room, &items, &error));
  QCOMPARE(items.size(), 2);
  QString rejectedId, stayId;
  for (const auto& it : items) {
    if (it.text == QStringLiteral("will-reject")) rejectedId = it.messageId;
    else stayId = it.messageId;
  }
  QVERIFY(!rejectedId.isEmpty() && !stayId.isEmpty());

  QSignalSpy rejectedSpy(&session, &ChatClientSession::messageRejected);
  gw->simulateMessage(ChatSyncMessages::encodeChatError(
    ChatSyncMessages::ChatError{room, QStringLiteral("access-denied"),
      QStringLiteral("Нет права писать в чат."), false, rejectedId}));

  QCOMPARE(rejectedSpy.count(), 1);
  QCOMPARE(session.pendingOutboxCount(), 2); // отклонённый НЕ удалён из store
  auto countSendsOf = [&](const QString& id) {
    return static_cast<int>(std::count(gw->sentChatIds.begin(),
      gw->sentChatIds.end(), id));
  };
  QCOMPARE(countSendsOf(rejectedId), 1);

  bool foundFailedMarker = false;
  for (const auto& d : session.displayMessages(room)) {
    if (d.message.id == rejectedId) {
      foundFailedMarker = true;
      QVERIFY(d.pending);
      QVERIFY(d.failed);
      QVERIFY(!d.pendingError.isEmpty());
    }
    if (d.message.id == stayId) {
      QVERIFY(d.pending);
      QVERIFY(!d.failed);
    }
  }
  QVERIFY(foundFailedMarker);

  // Новые отправки и фоновые события НЕ пересылают отклонённое сообщение в цикле.
  for (int i = 0; i < 5; ++i) {
    QVERIFY(session.sendText(QStringLiteral("extra-%1").arg(i), &error));
  }
  QCOMPARE(countSendsOf(rejectedId), 1);

  // Явная кнопка «Повторить ошибки» позволяет отправить его ещё раз.
  session.retryRejectedOutbox(room);
  QCOMPARE(countSendsOf(rejectedId), 2);

  gw->simulateMessage(ChatSyncMessages::encodeChatAck(room, rejectedId, 10, false));
  // Удалён только подтверждённый элемент.
  QVector<ChatOutboxItem> left;
  QVERIFY(session.store()->listOutbox(room, &left, &error));
  for (const auto& it : left) QVERIFY(it.messageId != rejectedId);
  QVERIFY(!session.displayMessages(room).isEmpty());
}

void TestChatClient::authServiceGatesEncryptedStoreAndSurvivesRelogin() {
  UserAuthService auth(tempPath(QStringLiteral("auth-root")),
    QStringLiteral(RED_TEST_BIP39_WORDLIST));
  QString error;
  const AuthKdfParams fast = authKdfParams(AuthKdfPreset::Fast);
  QVERIFY2(auth.registerUser(QStringLiteral("alice"),
    QStringLiteral("password-123"), nullptr, QStringLiteral("Алиса"), fast,
    &error), qPrintable(error));
  QVERIFY(auth.isAuthenticated());
  const auto authSession = auth.session();
  QVERIFY(authSession && authSession->isValid());

  ChatClientIdentity id1;
  id1.keys = authSession->keys;
  id1.displayName = authSession->displayName;
  id1.storeKeyHex = authSession->storeKey.toHex();
  QCOMPARE(id1.storeKeyHex.size(), 64);

  const QString storeDir = tempPath(QStringLiteral("user-chat-store"));
  const QString room = QString::fromLatin1(kRoomOpen);
  const PeerSessionInfo fakeServer = makeFakeServerSession(103);

  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession chat(
    [fakeServer](const ChatClientIdentity&, const ChatClientConfig&) {
      return std::unique_ptr<IChatNetworkGateway>(
        std::make_unique<FakeChatGateway>(fakeServer));
    }, ChatClientSession::defaultStoreFactory(), sched);
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.storeDir = storeDir;
  cfg.initialServiceId = room;
  chat.configure(cfg);

  // До входа store закрыт, отправка и сеть недоступны.
  QVERIFY(!chat.isAuthenticated());
  QVERIFY(!chat.isStoreOpen());
  QVERIFY(chat.store() == nullptr);
  QVERIFY(!chat.sendText(QStringLiteral("not-allowed"), &error));
  QVERIFY(!chat.connectToServer(&error));

  QVERIFY2(chat.setIdentity(id1, &error), qPrintable(error));
  QVERIFY(chat.isAuthenticated() && chat.isStoreOpen());
  QVERIFY(chat.sendText(QStringLiteral("offline-kept-note"), &error));
  QVector<ChatOutboxItem> beforeOutbox;
  QVERIFY(chat.store()->listOutbox(room, &beforeOutbox, &error));
  QCOMPARE(beforeOutbox.size(), 1);
  const QString immutableOutboxId = beforeOutbox.first().messageId;

  // Сохранённая подтверждённая история тоже должна пережить logout/relogin.
  const ChatMessage confirmedMsg = makeChat(QStringLiteral("cm-1"), room, 1,
    QStringLiteral("local-confirmed-note"));
  QVERIFY(chat.store()->saveMessagesPage(
    cursorFor(id1, fakeServerHex(fakeServer), room), {confirmedMsg}, 1, &error));

  chat.logout();
  QVERIFY(!chat.isAuthenticated() && !chat.isStoreOpen());
  QVERIFY(chat.store() == nullptr);
  QCOMPARE(chat.pendingOutboxCount(), 0);
  QCOMPARE(chat.state(), ChatSessionState::LoggedOut);

  const QString dbPath = QDir(storeDir).filePath(
    QStringLiteral("chat_%1.db").arg(id1.keys.userHash));
  QVERIFY(QFileInfo::exists(dbPath));

  // Без ключа файл НЕ читается как обычная SQLite БД.
  sqlite3* raw = nullptr;
  QVERIFY(sqlite3_open_v2(dbPath.toUtf8().constData(), &raw,
    SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK);
  const int rc = sqlite3_exec(raw, "SELECT count(*) FROM sqlite_master",
    nullptr, nullptr, nullptr);
  sqlite3_close(raw);
  QVERIFY2(rc != SQLITE_OK, "Без PRAGMA key зашифрованная БД не должна читаться!");

  // С чужим ключом SQLCipher store открыть не удаётся.
  SqlCipherChatClientStore wrongStore;
  QVERIFY(!wrongStore.open(dbPath, QByteArray(64, '9'), &error));
  QVERIFY(!wrongStore.isOpen());

  auth.logout();
  QVERIFY(!auth.isAuthenticated());
  QVERIFY(!auth.session());
  QVERIFY2(auth.login(QStringLiteral("alice"), QStringLiteral("password-123"),
    &error), qPrintable(error));
  const auto authSession2 = auth.session();
  QVERIFY(authSession2);

  ChatClientIdentity id2;
  id2.keys = authSession2->keys;
  id2.displayName = authSession2->displayName;
  id2.storeKeyHex = authSession2->storeKey.toHex();
  QCOMPARE(id2.storeKeyHex, id1.storeKeyHex); // тот же ключ после повторного входа

  QVERIFY2(chat.setIdentity(id2, &error), qPrintable(error));
  QCOMPARE(chat.pendingOutboxCount(), 1);
  QVector<ChatOutboxItem> afterOutbox;
  QVERIFY(chat.store()->listOutbox(room, &afterOutbox, &error));
  QCOMPARE(afterOutbox.first().messageId, immutableOutboxId);
  QCOMPARE(afterOutbox.first().text, QStringLiteral("offline-kept-note"));
  QVector<ChatMessage> hist;
  QVERIFY(chat.store()->loadHistory(room, 0, &hist, &error));
  QCOMPARE(hist.size(), 1);
  QCOMPARE(hist.first().text, QStringLiteral("local-confirmed-note"));
  chat.logout();
}

void TestChatClient::legacyProtocolClientAndNewSessionExchangeLiveTextOnTcpRoom() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const QString serverDir = tempPath(QStringLiteral("srv-interop"));
  RoomSpec openSpec;
  openSpec.id = room;
  const QString cfgPath = writeRoomConfig(
    QDir(serverDir).filePath(QStringLiteral("rooms.json")), {openSpec});
  QVERIFY(QDir().mkpath(serverDir));

  QVector<ChatMessage> seed;
  for (int i = 1; i <= 3; ++i) {
    seed.append(makeChat(QStringLiteral("leg-seed-%1").arg(i), room, i,
      QStringLiteral("legacy-seed-%1").arg(i)));
  }
  QVERIFY2(seedServerChat(serverDir, openSpec, seed), "seed failed");

  auto opts = baseServerOptions(serverDir, 0, true);
  opts.configFile = cfgPath;
  auto server = std::make_unique<CollabRoomServer>(opts);
  QString error;
  QVERIFY2(server->start(&error), qPrintable(error));
  const quint16 port = server->localPort();

  const ChatClientIdentity newUser = makeIdentity(71, QStringLiteral("NewProtoUser"));
  const ChatClientIdentity legacyUser = makeIdentity(72, QStringLiteral("OldProtoUser"));

  LegacyTcpClient legacy(legacyUser, plainTcpClientTls(), QString());
  QVERIFY(legacy.connectToServer(QStringLiteral("127.0.0.1"), port, &error));
  QTRY_VERIFY_WITH_TIMEOUT(!legacy.serverPeer.isEmpty(), 10000);

  // Каталог старого клиента читается штатно.
  QVERIFY(legacy.sendRaw(0, CatalogMessages::encodeCatalogRequest(0)));
  QTRY_VERIFY_WITH_TIMEOUT(!legacy.catalogResponses.isEmpty(), 10000);
  const auto cat = CatalogMessages::decodeCatalogResponse(
    legacy.catalogResponses.last(), &error);
  QVERIFY2(cat.has_value(), qPrintable(error));
  QVERIFY(cat->service(room).has_value());

  // Старый клиент запрашивает sync-request на канале 1 (document) — как CollabHostService.
  QVERIFY(legacy.sendRaw(1, CollabMessages::encodeSyncRequest(room,
    room + QStringLiteral("-chat"), 0)));
  QTRY_VERIFY_WITH_TIMEOUT([&]() {
    int syncMsgs = 0;
    for (const auto& m : legacy.chatMessages) if (m.sync) ++syncMsgs;
    return syncMsgs >= 3;
  }(), 10000);
  QVERIFY(legacy.channels.contains(1));

  // Новый клиент сессии подключается к той же комнате по новому протоколу.
  ChatClientSession modern({}, ChatClientSession::defaultStoreFactory());
  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.serverHost = QStringLiteral("127.0.0.1");
  cfg.serverPort = port;
  cfg.storeDir = tempPath(QStringLiteral("store-modern"));
  cfg.initialServiceId = room;
  cfg.pageLimit = 200;
  cfg.tlsOptions = plainTcpClientTls();
  modern.configure(cfg);
  QVERIFY2(modern.setIdentity(newUser, &error), qPrintable(error));
  QVERIFY(modern.connectToServer(&error));
  QTRY_COMPARE_WITH_TIMEOUT(modern.state(), ChatSessionState::Online, 15000);

  QVector<ChatMessage> modernHist;
  QVERIFY(modern.store()->loadHistory(room, 0, &modernHist, &error));
  QCOMPARE(modernHist.size(), 3);
  for (const auto& m : modernHist) QVERIFY(!m.sync);

  // 1) Новый → старый: живое сообщение уходит в старый клиент как обычный chat-message.
  QVERIFY2(modern.sendText(QStringLiteral("from new session"), &error),
    qPrintable(error));
  QTRY_COMPARE_WITH_TIMEOUT(modern.pendingOutboxCount(), 0, 10000);
  QTRY_VERIFY_WITH_TIMEOUT(legacy.countChatText(
    QStringLiteral("from new session"), false) == 1, 10000);
  for (const auto& m : legacy.chatMessages) {
    if (m.text == QStringLiteral("from new session")) {
      QVERIFY(!m.sync);
      QCOMPARE(m.author, subjectOf(newUser)); // сервер подставил subject автора
    }
  }

  // 2) Старый → новый: сырой старый chat-message приходит в сессию и пишется в store.
  ChatMessage oldMsg;
  oldMsg.id = QStringLiteral("legacy-live-1");
  oldMsg.serviceId = room;
  oldMsg.author = subjectOf(legacyUser);
  oldMsg.authorName = legacyUser.displayName;
  oldMsg.text = QStringLiteral("from legacy client");
  oldMsg.timestampMs = QDateTime::currentMSecsSinceEpoch();
  QVERIFY(legacy.sendRaw(0, ChatMessages::encode(oldMsg)));

  QTRY_VERIFY_WITH_TIMEOUT([&]() {
    QVector<ChatMessage> h;
    modern.store()->loadHistory(room, 0, &h);
    int n = 0;
    for (const auto& m : h) if (m.text == QStringLiteral("from legacy client")) ++n;
    return n == 1;
  }(), 10000);
  auto legacyOwnEchoCount = [&]() {
    int n = 0;
    for (const auto& m : legacy.chatMessages) {
      if (m.id == QStringLiteral("legacy-live-1")) ++n;
    }
    return n;
  };
  QTRY_VERIFY_WITH_TIMEOUT(legacyOwnEchoCount() >= 1, 10000);
  QCOMPARE(legacyOwnEchoCount(), 1);
  QTRY_VERIFY_WITH_TIMEOUT([&]() {
    QVector<ChatMessage> h;
    modern.store()->loadHistory(room, 0, &h);
    return h.size() == 5; // 3 seed + 2 живых, без дублей
  }(), 10000);

  // 3) Старый sync-request по-прежнему отдаёт снимок, включая сообщения нового клиента.
  const int sizeBeforeSecondSync = legacy.chatMessages.size();
  QVERIFY(legacy.sendRaw(1, CollabMessages::encodeSyncRequest(room,
    room + QStringLiteral("-chat"), 0)));
  QTRY_VERIFY_WITH_TIMEOUT([&]() {
    int newSyncCount = 0;
    for (int i = sizeBeforeSecondSync; i < legacy.chatMessages.size(); ++i) {
      if (legacy.chatMessages.at(i).sync) ++newSyncCount;
    }
    return newSyncCount >= 5;
  }(), 10000);
  bool syncHasNewMsg = false, syncHasLegacyMsg = false;
  for (int i = sizeBeforeSecondSync; i < legacy.chatMessages.size(); ++i) {
    const auto& m = legacy.chatMessages.at(i);
    if (m.sync && m.text == QStringLiteral("from new session")) syncHasNewMsg = true;
    if (m.sync && m.text == QStringLiteral("from legacy client")) syncHasLegacyMsg = true;
  }
  QVERIFY(syncHasNewMsg && syncHasLegacyMsg);

  // В примечании/отчёте: старый клиент здесь — прямой клиент старого протокола на
  // CollabNetworkService (те же wire-сообщения, каналы 0/1 и E2E, что CollabHostService
  // guest без Qt Widgets/DocumentsUI), совместимость на сервере CollabRoomCore.
  modern.logout();
  legacy.stop();
}

void TestChatClient::endpointRotationDeduplicatesAndAdvancesOnFailure() {
  const QString room = QString::fromLatin1(kRoomOpen);
  const ChatClientIdentity user = makeIdentity(81, QStringLiteral("EndpUser"));
  const PeerSessionInfo serverSession = makeFakeServerSession(104);
  FakeChatGateway* gw = nullptr;
  auto sched = std::make_shared<FakeChatScheduler>();
  ChatClientSession session(
    [&](const ChatClientIdentity&, const ChatClientConfig&) {
      auto p = std::make_unique<FakeChatGateway>(serverSession);
      p->connectShouldSucceed = false;
      gw = p.get();
      return std::unique_ptr<IChatNetworkGateway>(std::move(p));
    }, ChatClientSession::defaultStoreFactory(), sched);

  ChatClientConfig cfg;
  cfg.serverHost = QStringLiteral("fake.test");
  cfg.serverPort = 4242;
  cfg.serverHost = QStringLiteral("tcp://Primary.Example:7777/");
  cfg.serverPort = 7777;
  cfg.endpoints = {
    {QStringLiteral("primary.example"), 7777}, // дубль основного после нормализации
    {QStringLiteral("secondary.example"), 8888},
    {QStringLiteral("secondary.example"), 8888}, // дубль в endpoints
    {QStringLiteral("tertiary.example"), 9999},
  };
  cfg.initialServiceId = room;
  cfg.storeDir = tempPath(QStringLiteral("store-endpoints"));
  cfg.reconnectBaseDelayMs = 1000;
  cfg.reconnectMaxDelayMs = 30000;
  cfg.reconnectJitterRatio = 0.0;
  session.configure(cfg);
  QString error;
  QVERIFY(session.setIdentity(user, &error));

  QVERIFY(session.connectToServer());
  QCOMPARE(gw->connectCalls, 1);
  QCOMPARE(gw->attemptedHosts.value(0), QStringLiteral("Primary.Example:7777"));

  sched->advanceBy(1000);
  QCOMPARE(gw->connectCalls, 2);
  QCOMPARE(gw->attemptedHosts.value(1), QStringLiteral("secondary.example:8888"));

  sched->advanceBy(2000);
  QCOMPARE(gw->connectCalls, 3);
  QCOMPARE(gw->attemptedHosts.value(2), QStringLiteral("tertiary.example:9999"));

  // Дубли отброшены: четвёртая попытка возвращается к первому адресу, а не к дублю.
  sched->advanceBy(4000);
  QCOMPARE(gw->connectCalls, 4);
  QCOMPARE(gw->attemptedHosts.value(3), QStringLiteral("Primary.Example:7777"));
  QVERIFY(!sched->overflowed);
}

QTEST_MAIN(TestChatClient)
#include "test_chat_client.moc"
