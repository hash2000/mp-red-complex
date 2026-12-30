#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/link/i_peer_link.h"
#include "Libs/Net/protocol/handshake_frame.h"
#include "Libs/Net/session/peer_connection.h"
#include "Libs/Net/tcp/tcp_peer_link.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"

#include <QByteArray>
#include <QHostAddress>
#include <QSslCertificate>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <array>
#include <memory>
#include <set>
#include <vector>

namespace {

constexpr ChannelId kChannelControl = 0;
constexpr ChannelId kChannelDocument = 1;
constexpr int kConnectTimeoutMs = 10000;

QByteArray makeSeed(int tag) {
  QByteArray seed(64, '\0');
  for (int i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<char>((tag * 37 + i * 13 + 11) & 0xff);
  }
  return seed;
}

IdentityKeys makeKeys(int tag) {
  const auto keys = Identity::fromMasterSeed(makeSeed(tag));
  return keys.value_or(IdentityKeys{});
}

QString fixturePath(const QString& name) {
  return QStringLiteral(RED_TEST_TCP_FIXTURES_DIR "/") + name;
}

TransportConfig makeConfig(const IdentityKeys& keys, const QString& name,
    const QByteArray& appId = QByteArrayLiteral("redcomplex.tools"),
    const QStringList& features = {}, const QByteArray& roomPassword = {}) {
  TransportConfig config;
  config.appId = appId;
  config.displayName = name;
  config.appVersion = QStringLiteral("test-1");
  config.identity = Identity::createCard(keys, name);
  config.signTranscript = [keys](const QByteArray& transcript) {
    return Identity::sign(keys, transcript);
  };
  config.roomPassword = roomPassword;
  config.lanDiscovery = false;
  config.discoveryAnnounce = false;
  config.features = features;
  config.handshakeTimeoutMs = 5000;
  config.pingIntervalMs = 1000;
  config.idleTimeoutMs = 15000;
  return config;
}

QByteArray makeChannelFrameBody(ChannelId channel, const QByteArray& payload) {
  QByteArray header(4, '\0');
  header[0] = static_cast<char>(channel & 0xff);
  header[1] = static_cast<char>((channel >> 8) & 0xff);
  header[2] = static_cast<char>(Reliability::ReliableOrdered);
  header[3] = 0;
  return header + payload;
}

class RecordingListener : public IPeerTransportListener {
public:
  struct Message {
    PeerId peer;
    ChannelId channel = 0;
    QByteArray payload;
  };

  void onPeerDiscovered(const PeerInfo& peer) override {
    discovered.append(peer);
  }
  void onPeerLost(const PeerId& peer) override {
    lost.append(peer);
  }
  void onPeerConnected(const PeerSessionInfo& session) override {
    connected.append(session);
  }
  void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override {
    disconnected.append(peer);
    reasons.append(reason);
  }
  void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) override {
    openedPeers.append(peer);
    openedSpecs.append(channel);
  }
  void onMessage(const PeerId& peer, ChannelId channel,
      const QByteArray& payload) override {
    messages.append({ peer, channel, payload });
  }
  void onTransportError(const QString& context, const QString& message) override {
    errorContexts.append(context);
    errors.append(message);
  }

  int disconnectedCount(const PeerId& peer) const {
    int count = 0;
    for (const auto& id : disconnected) {
      if (id == peer) {
        ++count;
      }
    }
    return count;
  }

  bool hasMessage(const PeerId& peer, const QByteArray& payload,
      int channel = -1) const {
    for (const auto& m : messages) {
      if (m.peer == peer && m.payload == payload
          && (channel < 0 || m.channel == static_cast<ChannelId>(channel))) {
        return true;
      }
    }
    return false;
  }

  QVector<PeerInfo> discovered;
  QVector<PeerId> lost;
  QVector<PeerSessionInfo> connected;
  QVector<PeerId> disconnected;
  QVector<DisconnectReason> reasons;
  QVector<PeerId> openedPeers;
  QVector<ChannelSpec> openedSpecs;
  QVector<Message> messages;
  QStringList errorContexts;
  QStringList errors;
};

class LinkRecorder final : public IPeerLinkReceiver {
public:
  void onLinkData(const QByteArray& data) override {
    stream.append(data);
  }
  void onLinkClosed() override {
    closedCount++;
  }

  QByteArray stream;
  int closedCount = 0;
};

class ConnectionHostRecorder final : public PeerConnectionHost {
public:
  void onPeerConnected(PeerConnection& connection,
      const HandshakeMessage&) override {
    connectedPeers.append(connection.peerId());
  }
  void onPeerDisconnected(PeerConnection&, DisconnectReason reason) override {
    disconnectedCount++;
    lastReason = reason;
  }
  void onConnectionMessage(PeerConnection&, ChannelId channel,
      const QByteArray& payload) override {
    channels.append(channel);
    payloads.append(payload);
  }
  void onConnectionError(PeerConnection&, const QString& error) override {
    errors.append(error);
  }

  QVector<PeerId> connectedPeers;
  int disconnectedCount = 0;
  DisconnectReason lastReason = DisconnectReason::LocalRequest;
  QVector<ChannelId> channels;
  QVector<QByteArray> payloads;
  QStringList errors;
};

struct RawSocketPair {
  QTcpServer server;
  std::unique_ptr<QTcpSocket> client;
  QTcpSocket* accepted = nullptr;

  bool open() {
    if (!server.listen(QHostAddress::LocalHost, 0)) {
      return false;
    }
    client = std::make_unique<QTcpSocket>();
    client->connectToHost(QHostAddress::LocalHost, server.serverPort());
    if (!client->waitForConnected(3000)) {
      return false;
    }
    if (!server.waitForNewConnection(3000)) {
      return false;
    }
    accepted = server.nextPendingConnection();
    return accepted != nullptr;
  }
};

QSslCertificate loadCert(const QString& fileName) {
  const auto certs = QSslCertificate::fromPath(fixturePath(fileName), QSsl::Pem);
  return certs.isEmpty() ? QSslCertificate() : certs.first();
}

TcpTlsOptions serverTlsOptions() {
  TcpTlsOptions options;
  options.mode = TcpTlsMode::TlsRequired;
  options.serverCertificateFile = fixturePath(QStringLiteral("server1.pem"));
  options.serverPrivateKeyFile = fixturePath(QStringLiteral("server1.key"));
  return options;
}

TcpTlsOptions clientCaTlsOptions() {
  TcpTlsOptions options;
  options.mode = TcpTlsMode::TlsRequired;
  options.caCertificateFiles = { fixturePath(QStringLiteral("ca1.pem")) };
  return options;
}

} // namespace

