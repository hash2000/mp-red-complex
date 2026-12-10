#include <QtTest/QtTest>

#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/discovery/lan_discovery.h"
#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/protocol/handshake.h"
#include "Libs/Net/protocol/handshake_frame.h"
#include "Libs/Net/relay/relay_server.h"
#include "Libs/Net/relay/relay_transport.h"

#ifdef REDCOMPLEX_WITH_GNS
#include "Libs/Net/gns/gns_peer_transport.h"
#include "Libs/Net/gns/gns_runtime.h"
#endif

#include <QJsonDocument>

namespace {

QByteArray makeSeed(quint8 start) {
	QByteArray seed(64, '\0');
	for (int index = 0; index < seed.size(); index++) {
		seed[index] = static_cast<char>((start + index) & 0xff);
	}
	return seed;
}

quint16 randomDiscoveryPort() {
	return static_cast<quint16>(QRandomGenerator::global()->bounded(41000, 60000));
}

TransportConfig makeConfig(const IdentityKeys& keys, const QString& name,
	const QByteArray& appId, const QStringList& features,
	const QString& roomPassword = {}) {
	TransportConfig config;
	config.appId = appId;
	config.displayName = name;
	config.appVersion = QStringLiteral("test");
	config.identity = Identity::createCard(keys, name);
	config.signTranscript = [keys](const QByteArray& transcript) {
		return Identity::sign(keys, transcript);
	};
	config.channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
	};
	config.features = features;
	config.roomPassword = roomPassword.toUtf8();
	return config;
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
		Q_UNUSED(peer);
		Q_UNUSED(channel);
		openedChannels++;
	}

	void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) override {
		messages.append({ peer, channel, payload });
	}

	void onTransportError(const QString& context, const QString& message) override {
		Q_UNUSED(context);
		errors.append(message);
	}

	QVector<PeerInfo> discovered;
	QVector<PeerId> lost;
	QVector<PeerSessionInfo> connected;
	QVector<PeerId> disconnected;
	QVector<DisconnectReason> reasons;
	QVector<Message> messages;
	QStringList errors;
	int openedChannels = 0;
};

} // namespace

class TestNet : public QObject {
	Q_OBJECT

private slots:
	void testFrame_RoundTrip();
	void testFrame_RejectsBrokenData();
	void testHandshake_VerifiesTranscript();
	void testHandshake_RejectsPeerIdMismatch();
	void testTransport_ConnectsAndExchangesMessages();
	void testTransport_IntersectsFeatures();
	void testTransport_RejectsWrongAppId();
	void testTransport_RequiresRoomPassword();
	void testTransport_AcceptsRoomPassword();
	void testTransport_RejectsTooLargePayload();
	void testTransport_DisconnectsRemote();
	void testDiscovery_FindsPeer();
	void testDiscovery_FiltersAppId();
	void testRelay_ConnectsAndExchangesMessages();
#ifdef REDCOMPLEX_WITH_GNS
	void testGns_PeerIdIdentity();
	void testGns_P2PListen();
	void testGns_ConnectsOverLocalhost();
	void testGns_ConnectsByAddressWithoutPeerId();
#endif
};

void TestNet::testFrame_RoundTrip() {
	const auto frame = HandshakeFrameCodec::encode(FrameType::Hello,
		QByteArrayLiteral("{\"a\":1}"), 1, 3);
	QCOMPARE(frame.left(4), QByteArrayLiteral("RCN1"));

	QString error;
	const auto decoded = HandshakeFrameCodec::decode(frame, &error);
	QVERIFY2(decoded.has_value(), qPrintable(error));
	QCOMPARE(decoded->type, FrameType::Hello);
	QCOMPARE(decoded->major, quint16(1));
	QCOMPARE(decoded->minor, quint16(3));
	QCOMPARE(decoded->body, QByteArrayLiteral("{\"a\":1}"));
}

