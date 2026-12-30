#include "collab_room_server.h"

#include "Libs/CollabRoomStore/sqlcipher_room_store.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/e2e/collab_e2e_session.h"
#if defined(REDCOMPLEX_WITH_GNS)
#include "Libs/Net/gns/gns_peer_transport.h"
#endif
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/nat/nat_port_mapper.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <utility>

namespace {

constexpr int kChannelControl = 0;

QByteArray randomBytes(int count) {
  QByteArray bytes(count, Qt::Uninitialized);
  const qsizetype words = count / static_cast<int>(sizeof(quint32));
  QRandomGenerator::system()->fillRange(
    reinterpret_cast<quint32*>(bytes.data()), words);
  return bytes;
}

bool writeSecretFile(const QString& path, const QByteArray& data, QString* error) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()
    || !file.commit()) {
    if (error) {
      *error = QStringLiteral("Не удалось сохранить ключевой файл: %1").arg(path);
    }
    return false;
  }
  if (!QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
    qWarning() << "CollabRoom: could not set owner-only permissions on" << path;
  }
  return true;
}

bool isHexString(const QByteArray& value) {
  if (value.isEmpty()) {
    return false;
  }
  for (const char c : value) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      return false;
    }
  }
  return true;
}

} // namespace

struct CollabRoomServer::Private : public IPeerTransportListener {
  CollabRoomServer* q = nullptr;
  Options options;
  std::unique_ptr<SqlCipherRoomStore> store;
  std::unique_ptr<CollabE2ESession> e2eSession;
  std::unique_ptr<CollabRoomCore> core;
  std::unique_ptr<IPeerTransport> transport;
  std::unique_ptr<NatPortMapper> natMapper;
  QTimer* tickTimer = nullptr;
  QTimer* natTimer = nullptr;
  IdentityKeys keys;
  QHash<PeerId, IdentityCard> sessionCards;
  QSet<PeerId> connectedPeers;
  QString password;
  bool running = false;
  TransportFactory transportFactory;

  explicit Private(CollabRoomServer* owner, const Options& o)
    : q(owner), options(o) {}

  ~Private() override {
    keys.wipe();
  }

  QString canonicalSelfHex() const {
    return QString::fromLatin1(normalizePeerId(transport ? transport->localPeerId()
      : QByteArray(options.name.toUtf8())));
  }

  QString resolveDbKeyHex(QString* error) const {
    if (!options.dbKeyHex.trimmed().isEmpty()) {
      const QByteArray hex = options.dbKeyHex.trimmed().toLatin1();
      if (!isHexString(hex)) {
        if (error) {
          *error = QStringLiteral("COLLAB_ROOM_DB_KEY должен быть hex-строкой ключа.");
        }
        return {};
      }
      return QString::fromLatin1(hex);
    }
    const QString path = options.dbKeyFile.isEmpty()
      ? QDir(options.dataDir).filePath(QStringLiteral("db.key"))
      : options.dbKeyFile;
    QFile existing(path);
    if (existing.exists()) {
      if (!existing.open(QIODevice::ReadOnly)) {
        if (error) {
          *error = QStringLiteral("Не удалось прочитать --db-key-file: %1").arg(path);
        }
        return {};
      }
      const QByteArray hex = existing.readAll().trimmed();
      if (!isHexString(hex)) {
        if (error) {
          *error = QStringLiteral("Файл ключа БД содержит не-hex данные: %1").arg(path);
        }
        return {};
      }
      return QString::fromLatin1(hex);
    }
    const QByteArray hex = randomBytes(32).toHex();
    if (!writeSecretFile(path, hex + QByteArray("\n"), error)) {
      return {};
    }
    return QString::fromLatin1(hex);
  }