class TestTcpTransport : public QObject {
  Q_OBJECT

private slots:
  void sanity_sslAndFixturesAvailable();
  void link_streamPartialCoalescedAndPreReceiverBuffer();
  void link_peerConnectionFramesAndMidFrameAbruptClose();
  void link_tooLargeBackpressureAndClosedStatuses();
  void handshake_validConnectAndChannels();
  void handshake_rejectsBadAuthAndChannels();
  void handshake_passwordOverrideAndFeatures();
  void multiClient_threeAndTenClientsIsolated();
  void clientReconnect_singleSessionAfterBreak();
  void duplicatePeerId_wrongCredentialsDoesNotKickExisting();
  void duplicatePeerId_sameKeysReplacesSessionSafely();
  void tls_caHandshakeAndEncryptedChat();
  void tls_wrongCaRejected();
  void tls_pinnedFingerprintCases();
  void tls_plainMismatchFailsCleanlyAndServerSurvives();
  void tls_allowInsecureDevExplicitClient();
  void lifecycle_lanDiscoveryNoOpAndRestart();
};

void TestTcpTransport::sanity_sslAndFixturesAvailable() {
  QVERIFY2(QSslSocket::supportsSsl(),
    "Сборка Qt без поддержки SSL или не найдена библиотека OpenSSL во время выполнения.");
  QVERIFY(!loadCert(QStringLiteral("server1.pem")).isNull());
  QVERIFY(!loadCert(QStringLiteral("server2.pem")).isNull());
  QVERIFY(!loadCert(QStringLiteral("ca1.pem")).isNull());
  QVERIFY(!loadCert(QStringLiteral("ca2.pem")).isNull());

  const QByteArray fp1 = TcpTlsOptions::certificateSha256Fingerprint(
    loadCert(QStringLiteral("server1.pem")));
  const QByteArray fp2 = TcpTlsOptions::certificateSha256Fingerprint(
    loadCert(QStringLiteral("server2.pem")));
  QCOMPARE(fp1.size(), 32);
  QCOMPARE(fp2.size(), 32);
  QVERIFY(fp1 != fp2);
  QCOMPARE(TcpTlsOptions::certificateSha256Fingerprint(QSslCertificate()).size(), 0);
}

void TestTcpTransport::link_streamPartialCoalescedAndPreReceiverBuffer() {
  RawSocketPair pair;
  QVERIFY(pair.open());

  TcpPeerLink linkB(std::unique_ptr<QTcpSocket>(pair.accepted));
  pair.accepted = nullptr;
  auto linkA = std::make_unique<TcpPeerLink>(std::move(pair.client));

  LinkRecorder recorderB;
  const QByteArray early = QByteArrayLiteral("early-stream-bytes-before-receiver");
  QCOMPARE(linkA->send(early), SendStatus::Ok);
  QTest::qWait(30);
  QCOMPARE(recorderB.stream.size(), 0);
  linkB.setReceiver(&recorderB);
  QTRY_COMPARE_WITH_TIMEOUT(recorderB.stream, early, 3000);

  const QByteArray f1 = HandshakeFrameCodec::encode(FrameType::Ping, QByteArray(128, '\x11'));
  const QByteArray f2 = HandshakeFrameCodec::encode(FrameType::Pong, QByteArray(300, '\x22'));
  const QByteArray f3 = HandshakeFrameCodec::encode(FrameType::ChannelData, QByteArray(2048, '\x33'));
  const QByteArray coalesced = f1 + f2 + f3;
  QCOMPARE(linkA->send(coalesced), SendStatus::Ok);
  QTRY_COMPARE_WITH_TIMEOUT(recorderB.stream, early + coalesced, 5000);

  QByteArray expected = early + coalesced;
  QByteArray tail;
  for (int i = 0; i < 20; ++i) {
    const QByteArray frame = HandshakeFrameCodec::encode(FrameType::ChannelData,
      QByteArray::number(i) + ':' + QByteArray(500 + i * 7, char('a' + i)));
    tail.append(frame);
  }
  int offset = 0;
  int step = 1;
  while (offset < tail.size()) {
    const int slice = qMin(step, tail.size() - offset);
    linkA->socket()->write(tail.mid(offset, slice));
    offset += slice;
    step = step % 41 + 1;
  }
  QTRY_COMPARE_WITH_TIMEOUT(recorderB.stream, expected + tail, 5000);

  QCOMPARE(linkB.send(QByteArray(TcpPeerLink::kMaxFrameBytes + 1, 'x')),
    SendStatus::TooLarge);
  QCOMPARE(linkB.pendingBytes(), linkB.socket()->bytesToWrite());
  linkB.close();
  linkB.close();
  QCOMPARE(recorderB.closedCount, 1);
  linkA->close();
  QCOMPARE(linkA->send(QByteArrayLiteral("after-close")), SendStatus::ChannelClosed);
  QTest::qWait(40);
  QCOMPARE(recorderB.closedCount, 1);
}