void TestNet::testFrame_RejectsBrokenData() {
	QString error;
	QVERIFY(!HandshakeFrameCodec::decode(QByteArrayLiteral("RCN1"), &error).has_value());

	auto frame = HandshakeFrameCodec::encode(FrameType::Ping, {});
	frame[0] = 'X';
	QVERIFY(!HandshakeFrameCodec::decode(frame, &error).has_value());

	frame = HandshakeFrameCodec::encode(FrameType::Ping, {});
	frame.chop(1);
	QVERIFY(!HandshakeFrameCodec::decode(frame, &error).has_value());

	const auto oversized = HandshakeFrameCodec::encode(FrameType::Hello,
		QByteArray(HandshakeFrameCodec::kMaxBodySize + 1, 'x'));
	QVERIFY(!HandshakeFrameCodec::decode(oversized, &error).has_value());
}

void TestNet::testHandshake_VerifiesTranscript() {
	const auto keys = Identity::fromMasterSeed(makeSeed(1));
	QVERIFY(keys.has_value());

	const auto config = makeConfig(*keys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") },
		QStringLiteral("secret"));

	QString error;
	const auto nonce = QByteArray(16, '\x07');
	const auto helloBytes = Handshake::buildHello(config,
		QStringLiteral("session-1"), nonce, &error);
	QVERIFY2(!helloBytes.isEmpty(), qPrintable(error));

	const auto frame = HandshakeFrameCodec::decode(helloBytes, &error);
	QVERIFY2(frame.has_value(), qPrintable(error));

	const auto hello = Handshake::parse(frame->body, false, &error);
	QVERIFY2(hello.has_value(), qPrintable(error));
	QCOMPARE(hello->peerId,
		Identity::peerId(config.identity.signPublicKey).toLatin1());

	QVERIFY(Handshake::verify(*hello, Handshake::helloTranscript(*hello),
		QByteArrayLiteral("secret"), &error));

	// Неверный пароль комнаты.
	QVERIFY(!Handshake::verify(*hello, Handshake::helloTranscript(*hello),
		QByteArrayLiteral("wrong"), &error));

	// Подпись не сходится, если изменить транскрипт.
	auto transcript = Handshake::helloTranscript(*hello);
	transcript += "\n!";
	QVERIFY(!Handshake::verify(*hello, transcript, QByteArrayLiteral("secret"), &error));
}

void TestNet::testHandshake_RejectsPeerIdMismatch() {
	const auto keys = Identity::fromMasterSeed(makeSeed(2));
	QVERIFY(keys.has_value());

	const auto config = makeConfig(*keys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });

	QString error;
	const auto helloBytes = Handshake::buildHello(config, QStringLiteral("s"),
		QByteArray(16, '\x01'), &error);
	const auto frame = HandshakeFrameCodec::decode(helloBytes, &error);
	QVERIFY(frame.has_value());

	auto hello = Handshake::parse(frame->body, false, &error);
	QVERIFY(hello.has_value());

	hello->peerId = QByteArray(32, '0');
	QString verifyError;
	QVERIFY(!Handshake::verify(*hello, Handshake::helloTranscript(*hello), {}, &verifyError));
	QVERIFY(verifyError.contains(QStringLiteral("peerId")));
}

void TestNet::testTransport_ConnectsAndExchangesMessages() {
	LoopbackNetwork network;

	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(3));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(4));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") })));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("redcomplex.tools"),
		{ QStringLiteral("doc.text"), QStringLiteral("media.voice") })));

	const auto peers = alice.discoveredPeers();
	QCOMPARE(peers.size(), 1);
	QCOMPARE(peers.first().id, bob.localPeerId());

	QVERIFY(alice.connectTo(peers.first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	QCOMPARE(aliceListener.connected.first().id, bob.localPeerId());
	QCOMPARE(aliceListener.connected.first().displayName, QStringLiteral("Борис"));
	QCOMPARE(aliceListener.connected.first().features,
		QStringList{ QStringLiteral("doc.text") });
	QCOMPARE(bobListener.connected.first().id, alice.localPeerId());

	QVERIFY(aliceListener.openedChannels >= 2);
	QVERIFY(bobListener.openedChannels >= 2);

	auto* aliceDocument = alice.channel(bob.localPeerId(), 1);
	QVERIFY(aliceDocument);
	QVERIFY(aliceDocument->isOpen());
	QCOMPARE(aliceDocument->send(QByteArrayLiteral("привет")), SendStatus::Ok);

	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 5000);
	QCOMPARE(bobListener.messages.first().channel, quint16(1));
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("привет"));

	auto* bobDocument = bob.channel(alice.localPeerId(), 1);
	QVERIFY(bobDocument);
	QCOMPARE(bobDocument->send(QByteArrayLiteral("ответ")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.messages.size() == 1, 5000);
	QCOMPARE(aliceListener.messages.first().payload, QByteArrayLiteral("ответ"));
}