  bool ensureIdentity(QString* error) {
    const QString path = options.keyFile.isEmpty()
      ? QDir(options.dataDir).filePath(QStringLiteral("server.seed"))
      : options.keyFile;
    QFile existing(path);
    QByteArray seed;
    if (existing.exists()) {
      if (!existing.open(QIODevice::ReadOnly)) {
        if (error) {
          *error = QStringLiteral("Не удалось прочитать --key-file: %1").arg(path);
        }
        return false;
      }
      QByteArray raw = existing.readAll();
      QByteArray trimmed = raw.trimmed();
      if (raw.size() == 32) {
        seed = raw;
      }
      else if (trimmed.size() == 64 && isHexString(trimmed)) {
        seed = QByteArray::fromHex(trimmed);
      }
      if (seed.size() != 32) {
        if (error) {
          *error = QStringLiteral("Файл ключа сервера должен содержать 32 байта seed (или 64 hex): %1")
            .arg(path);
        }
        return false;
      }
    }
    else {
      seed = randomBytes(32);
      if (!writeSecretFile(path, seed, error)) {
        return false;
      }
    }
    const auto derived = Identity::fromMasterSeed(seed, error);
    if (!derived || !derived->isValid()) {
      if (error && error->isEmpty()) {
        *error = QStringLiteral("Не удалось вывести IdentityKeys из seed сервера.");
      }
      return false;
    }
    keys = *derived;
    return true;
  }

  // IPeerTransportListener:
  void onPeerConnected(const PeerSessionInfo& session) override {
    if (!e2eSession) {
      return;
    }
    if (!e2eSession->addPeer(session)) {
      qWarning() << "CollabRoom: peer without mandatory E2E disconnected:" << session.id;
      if (transport) {
        transport->disconnect(session.id, DisconnectReason::ProtocolError);
      }
      return;
    }
    connectedPeers.insert(session.id);
    sessionCards.insert(session.id, session.identity);
    qInfo() << "CollabRoom: клиент подключён, peerId=" << session.id;
    if (core) {
      core->onPeerConnected(session);
    }
  }

  void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override {
    qInfo() << "CollabRoom: клиент отключён, peerId=" << peer
      << "reason=" << static_cast<int>(reason);
    connectedPeers.remove(peer);
    sessionCards.remove(peer);
    if (e2eSession) {
      e2eSession->removePeer(peer);
    }
    if (core) {
      core->onPeerDisconnected(peer);
    }
  }

  void onMessage(const PeerId& peer, ChannelId channel,
    const QByteArray& payload) override {
    if (!e2eSession || !core) {
      return;
    }
    const auto body = e2eSession->decryptIncoming(peer, channel, payload);
    if (!body) {
      return;
    }
    core->handleMessage(peer, channel, *body);
  }

  void onTransportError(const QString& context, const QString& message) override {
    qWarning() << "CollabRoom transport error:" << context << message;
  }