void TestTcpTransport::link_peerConnectionFramesAndMidFrameAbruptClose() {
  RawSocketPair pair;
  QVERIFY(pair.open());

  const auto keysA = makeKeys(101);
  const auto keysB = makeKeys(102);
  QVERIFY(keysA.isValid() && keysB.isValid());

  ConnectionHostRecorder hostA;
  ConnectionHostRecorder hostB;
  PeerConnection connA(makeConfig(keysA, QStringLiteral("A")), &hostA);
  PeerConnection connB(makeConfig(keysB, QStringLiteral("B")), &hostB);

  auto ownedA = std::make_unique<TcpPeerLink>(std::move(pair.client));
  TcpPeerLink* rawLinkA = ownedA.get();
  connA.setLink(std::move(ownedA));
  connB.setLink(std::make_unique<TcpPeerLink>(std::unique_ptr<QTcpSocket>(pair.accepted)));
  pair.accepted = nullptr;

  connA.startInitiator();
  connB.startResponder();
  QTRY_VERIFY_WITH_TIMEOUT(connA.isConnected() && connB.isConnected(), kConnectTimeoutMs);

  const QByteArray payloadA(900, 'Q');
  const QByteArray frameA = HandshakeFrameCodec::encode(FrameType::ChannelData,
    makeChannelFrameBody(kChannelDocument, payloadA));

  // Кадр пишется в сокет маленькими порциями с выходом в цикл событий — кадр не должен
  // приниматься раньше времени и не должен потеряться.
  int offset = 0;
  int writtenChunks = 0;
  while (offset < frameA.size()) {
    const int slice = qMin(7 + (offset % 19), frameA.size() - offset);
    rawLinkA->socket()->write(frameA.mid(offset, slice));
    offset += slice;
    ++writtenChunks;
    if (writtenChunks < 6) {
      QTest::qWait(2);
      QCOMPARE(hostB.payloads.size(), 0);
    }
  }

  const QByteArray payloadB1 = QByteArrayLiteral("coalesced-1");
  const QByteArray payloadB2 = QByteArrayLiteral("coalesced-2");
  const QByteArray frameB1 = HandshakeFrameCodec::encode(FrameType::ChannelData,
    makeChannelFrameBody(kChannelDocument, payloadB1));
  const QByteArray frameB2 = HandshakeFrameCodec::encode(FrameType::ChannelData,
    makeChannelFrameBody(kChannelDocument, payloadB2));
  rawLinkA->socket()->write(frameB1 + frameB2);

  QTRY_COMPARE_WITH_TIMEOUT(hostB.payloads.size(), 3, 5000);
  QCOMPARE(hostB.payloads.at(0), payloadA);
  QVERIFY(hostB.payloads.contains(payloadB1));
  QVERIFY(hostB.payloads.contains(payloadB2));

  // Обрыв посередине тела кадра: обе стороны получают закрытие ровно один раз.
  const QByteArray partialBody = makeChannelFrameBody(kChannelDocument, QByteArray(5000, 'P'));
  const QByteArray fullPartial = HandshakeFrameCodec::encode(FrameType::ChannelData, partialBody);
  const int cut = HandshakeFrameCodec::kHeaderSize + 120;
  rawLinkA->socket()->write(fullPartial.left(cut));
  QTest::qWait(10);
  rawLinkA->socket()->abort();

  QTRY_COMPARE_WITH_TIMEOUT(hostB.disconnectedCount, 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(hostA.disconnectedCount, 1, kConnectTimeoutMs);
  QTest::qWait(80);
  QCOMPARE(hostA.disconnectedCount, 1);
  QCOMPARE(hostB.disconnectedCount, 1);
  QVERIFY(!connA.isConnected());
  QVERIFY(!connB.isConnected());

  // Отдельный сырой линк: обрыв удалённым сокетом вызывает onLinkClosed ровно один раз.
  RawSocketPair rawPair;
  QVERIFY(rawPair.open());
  TcpPeerLink rawLink(std::unique_ptr<QTcpSocket>(rawPair.accepted));
  rawPair.accepted = nullptr;
  LinkRecorder rawRecorder;
  rawLink.setReceiver(&rawRecorder);
  rawPair.client->abort();
  QTRY_COMPARE_WITH_TIMEOUT(rawRecorder.closedCount, 1, 3000);
  QTest::qWait(50);
  QCOMPARE(rawRecorder.closedCount, 1);
  QVERIFY(!rawLink.isOpen());
}

void TestTcpTransport::link_tooLargeBackpressureAndClosedStatuses() {
  RawSocketPair pair;
  QVERIFY(pair.open());
  TcpPeerLink link(std::move(pair.client));

  // Ограничиваем чтение приёмной стороны, чтобы очередь записи гарантированно копилась.
  pair.accepted->setReadBufferSize(64 * 1024);

  QCOMPARE(link.pendingBytes(), link.socket()->bytesToWrite());
  const QByteArray tooBig(TcpPeerLink::kMaxFrameBytes + 1, 'x');
  QCOMPARE(link.send(tooBig), SendStatus::TooLarge);
  QCOMPARE(link.pendingBytes(), qint64(0));
  QVERIFY(link.isOpen());

  const QByteArray chunk(60000, 'W');
  bool backpressureSeen = false;
  SendStatus lastStatus = SendStatus::Ok;
  for (int i = 0; i < 20000; ++i) {
    lastStatus = link.send(chunk, Reliability::Unreliable);
    if (lastStatus == SendStatus::Backpressure) {
      backpressureSeen = true;
      break;
    }
    if (lastStatus != SendStatus::Ok) {
      break;
    }
  }
  QCOMPARE(lastStatus, SendStatus::Backpressure);
  QVERIFY(backpressureSeen);
  QVERIFY(!link.isOpen());
  QVERIFY(link.pendingBytes() <= TcpPeerLink::kMaxPendingWriteBytes + chunk.size());
  QCOMPARE(link.send(QByteArrayLiteral("x")), SendStatus::ChannelClosed);

  link.close();
  link.close();
}

void TestTcpTransport::handshake_validConnectAndChannels() {
  const auto serverKeys = makeKeys(201);
  const auto clientKeys = makeKeys(202);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  TcpPeerTransport client(false);
  RecordingListener serverListener;
  RecordingListener clientListener;
  server.setListener(&serverListener);
  client.setListener(&clientListener);

  auto serverConfig = makeConfig(serverKeys, QStringLiteral("Сервер"));
  auto clientConfig = makeConfig(clientKeys, QStringLiteral("Клиент"),
    QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
  serverConfig.features = { QStringLiteral("doc.text"), QStringLiteral("doc.extra") };
  serverConfig.listenPort = 0;

  QVERIFY(server.start(serverConfig));
  QVERIFY(client.start(clientConfig));
  QVERIFY(server.localPort() > 0);
  QCOMPARE(client.localPort(), quint16(0));
  QCOMPARE(server.localPeerId(), Identity::peerId(serverKeys.signPublicKey).toLatin1());
  QCOMPARE(client.localPeerId(), Identity::peerId(clientKeys.signPublicKey).toLatin1());
  QVERIFY(!server.isTlsActive() && !client.isTlsActive());

  PeerInfo target;
  target.id = QByteArray(); // пустой id при connectTo допускается
  target.address = QHostAddress::LocalHost;
  target.port = server.localPort();
  QVERIFY(client.connectTo(target));

  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);

  const PeerId serverId = server.localPeerId();
  const PeerId clientId = client.localPeerId();
  QCOMPARE(client.peers().first().id, serverId);
  QCOMPARE(server.peers().first().id, clientId);
  QCOMPARE(client.peers().first().features, QStringList({ QStringLiteral("doc.text") }));
  QCOMPARE(server.peers().first().displayName, QStringLiteral("Клиент"));
  QCOMPARE(server.peers().first().role, PeerRole::Guest);
  QCOMPARE(client.peers().first().role, PeerRole::Host);
  QVERIFY(server.peers().first().port != 0);
  QVERIFY(serverListener.openedSpecs.size() >= 4);
  for (const auto& spec : serverListener.openedSpecs) {
    QVERIFY(spec.maxPayloadBytes <= 256 * 1024);
  }

  IPeerChannel* docFromClient = client.channel(serverId, kChannelDocument);
  QVERIFY(docFromClient && docFromClient->isOpen());
  QCOMPARE(docFromClient->send(QByteArrayLiteral("привет с клиента")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(serverListener.hasMessage(clientId,
    QByteArrayLiteral("привет с клиента"), kChannelDocument), kConnectTimeoutMs);

  IPeerChannel* serverDoc = server.channel(clientId, kChannelDocument);
  QVERIFY(serverDoc && serverDoc->isOpen());
  QCOMPARE(serverDoc->send(QByteArrayLiteral("ответ сервера")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(clientListener.hasMessage(serverId,
    QByteArrayLiteral("ответ сервера"), kChannelDocument), kConnectTimeoutMs);

  // Канал presence (7, Unreliable по конфигу) передаётся поверх надёжного TCP.
  IPeerChannel* presence = client.channel(serverId, 7);
  QVERIFY(presence != nullptr);
  QCOMPARE(presence->send(QByteArrayLiteral("presence-ping")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(serverListener.hasMessage(clientId,
    QByteArrayLiteral("presence-ping"), 7), kConnectTimeoutMs);

  const TransportStats stats = client.stats();
  QVERIFY(stats.messagesSent >= 2 && stats.messagesReceived >= 1);

  client.disconnect(serverId, DisconnectReason::LocalRequest);
  QTRY_VERIFY_WITH_TIMEOUT(serverListener.disconnected.contains(clientId), 5000);
  server.stop();
  client.stop();
  QTest::qWait(20);
}

void TestTcpTransport::handshake_rejectsBadAuthAndChannels() {
  const auto serverKeys = makeKeys(211);
  const auto clientKeys = makeKeys(212);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  // Отсутствующий signTranscript или appId — start сразу возвращает false.
  {
    TcpPeerTransport client(false);
    auto bad = makeConfig(clientKeys, QStringLiteral("Bad"));
    bad.signTranscript = nullptr;
    QVERIFY(!client.start(bad));
    bad = makeConfig(clientKeys, QStringLiteral("Bad"));
    bad.appId.clear();
    QVERIFY(!client.start(bad));
    QVERIFY(!client.isRunning());
  }

  const auto runRejected = [&](const TransportConfig& serverCfg,
      const TransportConfig& clientCfg, const QString& overridePassword = QString()) {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    TcpPeerTransport client(false);
    RecordingListener serverListener;
    RecordingListener clientListener;
    server.setListener(&serverListener);
    client.setListener(&clientListener);
    QVERIFY(server.start(serverCfg));
    QVERIFY(client.start(clientCfg));
    const quint16 port = server.localPort();
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), port, overridePassword));
    QTRY_VERIFY_WITH_TIMEOUT(!clientListener.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(80);
    QVERIFY(client.peers().isEmpty());
    QVERIFY(server.peers().isEmpty());
    QVERIFY(serverListener.connected.isEmpty());
    QVERIFY(clientListener.connected.isEmpty());
    QVERIFY(serverListener.messages.isEmpty());
    QVERIFY(server.isRunning());
    server.stop();
    client.stop();
    QTest::qWait(20);
  };

  // Неверный пароль комнаты (через конфиг и через аргумент connectToHost).
  auto serverPass = makeConfig(serverKeys, QStringLiteral("Srv"), QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("secret"));
  auto clientBadPass = makeConfig(clientKeys, QStringLiteral("Cli"), QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("wrong"));
  runRejected(serverPass, clientBadPass);
  auto clientNoPass = makeConfig(clientKeys, QStringLiteral("Cli"), QByteArrayLiteral("redcomplex.tools"), {}, QByteArray());
  runRejected(serverPass, clientNoPass, QStringLiteral("also-wrong"));

  // Другой appId.
  auto clientOtherApp = makeConfig(clientKeys, QStringLiteral("Cli"), QByteArrayLiteral("other.app"));
  runRejected(makeConfig(serverKeys, QStringLiteral("Srv")), clientOtherApp);

  // Испорченная подпись карточки идентичности.
  auto clientTamperedCard = makeConfig(clientKeys, QStringLiteral("Cli"));
  clientTamperedCard.identity.signature = QByteArray(64, '\x01');
  runRejected(makeConfig(serverKeys, QStringLiteral("Srv")), clientTamperedCard);

  // Подпись транскрипта от чужого ключа (подделка владельца peerId).
  auto clientWrongSigner = makeConfig(clientKeys, QStringLiteral("Cli"));
  const IdentityKeys otherKeys = makeKeys(213);
  clientWrongSigner.signTranscript = [otherKeys](const QByteArray& t) {
    return Identity::sign(otherKeys, t);
  };
  runRejected(makeConfig(serverKeys, QStringLiteral("Srv")), clientWrongSigner);

  // Канал 1 с другим именем или другой надёжностью.
  QVector<ChannelSpec> baseChannels = {
    { 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
    { 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
  };
  auto serverChannels = makeConfig(serverKeys, QStringLiteral("Srv"));
  serverChannels.channels = baseChannels;

  auto clientChannelOtherName = makeConfig(clientKeys, QStringLiteral("Cli"));
  clientChannelOtherName.channels = baseChannels;
  clientChannelOtherName.channels[1].name = QStringLiteral("other-doc");
  runRejected(serverChannels, clientChannelOtherName);

  auto clientChannelOtherRel = makeConfig(clientKeys, QStringLiteral("Cli"));
  clientChannelOtherRel.channels = baseChannels;
  clientChannelOtherRel.channels[1].defaultReliability = Reliability::Unreliable;
  runRejected(serverChannels, clientChannelOtherRel);
}

void TestTcpTransport::handshake_passwordOverrideAndFeatures() {
  const auto serverKeys = makeKeys(221);
  const auto clientKeys = makeKeys(222);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    TcpPeerTransport client(false);
    RecordingListener serverListener;
    RecordingListener clientListener;
    server.setListener(&serverListener);
    client.setListener(&clientListener);

    auto serverCfg = makeConfig(serverKeys, QStringLiteral("Srv"),
      QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("room-pass"));
    auto clientCfg = makeConfig(clientKeys, QStringLiteral("Cli"),
      QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("stale-config-pass"));
    QVERIFY(server.start(serverCfg));
    QVERIFY(client.start(clientCfg));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort(),
      QStringLiteral("room-pass")));
    QTRY_VERIFY_WITH_TIMEOUT(server.peers().size() == 1 && client.peers().size() == 1,
      kConnectTimeoutMs);
    server.stop();
    client.stop();
    QTest::qWait(20);
  }

  const auto featureListClient = QStringList{ QStringLiteral("doc.text") };
  const auto featureListServer = QStringList{ QStringLiteral("doc.text"), QStringLiteral("collab.e2e.v1") };

  // Правило уровня CollabE2ESession::addPeer: пир без "collab.e2e.v1" отклоняется.
  const auto e2ePeerAccepted = [](const PeerSessionInfo& session) {
    return session.features.contains(QStringLiteral("collab.e2e.v1"))
      && session.identity.boxPublicKey.size() == 32;
  };

  // Сервер объявляет collab.e2e.v1, клиент — нет: пересечение без этой feature.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    TcpPeerTransport client(false);
    RecordingListener sl;
    RecordingListener cl;
    server.setListener(&sl);
    client.setListener(&cl);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"),
      QByteArrayLiteral("redcomplex.tools"), featureListServer)));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"),
      QByteArrayLiteral("redcomplex.tools"), featureListClient)));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
    QCOMPARE(client.peers().first().features, featureListClient);
    QCOMPARE(server.peers().first().features, featureListClient);
    QVERIFY(!e2ePeerAccepted(server.peers().first()));
    server.stop();
    client.stop();
    QTest::qWait(20);
  }

  // Оба объявляют collab.e2e.v1 — фича согласована и E2E принимает пира.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    TcpPeerTransport client(false);
    RecordingListener sl;
    RecordingListener cl;
    server.setListener(&sl);
    client.setListener(&cl);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"),
      QByteArrayLiteral("redcomplex.tools"), featureListServer)));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"),
      QByteArrayLiteral("redcomplex.tools"), featureListServer)));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
    QVERIFY(client.peers().first().features.contains(QStringLiteral("collab.e2e.v1")));
    QVERIFY(e2ePeerAccepted(server.peers().first()));
    server.stop();
    client.stop();
    QTest::qWait(20);
  }
}