void TestNet::testTransport_IntersectsFeatures() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(5));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(6));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"),
		{ QStringLiteral("a"), QStringLiteral("b") })));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"),
		{ QStringLiteral("b"), QStringLiteral("c") })));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1, 5000);
	QCOMPARE(aliceListener.connected.first().features, QStringList{ QStringLiteral("b") });
}

void TestNet::testTransport_RejectsWrongAppId() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(7));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(8));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("redcomplex.tools"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("redcomplex.game"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceListener.disconnected.isEmpty(), 5000);
	QCOMPARE(aliceListener.reasons.last(), DisconnectReason::HandshakeFailed);
	QVERIFY(!aliceListener.errors.isEmpty());
}

void TestNet::testTransport_RequiresRoomPassword() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(9));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(10));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {}, QStringLiteral("other"))));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceListener.disconnected.isEmpty(), 5000);
	QCOMPARE(aliceListener.reasons.last(), DisconnectReason::HandshakeFailed);
}

void TestNet::testTransport_AcceptsRoomPassword() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(11));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(12));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {}, QStringLiteral("secret"))));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);
	QVERIFY(aliceListener.errors.isEmpty());
}

void TestNet::testTransport_RejectsTooLargePayload() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(13));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(14));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	alice.setListener(&aliceListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1, 5000);

	auto* control = alice.channel(bob.localPeerId(), 0);
	QVERIFY(control);
	QCOMPARE(control->maxPayloadBytes(), quint32(64 * 1024));
	QCOMPARE(control->send(QByteArray(64 * 1024 + 1, 'x')), SendStatus::TooLarge);
}

void TestNet::testTransport_DisconnectsRemote() {
	LoopbackNetwork network;
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(15));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(16));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	LoopbackTransport alice(&network);
	LoopbackTransport bob(&network);
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	QVERIFY(alice.start(makeConfig(*aliceKeys, QStringLiteral("Алиса"),
		QByteArrayLiteral("app"), {})));
	QVERIFY(bob.start(makeConfig(*bobKeys, QStringLiteral("Борис"),
		QByteArrayLiteral("app"), {})));

	QVERIFY(alice.connectTo(alice.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 5000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);
	QVERIFY(alice.peers().isEmpty());
}