  bool startTransport(QString* error) {
    const QString transportKind = options.transport.trimmed().toLower();
    if (transportFactory) {
      transport = transportFactory();
      if (!transport) {
        if (error) {
          *error = QStringLiteral("Фабрика транспорта вернула пустой транспорт.");
        }
        return false;
      }
    }
    else if (transportKind == QLatin1String("tcp")) {
      auto tcp = std::make_unique<TcpPeerTransport>(true);
      const QHostAddress bindAddr = options.bindAddress.trimmed().isEmpty()
        ? QHostAddress(QHostAddress::Any) : QHostAddress(options.bindAddress.trimmed());
      if (bindAddr.isNull()) {
        if (error) {
          *error = QStringLiteral("Некорректный адрес привязки --bind: %1").arg(options.bindAddress);
        }
        return false;
      }
      tcp->setBindAddress(bindAddr);
      TcpTlsOptions tls;
      if (options.insecureDev) {
        tls.mode = TcpTlsMode::PlainTcp;
        tls.allowInsecureDev = true;
        qWarning() << "ВНИМАНИЕ: TCP без TLS (--insecure-dev) разрешён только для локальной разработки!";
      }
      else {
        if (options.tlsCertFile.trimmed().isEmpty()
          || options.tlsKeyFile.trimmed().isEmpty()) {
          if (error) {
            *error = QStringLiteral("Для TCP с TLS укажите --tls-cert и --tls-key (или явно --insecure-dev для локальной разработки).");
          }
          return false;
        }
        tls.mode = TcpTlsMode::TlsRequired;
        tls.serverCertificateFile = options.tlsCertFile;
        tls.serverPrivateKeyFile = options.tlsKeyFile;
      }
      tcp->setTlsOptions(tls);
      transport = std::move(tcp);
    }
    else if (transportKind == QLatin1String("gns")) {
#if defined(REDCOMPLEX_WITH_GNS)
      transport = std::make_unique<GnsPeerTransport>();
#else
      if (error) {
        *error = QStringLiteral("Сборка CollabRoom выполнена без GNS: укажите --transport tcp.");
      }
      return false;
#endif
    }
    else {
      if (error) {
        *error = QStringLiteral("Неизвестный транспорт '%1': допустимо gns или tcp.").arg(options.transport);
      }
      return false;
    }

    e2eSession = std::make_unique<CollabE2ESession>(
      std::make_shared<IdentityCollabCrypto>(keys),
      [this](const PeerId& peer, ChannelId channel, const QByteArray& bytes,
        QString* sendError) -> bool {
        if (!transport) {
          return false;
        }
        auto* ch = transport->channel(peer, channel);
        if (!ch || ch->send(bytes) != SendStatus::Ok) {
          if (sendError) {
            *sendError = QStringLiteral("Ошибка отправки в транспорт.");
          }
          return false;
        }
        return true;
      });

    TransportConfig config;
    config.appId = QByteArrayLiteral("redcomplex.tools");
    config.displayName = options.name;
    config.role = PeerRole::Host;
    config.listenPort = options.port;
    const bool tcpMode = transportKind == QLatin1String("tcp");
    config.lanDiscovery = tcpMode ? false : options.discovery;
    config.discoveryAnnounce = tcpMode ? false : options.discovery;
    config.roomPassword = password.toUtf8();
    config.channels = CollabDefaults::defaultChannelSpecs();
    config.features = CollabDefaults::defaultCollabFeatures();
    config.capabilities.insert(QStringLiteral("collab.server"), true);
    config.identity = Identity::createCard(keys, options.name);
    auto sharedKeys = std::make_shared<IdentityKeys>(keys);
    config.signTranscript = [sharedKeys](const QByteArray& transcript) {
      return Identity::sign(*sharedKeys, transcript);
    };
    config.maxPeers = static_cast<quint32>(qBound(2, options.maxPeers, 256));

    transport->setListener(this);
    if (!transport->start(config)) {
      if (error) {
        *error = QStringLiteral("Транспорт %1 не запустился на порту %2")
          .arg(transportKind, QString::number(options.port));
      }
      transport.reset();
      return false;
    }
    e2eSession->setGroupAuthority(true);

    if (options.upnp && transportKind == QLatin1String("gns")) {
      natMapper = std::make_unique<NatPortMapper>(q);
      const quint16 p = transport->localPort();
      natMapper->startMapping(p, p);
      natTimer = new QTimer(q);
      natTimer->setInterval(20 * 60 * 1000);
      QObject::connect(natTimer, &QTimer::timeout, q, [this] {
        if (natMapper && transport && transport->isRunning()) {
          natMapper->startMapping(transport->localPort(), transport->localPort());
        }
      });
      natTimer->start();
    }
    return true;
  }