void TestTcpTransport::multiClient_threeAndTenClientsIsolated() {
  const auto serverKeys = makeKeys(301);
  QVERIFY(serverKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  RecordingListener serverListener;
  server.setListener(&serverListener);
  auto serverCfg = makeConfig(serverKeys, QStringLiteral("Hub"));
  serverCfg.maxPeers = 32;
  QVERIFY(server.start(serverCfg));

  constexpr int kTotal = 10;
  std::vector<std::unique_ptr<TcpPeerTransport>> clients;
  std::vector<std::unique_ptr<RecordingListener>> listeners;
  std::vector<PeerId> ids;
  clients.reserve(kTotal);
  listeners.reserve(kTotal);
  for (int i = 0; i < kTotal; ++i) {
    const IdentityKeys keys = makeKeys(310 + i);
    QVERIFY(keys.isValid());
    ids.push_back(Identity::peerId(keys.signPublicKey).toLatin1());
    auto client = std::make_unique<TcpPeerTransport>(false);
    auto listener = std::make_unique<RecordingListener>();
    client->setListener(listener.get());
    QVERIFY(client->start(makeConfig(keys, QStringLiteral("C%1").arg(i))));
    clients.push_back(std::move(client));
    listeners.push_back(std::move(listener));
  }

  // Первые три: два через connectToHost, третий через connectTo с пустым peer.id.
  for (int i = 0; i < 2; ++i) {
    QVERIFY(clients[i]->connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  }
  PeerInfo byAddress;
  byAddress.address = QHostAddress::LocalHost;
  byAddress.port = server.localPort();
  QVERIFY(clients[2]->connectTo(byAddress));
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 3, kConnectTimeoutMs);
  for (int i = 0; i < 3; ++i) {
    QTRY_COMPARE_WITH_TIMEOUT(clients[i]->peers().size(), 1, kConnectTimeoutMs);
  }

  for (int i = 0; i < 3; ++i) {
    const QByteArray payload = QByteArray("hello-from-") + QByteArray::number(i);
    auto* ch = clients[i]->channel(server.localPeerId(), kChannelControl);
    QVERIFY(ch);
    QCOMPARE(ch->send(payload), SendStatus::Ok);
    QTRY_VERIFY_WITH_TIMEOUT(serverListener.hasMessage(ids.at(i), payload,
      kChannelControl), kConnectTimeoutMs);
  }

  // Сервер отправляет адресно конкретному пиру — другие этот пакет не получают.
  for (int i = 0; i < 3; ++i) {
    const QByteArray payload = QByteArray("direct-to-") + QByteArray::number(i);
    auto* ch = server.channel(ids.at(i), kChannelDocument);
    QVERIFY(ch);
    QCOMPARE(ch->send(payload), SendStatus::Ok);
  }
  for (int i = 0; i < 3; ++i) {
    QTRY_VERIFY_WITH_TIMEOUT(listeners[i]->hasMessage(server.localPeerId(),
      QByteArray("direct-to-") + QByteArray::number(i), kChannelDocument), kConnectTimeoutMs);
    for (int j = 0; j < 3; ++j) {
      if (j != i) {
        QVERIFY(!listeners[i]->hasMessage(server.localPeerId(),
          QByteArray("direct-to-") + QByteArray::number(j)));
      }
    }
  }
  QVERIFY(server.channel(QByteArray(32, '0'), kChannelControl) == nullptr);

  // Доводим до 10 одновременных клиентов.
  for (int i = 3; i < kTotal; ++i) {
    QVERIFY(clients[i]->connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  }
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), kTotal, 15000);
  for (int i = 3; i < kTotal; ++i) {
    QTRY_COMPARE_WITH_TIMEOUT(clients[i]->peers().size(), 1, kConnectTimeoutMs);
  }
  std::set<PeerId> distinct;
  for (const auto& p : server.peers()) {
    distinct.insert(p.id);
  }
  QCOMPARE(static_cast<int>(distinct.size()), kTotal);

  // Рассылка сервером всем 10 пирам.
  for (const auto& session : server.peers()) {
    auto* ch = server.channel(session.id, kChannelControl);
    QVERIFY(ch);
    QCOMPARE(ch->send(QByteArrayLiteral("broadcast-all")), SendStatus::Ok);
  }
  for (int i = 0; i < kTotal; ++i) {
    QTRY_VERIFY_WITH_TIMEOUT(listeners[i]->hasMessage(server.localPeerId(),
      QByteArrayLiteral("broadcast-all"), kChannelControl), kConnectTimeoutMs);
  }

  // Отключение одного клиента не ломает остальные 9.
  server.disconnect(ids.at(0), DisconnectReason::LocalRequest);
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), kTotal - 1, kConnectTimeoutMs);
  QTRY_VERIFY_WITH_TIMEOUT(clients[0]->peers().isEmpty(), kConnectTimeoutMs);
  for (int i = 1; i < kTotal; ++i) {
    QCOMPARE(clients[i]->peers().size(), 1);
    const QByteArray afterPayload = QByteArray("after-drop-") + QByteArray::number(i);
    auto* ch = clients[i]->channel(server.localPeerId(), kChannelDocument);
    QVERIFY(ch);
    QCOMPARE(ch->send(afterPayload), SendStatus::Ok);
  }
  for (int i = 1; i < kTotal; ++i) {
    QTRY_VERIFY_WITH_TIMEOUT(serverListener.hasMessage(ids.at(i),
      QByteArray("after-drop-") + QByteArray::number(i), kChannelDocument), kConnectTimeoutMs);
  }
  QVERIFY(server.isRunning());
  QCOMPARE(server.localPort() > 0, true);

  for (auto& c : clients) {
    c->stop();
  }
  server.stop();
  QTest::qWait(30);
}