void TestNet::testDiscovery_FindsPeer() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(31));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(32));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	const auto aliceId = Identity::peerId(aliceKeys->signPublicKey).toLatin1();
	const auto bobId = Identity::peerId(bobKeys->signPublicKey).toLatin1();
	const quint16 discoveryPort = randomDiscoveryPort();

	LanDiscovery alice;
	LanDiscovery bob;

	LanDiscoveryConfig aliceConfig;
	aliceConfig.appId = QByteArrayLiteral("redcomplex.tools");
	aliceConfig.peerId = aliceId;
	aliceConfig.displayName = QStringLiteral("Alice");
	aliceConfig.appVersion = QStringLiteral("test");
	aliceConfig.listenPort = 41001;
	aliceConfig.port = discoveryPort;
	aliceConfig.announceIntervalMs = 100;
	aliceConfig.peerTimeoutMs = 800;

	LanDiscoveryConfig bobConfig = aliceConfig;
	bobConfig.peerId = bobId;
	bobConfig.displayName = QStringLiteral("Bob");
	bobConfig.listenPort = 42002;

	QVector<PeerInfo> seenByAlice;
	QVector<PeerId> lostByAlice;
	aliceConfig.onPeerDiscovered = [&seenByAlice](const PeerInfo& peer) {
		seenByAlice.append(peer);
	};
	aliceConfig.onPeerLost = [&lostByAlice](const PeerId& peer) {
		lostByAlice.append(peer);
	};

	QString error;
	QVERIFY2(alice.start(aliceConfig, &error), qPrintable(error));
	QVERIFY2(bob.start(bobConfig, &error), qPrintable(error));

	QTRY_VERIFY_WITH_TIMEOUT(!alice.peers().isEmpty() && !bob.peers().isEmpty(), 5000);

	const auto peer = alice.peers().first();
	QCOMPARE(peer.id, bobId);
	QCOMPARE(peer.displayName, QStringLiteral("Bob"));
	QCOMPARE(peer.port, quint16(42002));
	QVERIFY(!peer.address.isNull());
	QVERIFY(!seenByAlice.isEmpty());

	bob.stop();
	QTRY_VERIFY_WITH_TIMEOUT(alice.peers().isEmpty(), 3000);
	QVERIFY(!lostByAlice.isEmpty());

	alice.stop();
}

void TestNet::testDiscovery_FiltersAppId() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(33));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(34));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	const quint16 discoveryPort = randomDiscoveryPort();

	LanDiscovery alice;
	LanDiscovery bob;

	LanDiscoveryConfig aliceConfig;
	aliceConfig.appId = QByteArrayLiteral("redcomplex.tools");
	aliceConfig.peerId = Identity::peerId(aliceKeys->signPublicKey).toLatin1();
	aliceConfig.displayName = QStringLiteral("Alice");
	aliceConfig.listenPort = 41003;
	aliceConfig.port = discoveryPort;
	aliceConfig.announceIntervalMs = 100;
	aliceConfig.peerTimeoutMs = 800;

	LanDiscoveryConfig bobConfig = aliceConfig;
	bobConfig.appId = QByteArrayLiteral("redcomplex.game.looter");
	bobConfig.peerId = Identity::peerId(bobKeys->signPublicKey).toLatin1();
	bobConfig.displayName = QStringLiteral("Bob");
	bobConfig.listenPort = 42004;

	QString error;
	QVERIFY2(alice.start(aliceConfig, &error), qPrintable(error));
	QVERIFY2(bob.start(bobConfig, &error), qPrintable(error));

	QTest::qWait(800);
	QVERIFY(alice.peers().isEmpty());
	QVERIFY(bob.peers().isEmpty());

	alice.stop();
	bob.stop();
}

void TestNet::testRelay_ConnectsAndExchangesMessages() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(35));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(36));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	RelayServer server;
	QVERIFY(server.start(0));
	QVERIFY(server.port() != 0);

	RelayTransport alice;
	RelayTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	aliceConfig.relayPort = server.port();
	bobConfig.relayPort = server.port();
	aliceConfig.lanDiscovery = false;
	bobConfig.lanDiscovery = false;

	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));
	QTRY_VERIFY_WITH_TIMEOUT(alice.isRegistered() && bob.isRegistered(), 5000);

	PeerInfo peer;
	peer.id = bob.localPeerId();
	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 5000);

	auto* channel = alice.channel(bob.localPeerId(), 1);
	QVERIFY(channel);
	QCOMPARE(channel->send(QByteArrayLiteral("relay")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 5000);
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("relay"));

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 5000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);

	server.stop();
}