  void stopAll() {
    if (tickTimer) {
      tickTimer->stop();
    }
    if (natTimer) {
      natTimer->stop();
    }
    if (natMapper) {
      natMapper->removeMapping();
    }
    if (core) {
      core->flushAll(nullptr);
    }
    core.reset();
    if (transport) {
      transport->setListener(nullptr);
      transport->stop();
      transport.reset();
    }
    e2eSession.reset();
    natMapper.reset();
    if (store) {
      store->close();
    }
    store.reset();
    connectedPeers.clear();
    sessionCards.clear();
    running = false;
  }
};

CollabRoomServer::CollabRoomServer(const Options& options, QObject* parent)
  : QObject(parent)
  , d(std::make_unique<Private>(this, options)) {
}

CollabRoomServer::~CollabRoomServer() {
  stop();
}

void CollabRoomServer::setTransportFactory(TransportFactory factory) {
  d->transportFactory = std::move(factory);
}

bool CollabRoomServer::start(QString* error) {
  if (d->running) {
    return true;
  }
  if (d->options.dataDir.trimmed().isEmpty()) {
    if (error) {
      *error = QStringLiteral("Пустой --data-dir.");
    }
    return false;
  }
  const QString dataDir = QDir(d->options.dataDir).absolutePath();
  d->options.dataDir = dataDir;
  QDir().mkpath(dataDir);

  if (!d->ensureIdentity(error)) {
    d->stopAll();
    return false;
  }
  const QString keyHex = d->resolveDbKeyHex(error);
  if (keyHex.isEmpty()) {
    d->stopAll();
    return false;
  }

  if (!d->options.roomPasswordFile.isEmpty()) {
    QFile pf(d->options.roomPasswordFile);
    if (!pf.open(QIODevice::ReadOnly)) {
      if (error) {
        *error = QStringLiteral("Не удалось прочитать --room-password-file: %1")
          .arg(d->options.roomPasswordFile);
      }
      d->stopAll();
      return false;
    }
    d->password = QString::fromUtf8(pf.readAll()).trimmed();
  }

  d->store = std::make_unique<SqlCipherRoomStore>();
  if (!d->store->open(QDir(dataDir).filePath(QStringLiteral("room.db")), keyHex, error)) {
    d->stopAll();
    return false;
  }

  CollabRoomCoreConfig coreConfig;
  coreConfig.serverPeerIdHex = QString::fromLatin1(normalizePeerId(Identity::peerId(
    d->keys.signPublicKey).toLatin1()));
  coreConfig.serverName = d->options.name;
  coreConfig.maxPeers = d->options.maxPeers;
  coreConfig.maxParticipants = d->options.maxParticipants;

  CollabRoomCallbacks callbacks;
  callbacks.sendToPeer = [this](const PeerId& peer, ChannelId channel,
    const QByteArray& payload) {
    if (d->e2eSession) {
      d->e2eSession->send(peer, channel, payload, nullptr);
    }
  };
  callbacks.isPeerConnected = [this](const PeerId& peer) {
    return d->connectedPeers.contains(peer);
  };
  callbacks.userHashForPeer = [this](const PeerId& peer) {
    return d->sessionCards.value(peer).userHash;
  };
  callbacks.subjectForPeer = [this](const PeerId& peer) {
    const QString hash = d->sessionCards.value(peer).userHash;
    if (!hash.isEmpty()) {
      return QStringLiteral("user:") + hash;
    }
    return QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer));
  };

  // e2eSession создаётся в startTransport до core, поэтому транспорт поднимем
  // до initialize — входящие сообщения до подключения клиентов не приходят.
  if (!d->startTransport(error)) {
    d->stopAll();
    return false;
  }
  coreConfig.serverPeerIdHex = QString::fromLatin1(d->transport->localPeerId());
  d->core = std::make_unique<CollabRoomCore>(coreConfig, d->store.get(), callbacks);
  if (!d->core->initialize(error)) {
    d->stopAll();
    return false;
  }
  if (!d->core->applyConfigFile(d->options.configFile, error)) {
    d->stopAll();
    return false;
  }
  if (!d->options.importFile.isEmpty()
    && !d->core->applyConfigFile(d->options.importFile, error)) {
    d->stopAll();
    return false;
  }
  d->core->flushAll(error);

  d->tickTimer = new QTimer(this);
  d->tickTimer->setInterval(200);
  QObject::connect(d->tickTimer, &QTimer::timeout, this, [this] {
    if (d->core) {
      d->core->tick();
    }
  });
  d->tickTimer->start();

  d->running = true;
  const quint16 port = d->transport->localPort();
  const QString peerHex = QString::fromLatin1(d->transport->localPeerId());
  // Статусные файлы позволяют клиенту/оператору узнать фактический порт и сводку.
  QSaveFile portFile(QDir(dataDir).filePath(QStringLiteral("port")));
  if (portFile.open(QIODevice::WriteOnly)) {
    portFile.write(QByteArray::number(port));
    portFile.commit();
  }
  QSaveFile statusFile(QDir(dataDir).filePath(QStringLiteral("status.json")));
  if (statusFile.open(QIODevice::WriteOnly)) {
    statusFile.write(statusJson().toUtf8());
    statusFile.commit();
  }
  QByteArray line = "COLLAB_ROOM_READY port=" + QByteArray::number(port)
    + " peerId=" + peerHex.toLatin1() + " pid="
    + QByteArray::number(QCoreApplication::applicationPid()) + "\n";
  fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stdout);
  fflush(stdout);
  return true;
}