void TestTcpTransport::clientReconnect_singleSessionAfterBreak() {
  const auto serverKeys = makeKeys(401);
  const auto clientKeys = makeKeys(402);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  TcpPeerTransport client(false);
  RecordingListener sl;
  RecordingListener cl;
  server.setListener(&sl);
  client.setListener(&cl);
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
  QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
  const quint16 port = server.localPort();
  const QString host = QStringLiteral("127.0.0.1");

  QVERIFY(client.connectToHost(host, port));
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);

  // Разрыв с серверной стороны — клиент видит пустой список пиров.
  server.disconnect(client.localPeerId(), DisconnectReason::LocalRequest);
  QTRY_VERIFY_WITH_TIMEOUT(client.peers().isEmpty(), kConnectTimeoutMs);
  QTRY_VERIFY_WITH_TIMEOUT(server.peers().isEmpty(), kConnectTimeoutMs);

  // Повторные быстрые connectToHost не порождают параллельных инициаторов.
  QVERIFY(client.connectToHost(host, port));
  QVERIFY(client.connectToHost(host, port));
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTest::qWait(80);
  QCOMPARE(client.peers().size(), 1);
  QCOMPARE(server.peers().size(), 1);
  QCOMPARE(cl.connected.size(), 2);

  // Повторный вызов для уже подключённой цели — no-op.
  QVERIFY(client.connectToHost(host, port));
  QTest::qWait(60);
  QCOMPARE(client.peers().size(), 1);
  QCOMPARE(cl.connected.size(), 2);

  auto* ch = client.channel(server.localPeerId(), kChannelDocument);
  QVERIFY(ch);
  QCOMPARE(ch->send(QByteArrayLiteral("after-reconnect")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(sl.hasMessage(client.localPeerId(),
    QByteArrayLiteral("after-reconnect")), kConnectTimeoutMs);

  // Полный stop и повторный start клиентского транспорта.
  client.stop();
  server.stop();
  QTest::qWait(30);
  QVERIFY(!client.isRunning() && client.localPort() == 0);
  QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
  QVERIFY(server.localPort() > 0);
  QVERIFY(client.connectToUrl(QStringLiteral("tcp://127.0.0.1:%1").arg(server.localPort())));
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  client.stop();
  server.stop();
  QTest::qWait(30);
}

void TestTcpTransport::duplicatePeerId_wrongCredentialsDoesNotKickExisting() {
  const auto serverKeys = makeKeys(501);
  const auto keysK = makeKeys(502);
  const auto attackerKeys = makeKeys(503);
  QVERIFY(serverKeys.isValid() && keysK.isValid() && attackerKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  RecordingListener sl;
  server.setListener(&sl);
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"),
    QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("real-pass"))));

  TcpPeerTransport clientA(false);
  RecordingListener al;
  clientA.setListener(&al);
  QVERIFY(clientA.start(makeConfig(keysK, QStringLiteral("ClientA"),
    QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("real-pass"))));
  QVERIFY(clientA.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(clientA.peers().size(), 1, kConnectTimeoutMs);
  const PeerId idK = clientA.localPeerId();

  // 1) Злоумышленник с тем же peerId (карточка K), но неверным паролем.
  {
    TcpPeerTransport wrongPassClient(false);
    RecordingListener wl;
    wrongPassClient.setListener(&wl);
    QVERIFY(wrongPassClient.start(makeConfig(keysK, QStringLiteral("EvilPass"),
      QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("wrong-pass"))));
    QVERIFY(wrongPassClient.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!wl.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(80);
    wrongPassClient.stop();
  }

  // 2) Злоумышленник с карточкой K, но подписью транскрипта чужим ключом.
  {
    TcpPeerTransport forgedClient(false);
    RecordingListener fl;
    forgedClient.setListener(&fl);
    auto forgedCfg = makeConfig(keysK, QStringLiteral("Forged"),
      QByteArrayLiteral("redcomplex.tools"), {}, QByteArrayLiteral("real-pass"));
    forgedCfg.signTranscript = [attackerKeys](const QByteArray& transcript) {
      return Identity::sign(attackerKeys, transcript);
    };
    QVERIFY(forgedClient.start(forgedCfg));
    QVERIFY(forgedClient.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!fl.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(80);
    forgedClient.stop();
  }

  QTest::qWait(50);
  QCOMPARE(server.peers().size(), 1);
  QCOMPARE(server.peers().first().id, idK);
  QCOMPARE(clientA.peers().size(), 1);
  QCOMPARE(sl.disconnectedCount(idK), 0);
  QCOMPARE(al.disconnectedCount(idK), 0);

  // Живая сессия A продолжает принимать и передавать данные.
  auto* ch = clientA.channel(server.localPeerId(), kChannelDocument);
  QVERIFY(ch);
  QCOMPARE(ch->send(QByteArrayLiteral("A-still-alive")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(sl.hasMessage(idK, QByteArrayLiteral("A-still-alive")), kConnectTimeoutMs);

  clientA.stop();
  server.stop();
  QTest::qWait(30);
}

void TestTcpTransport::duplicatePeerId_sameKeysReplacesSessionSafely() {
  const auto serverKeys = makeKeys(511);
  const IdentityKeys keysK = makeKeys(512);
  QVERIFY(serverKeys.isValid() && keysK.isValid());
  const PeerId idK = Identity::peerId(keysK.signPublicKey).toLatin1();

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  RecordingListener sl;
  server.setListener(&sl);
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));

  TcpPeerTransport clientA(false);
  TcpPeerTransport clientB(false);
  RecordingListener al;
  RecordingListener bl;
  clientA.setListener(&al);
  clientB.setListener(&bl);
  QVERIFY(clientA.start(makeConfig(keysK, QStringLiteral("ClientA"))));
  QVERIFY(clientB.start(makeConfig(keysK, QStringLiteral("ClientB"))));

  QVERIFY(clientA.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(clientA.peers().size(), 1, kConnectTimeoutMs);
  QCOMPARE(server.peers().first().displayName, QStringLiteral("ClientA"));

  // B с теми же ключами K проходит полную проверку подписи и вытесняет A.
  QVERIFY(clientB.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  QTRY_VERIFY_WITH_TIMEOUT(server.peers().size() == 1
    && server.peers().first().displayName == QStringLiteral("ClientB"), kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(clientB.peers().size(), 1, kConnectTimeoutMs);
  QTRY_VERIFY_WITH_TIMEOUT(clientA.peers().isEmpty(), kConnectTimeoutMs);
  QTRY_VERIFY_WITH_TIMEOUT(!al.disconnected.isEmpty(), kConnectTimeoutMs);

  // Отработали события закрытия старого сокета A на сервере.
  QTest::qWait(100);
  QCOMPARE(server.peers().size(), 1);
  QCOMPARE(server.peers().first().id, idK);
  QCOMPARE(server.peers().first().displayName, QStringLiteral("ClientB"));
  QCOMPARE(sl.disconnectedCount(idK), 0);

  // Новая сессия B работает после полного закрытия сокета A и прокрутки цикла событий.
  auto* bDoc = clientB.channel(server.localPeerId(), kChannelDocument);
  QVERIFY(bDoc);
  QCOMPARE(bDoc->send(QByteArrayLiteral("from-B")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(sl.hasMessage(idK, QByteArrayLiteral("from-B"), kChannelDocument),
    kConnectTimeoutMs);

  auto* serverToB = server.channel(idK, kChannelDocument);
  QVERIFY(serverToB);
  QCOMPARE(serverToB->send(QByteArrayLiteral("to-B-only")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(bl.hasMessage(server.localPeerId(),
    QByteArrayLiteral("to-B-only"), kChannelDocument), kConnectTimeoutMs);
  QVERIFY(!al.hasMessage(server.localPeerId(), QByteArrayLiteral("to-B-only")));
  QCOMPARE(sl.disconnectedCount(idK), 0);

  clientB.stop();
  clientA.stop();
  server.stop();
  QTest::qWait(30);
}

void TestTcpTransport::tls_caHandshakeAndEncryptedChat() {
  QVERIFY2(QSslSocket::supportsSsl(), "OpenSSL не поддерживается");
  const auto serverKeys = makeKeys(601);
  const auto clientKeys = makeKeys(602);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  server.setTlsOptions(serverTlsOptions());
  TcpPeerTransport client(false);
  client.setTlsOptions(clientCaTlsOptions());

  RecordingListener sl;
  RecordingListener cl;
  server.setListener(&sl);
  client.setListener(&cl);
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("TlsSrv"))));
  QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("TlsCli"))));
  QVERIFY(server.isTlsActive());
  QVERIFY(client.isTlsActive());

  // Подключаемся по имени localhost (SNI + SAN DNS:localhost) и по IP в другом тесте.
  QVERIFY(client.connectToHost(QStringLiteral("localhost"), server.localPort()));
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);

  const QByteArray message = QStringLiteral("Секретный чат через TLS 🔒").toUtf8() + QByteArray(12000, '\x7f');
  auto* ch = client.channel(server.localPeerId(), kChannelDocument);
  QVERIFY(ch);
  QCOMPARE(ch->send(message), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(sl.hasMessage(client.localPeerId(), message, kChannelDocument),
    kConnectTimeoutMs);

  auto* sch = server.channel(client.localPeerId(), kChannelControl);
  QVERIFY(sch);
  QCOMPARE(sch->send(QByteArrayLiteral("encrypted-ack")), SendStatus::Ok);
  QTRY_VERIFY_WITH_TIMEOUT(cl.hasMessage(server.localPeerId(),
    QByteArrayLiteral("encrypted-ack"), kChannelControl), kConnectTimeoutMs);

  client.stop();
  server.stop();
  QTest::qWait(20);
}

void TestTcpTransport::tls_wrongCaRejected() {
  QVERIFY(QSslSocket::supportsSsl());
  const auto serverKeys = makeKeys(611);
  const auto clientKeys = makeKeys(612);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  server.setTlsOptions(serverTlsOptions());
  TcpPeerTransport client(false);
  TcpTlsOptions badCa = clientCaTlsOptions();
  badCa.caCertificateFiles = { fixturePath(QStringLiteral("ca2.pem")) };
  client.setTlsOptions(badCa);

  RecordingListener sl;
  RecordingListener cl;
  server.setListener(&sl);
  client.setListener(&cl);
  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("TlsSrv"))));
  QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("TlsCli"))));

  QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  QTRY_VERIFY_WITH_TIMEOUT(!cl.errors.isEmpty(), kConnectTimeoutMs);
  QTest::qWait(150);

  QVERIFY(client.peers().isEmpty());
  QVERIFY(server.peers().isEmpty());
  QVERIFY(cl.connected.isEmpty());
  QVERIFY(sl.connected.isEmpty());
  QVERIFY(cl.messages.isEmpty() && sl.messages.isEmpty());
  QVERIFY(server.isRunning());
  QCOMPARE(cl.disconnected.size(), 0);

  client.stop();
  server.stop();
  QTest::qWait(20);
}