#ifdef REDCOMPLEX_WITH_GNS
void TestNet::testGns_PeerIdIdentity() {
	const auto keys = Identity::fromMasterSeed(makeSeed(23));
	QVERIFY(keys.has_value());
	const auto peerId = Identity::peerId(keys->signPublicKey).toLatin1();

	SteamNetworkingIdentity identity;
	QVERIFY(gnsIdentityFromPeerId(peerId, &identity));

	int length = 0;
	const auto* bytes = identity.GetGenericBytes(length);
	QVERIFY(bytes);
	QCOMPARE(length, 16);
	QCOMPARE(QByteArray(reinterpret_cast<const char*>(bytes), length),
		QByteArray::fromHex(peerId));

	QVERIFY(!gnsIdentityFromPeerId(QByteArrayLiteral("not-a-valid-peer-id"), &identity));
	QVERIFY(!gnsIdentityFromPeerId(QByteArrayLiteral("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"),
		&identity));
}

void TestNet::testGns_P2PListen() {
	const auto keys = Identity::fromMasterSeed(makeSeed(24));
	QVERIFY(keys.has_value());

	GnsPeerTransport transport;
	auto config = makeConfig(*keys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	config.enableP2P = true;
	config.lanDiscovery = false;

	QVERIFY(transport.start(config));
	QVERIFY(transport.isP2PListening());
	QVERIFY(transport.localPort() != 0);
	transport.stop();
	QVERIFY(!transport.isP2PListening());
}

void TestNet::testGns_ConnectsOverLocalhost() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(21));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(22));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	GnsPeerTransport alice;
	GnsPeerTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	const quint16 discoveryPort = randomDiscoveryPort();
	aliceConfig.discoveryPort = discoveryPort;
	bobConfig.discoveryPort = discoveryPort;
	aliceConfig.discoveryIntervalMs = 100;
	bobConfig.discoveryIntervalMs = 100;
	aliceConfig.discoveryTimeoutMs = 1000;
	bobConfig.discoveryTimeoutMs = 1000;
	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));
	QVERIFY(alice.localPort() != 0);
	QVERIFY(bob.localPort() != 0);

	QTRY_VERIFY_WITH_TIMEOUT(alice.discoveredPeers().size() == 1, 5000);
	const auto peer = alice.discoveredPeers().first();
	QCOMPARE(peer.id, bob.localPeerId());
	QCOMPARE(peer.port, bob.localPort());
	QVERIFY(!peer.address.isNull());

	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 15000);

	auto* channel = alice.channel(bob.localPeerId(), 1);
	QVERIFY(channel);
	QCOMPARE(channel->send(QByteArrayLiteral("gns")), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(bobListener.messages.size() == 1, 10000);
	QCOMPARE(bobListener.messages.first().payload, QByteArrayLiteral("gns"));

	alice.disconnect(bob.localPeerId(), DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(!bobListener.disconnected.isEmpty(), 10000);
	QCOMPARE(bobListener.reasons.last(), DisconnectReason::RemoteRequest);
}

void TestNet::testGns_ConnectsByAddressWithoutPeerId() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(25));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(26));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	GnsPeerTransport alice;
	GnsPeerTransport bob;
	RecordingListener aliceListener;
	RecordingListener bobListener;
	alice.setListener(&aliceListener);
	bob.setListener(&bobListener);

	auto aliceConfig = makeConfig(*aliceKeys, QStringLiteral("Alice"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	auto bobConfig = makeConfig(*bobKeys, QStringLiteral("Bob"),
		QByteArrayLiteral("redcomplex.tools"), { QStringLiteral("doc.text") });
	aliceConfig.lanDiscovery = false;
	bobConfig.lanDiscovery = false;
	QVERIFY(alice.start(aliceConfig));
	QVERIFY(bob.start(bobConfig));

	// Так делает collab join: адрес известен, peerId узнаётся из рукопожатия.
	PeerInfo peer;
	peer.address = QHostAddress::LocalHost;
	peer.port = bob.localPort();
	QVERIFY(alice.connectTo(peer));
	QTRY_VERIFY_WITH_TIMEOUT(aliceListener.connected.size() == 1
		&& bobListener.connected.size() == 1, 10000);
	QCOMPARE(aliceListener.connected.first().id, bob.localPeerId());
}
#endif

QTEST_MAIN(TestNet)

#include "test_net.moc"