void CollabRoomServer::stop() {
  if (!d->running && !d->store && !d->transport) {
    return;
  }
  d->stopAll();
}

bool CollabRoomServer::isRunning() const {
  return d->running;
}

quint16 CollabRoomServer::localPort() const {
  return d->transport ? d->transport->localPort() : 0;
}

QByteArray CollabRoomServer::localPeerIdHex() const {
  return d->transport ? d->transport->localPeerId() : QByteArray();
}

QString CollabRoomServer::statusJson() const {
  if (!d->core) {
    return QStringLiteral("{}");
  }
  QJsonObject summary = d->core->statusSummary();
  summary.insert(QStringLiteral("transport"), d->options.transport);
  summary.insert(QStringLiteral("port"), static_cast<int>(localPort()));
  summary.insert(QStringLiteral("upnpMapped"), d->natMapper
    && d->natMapper->isMapped());
  return QString::fromUtf8(QJsonDocument(summary).toJson(QJsonDocument::Compact));
}

QString CollabRoomServer::execCommand(const QString& commandLine, QString* reply) {
  const QString trimmed = commandLine.trimmed();
  QString out;
  if (trimmed == QLatin1String("status")) {
    out = statusJson();
    if (d->running) {
      QByteArray bytes = "STATUS " + out.toUtf8() + "\n";
      fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
      fflush(stdout);
    }
  }
  else if (trimmed == QLatin1String("reload")) {
    QString error;
    bool ok = d->core && (d->options.configFile.isEmpty()
      || d->core->applyConfigFile(d->options.configFile, &error));
    if (ok && d->core && !d->options.importFile.isEmpty()) {
      ok = d->core->applyConfigFile(d->options.importFile, &error);
    }
    if (ok && d->core) {
      d->core->flushAll(&error);
      d->core->broadcastCatalog();
    }
    out = ok ? QStringLiteral("{\"ok\":true}") : QJsonDocument(QJsonObject{
      { QStringLiteral("ok"), false },
      { QStringLiteral("error"), error }
    }).toJson(QJsonDocument::Compact);
  }
  else if (trimmed == QLatin1String("quit") || trimmed == QLatin1String("exit")) {
    stop();
    emit quitRequested();
    return QStringLiteral("{\"quit\":true}");
  }
  else {
    out = QStringLiteral("{\"commands\":[\"status\",\"reload\",\"quit\"]}");
  }
  if (reply) {
    *reply = out;
  }
  return out;
}