void TestTcpTransport::tls_pinnedFingerprintCases() {
  QVERIFY(QSslSocket::supportsSsl());
  const auto serverKeys = makeKeys(621);
  const auto clientKeys = makeKeys(622);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  const QByteArray pin1 = TcpTlsOptions::certificateSha256Fingerprint(
    loadCert(QStringLiteral("server1.pem")));
  const QByteArray pin2 = TcpTlsOptions::certificateSha256Fingerprint(
    loadCert(QStringLiteral("server2.pem")));

  // 1) Raw 32 байта pin + доверенный CA1 — успешное подключение и обмен данными.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    server.setTlsOptions(serverTlsOptions());
    TcpPeerTransport client(false);
    TcpTlsOptions tls = clientCaTlsOptions();
    tls.pinnedServerCertSha256 = pin1;
    client.setTlsOptions(tls);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);
    client.stop();
    server.stop();
    QTest::qWait(20);
  }

  // 2) Pin как hex (64 символа) БЕЗ доверенного CA — pin-only проверка самоподписанного/своего сервера.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    server.setTlsOptions(serverTlsOptions());
    TcpPeerTransport client(false);
    TcpTlsOptions tls;
    tls.mode = TcpTlsMode::TlsRequired;
    tls.pinnedServerCertSha256 = pin1.toHex();
    client.setTlsOptions(tls);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
    QVERIFY(client.connectToUrl(QStringLiteral("tls://localhost:%1").arg(server.localPort())));
    QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
    QVERIFY(client.isTlsActive());
    client.stop();
    server.stop();
    QTest::qWait(20);
  }

  // 3) Неверный pin (sha256 сертификата server2), хотя CA1 доверен — отказ и ни одного байта приложения.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    server.setTlsOptions(serverTlsOptions());
    TcpPeerTransport client(false);
    TcpTlsOptions tls = clientCaTlsOptions();
    tls.pinnedServerCertSha256 = pin2;
    client.setTlsOptions(tls);
    RecordingListener sl;
    RecordingListener cl;
    server.setListener(&sl);
    client.setListener(&cl);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!cl.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(150);
    QVERIFY(client.peers().isEmpty() && server.peers().isEmpty());
    QVERIFY(cl.connected.isEmpty() && sl.connected.isEmpty());
    QVERIFY(sl.messages.isEmpty() && cl.messages.isEmpty());
    client.stop();
    server.stop();
    QTest::qWait(20);
  }

  // 4) Неверный pin из 32 байт 0x11 без CA — тоже строго отклоняется.
  {
    TcpPeerTransport server(true);
    server.setBindAddress(QHostAddress::LocalHost);
    server.setTlsOptions(serverTlsOptions());
    TcpPeerTransport client(false);
    TcpTlsOptions tls;
    tls.mode = TcpTlsMode::TlsRequired;
    tls.pinnedServerCertSha256 = QByteArray(32, '\x11');
    client.setTlsOptions(tls);
    RecordingListener sl;
    RecordingListener cl;
    server.setListener(&sl);
    client.setListener(&cl);
    QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
    QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
    QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!cl.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(100);
    QVERIFY(client.peers().isEmpty() && server.peers().isEmpty());
    QVERIFY(sl.connected.isEmpty());
    client.stop();
    server.stop();
    QTest::qWait(20);
  }
}

void TestTcpTransport::tls_plainMismatchFailsCleanlyAndServerSurvives() {
  QVERIFY(QSslSocket::supportsSsl());
  const auto serverKeys = makeKeys(631);
  const auto plainClientKeys = makeKeys(632);
  const auto tlsClientKeys = makeKeys(633);
  QVERIFY(serverKeys.isValid() && plainClientKeys.isValid() && tlsClientKeys.isValid());

  // Часть A: Plain-клиент ломится на TLS-сервер, затем валидный TLS-клиент подключается.
  {
    TcpPeerTransport tlsServer(true);
    tlsServer.setBindAddress(QHostAddress::LocalHost);
    tlsServer.setTlsOptions(serverTlsOptions());
    QVERIFY(tlsServer.start(makeConfig(serverKeys, QStringLiteral("TlsSrv"))));
    RecordingListener serverListener;
    tlsServer.setListener(&serverListener);

    TcpPeerTransport plainClient(false);
    RecordingListener plainListener;
    plainClient.setListener(&plainListener);
    QVERIFY(plainClient.start(makeConfig(plainClientKeys, QStringLiteral("PlainCli"))));
    QVERIFY(plainClient.connectToHost(QStringLiteral("127.0.0.1"), tlsServer.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!plainListener.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(120);
    QVERIFY(plainClient.peers().isEmpty() && tlsServer.peers().isEmpty());
    QVERIFY(plainListener.connected.isEmpty() && serverListener.connected.isEmpty());
    QVERIFY(tlsServer.isRunning());
    plainClient.stop();
    QTest::qWait(30);

    TcpPeerTransport validTlsClient(false);
    validTlsClient.setTlsOptions(clientCaTlsOptions());
    RecordingListener validListener;
    validTlsClient.setListener(&validListener);
    QVERIFY(validTlsClient.start(makeConfig(tlsClientKeys, QStringLiteral("GoodTls"))));
    QVERIFY(validTlsClient.connectToHost(QStringLiteral("127.0.0.1"), tlsServer.localPort()));
    QTRY_COMPARE_WITH_TIMEOUT(tlsServer.peers().size(), 1, kConnectTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(validTlsClient.peers().size(), 1, kConnectTimeoutMs);
    validTlsClient.stop();
    tlsServer.stop();
    QTest::qWait(30);
  }

  // Часть B: TLS-клиент ломится на Plain-сервер, затем валидный Plain-клиент подключается.
  {
    TcpPeerTransport plainServer(true);
    plainServer.setBindAddress(QHostAddress::LocalHost);
    QVERIFY(plainServer.start(makeConfig(serverKeys, QStringLiteral("PlainSrv"))));
    RecordingListener serverListener;
    plainServer.setListener(&serverListener);

    TcpPeerTransport tlsClient(false);
    tlsClient.setTlsOptions(clientCaTlsOptions());
    RecordingListener tlsListener;
    tlsClient.setListener(&tlsListener);
    QVERIFY(tlsClient.start(makeConfig(tlsClientKeys, QStringLiteral("TlsCli"))));
    QVERIFY(tlsClient.connectToHost(QStringLiteral("127.0.0.1"), plainServer.localPort()));
    QTRY_VERIFY_WITH_TIMEOUT(!tlsListener.errors.isEmpty(), kConnectTimeoutMs);
    QTest::qWait(120);
    QVERIFY(tlsClient.peers().isEmpty() && plainServer.peers().isEmpty());
    QVERIFY(tlsListener.connected.isEmpty() && serverListener.connected.isEmpty());
    QVERIFY(plainServer.isRunning());
    tlsClient.stop();
    QTest::qWait(30);

    TcpPeerTransport validPlainClient(false);
    RecordingListener validListener;
    validPlainClient.setListener(&validListener);
    QVERIFY(validPlainClient.start(makeConfig(plainClientKeys, QStringLiteral("GoodPlain"))));
    QVERIFY(validPlainClient.connectToHost(QStringLiteral("127.0.0.1"), plainServer.localPort()));
    QTRY_COMPARE_WITH_TIMEOUT(plainServer.peers().size(), 1, kConnectTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(validPlainClient.peers().size(), 1, kConnectTimeoutMs);
    validPlainClient.stop();
    plainServer.stop();
    QTest::qWait(30);
  }
}

void TestTcpTransport::tls_allowInsecureDevExplicitClient() {
  QVERIFY(QSslSocket::supportsSsl());
  const auto serverKeys = makeKeys(641);
  const auto clientKeys = makeKeys(642);
  QVERIFY(serverKeys.isValid() && clientKeys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  server.setTlsOptions(serverTlsOptions());

  TcpPeerTransport client(false);
  TcpTlsOptions tls;
  tls.mode = TcpTlsMode::TlsRequired;
  tls.allowInsecureDev = true; // без CA и без pin — только явный dev
  client.setTlsOptions(tls);

  QVERIFY(server.start(makeConfig(serverKeys, QStringLiteral("Srv"))));
  QVERIFY(client.start(makeConfig(clientKeys, QStringLiteral("Cli"))));
  QVERIFY(client.connectToHost(QStringLiteral("127.0.0.1"), server.localPort()));
  QTRY_COMPARE_WITH_TIMEOUT(client.peers().size(), 1, kConnectTimeoutMs);
  QTRY_COMPARE_WITH_TIMEOUT(server.peers().size(), 1, kConnectTimeoutMs);

  // На сервере allowInsecureDev переводит транспорт в PlainTcp с предупреждением.
  TcpPeerTransport insecureServer(true);
  insecureServer.setBindAddress(QHostAddress::LocalHost);
  TcpTlsOptions srvTls = serverTlsOptions();
  srvTls.allowInsecureDev = true;
  insecureServer.setTlsOptions(srvTls);
  QVERIFY(insecureServer.start(makeConfig(makeKeys(643), QStringLiteral("DevSrv"))));
  QVERIFY(insecureServer.isRunning());
  QVERIFY(!insecureServer.isTlsActive());
  insecureServer.stop();

  client.stop();
  server.stop();
  QTest::qWait(20);
}

void TestTcpTransport::lifecycle_lanDiscoveryNoOpAndRestart() {
  const auto keys = makeKeys(651);
  QVERIFY(keys.isValid());

  TcpPeerTransport server(true);
  server.setBindAddress(QHostAddress::LocalHost);
  RecordingListener sl;
  server.setListener(&sl);
  QVERIFY(server.start(makeConfig(keys, QStringLiteral("Srv"))));
  const quint16 firstPort = server.localPort();
  QVERIFY(firstPort > 0);

  server.setLanDiscoveryEnabled(true);
  QVERIFY(server.discoveredPeers().isEmpty());
  QVERIFY(sl.discovered.isEmpty());

  PeerInfo loopbackPeer;
  loopbackPeer.address = QHostAddress::LocalHost;
  loopbackPeer.port = firstPort;
  QVERIFY(!server.connectTo(loopbackPeer));
  server.disconnect(QByteArray(32, 'f'), DisconnectReason::LocalRequest);
  QVERIFY(server.peers().isEmpty());

  server.stop();
  QVERIFY(!server.isRunning());
  QCOMPARE(server.localPort(), quint16(0));
  server.stop();

  QVERIFY(server.start(makeConfig(keys, QStringLiteral("Srv"))));
  QVERIFY(server.localPort() > 0);
  QVERIFY(server.discoveredPeers().isEmpty());
  server.stop();
  QTest::qWait(20);
}

QTEST_MAIN(TestTcpTransport)
#include "test_tcp_transport.moc"
