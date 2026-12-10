#include <QtTest/QtTest>

#include "Libs/Collab/collab_session.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"

#include <QDateTime>
#include <QPointF>
#include <QUuid>

namespace {

QByteArray makeSeed(quint8 start) {
	QByteArray seed(64, '\0');
	for (int index = 0; index < seed.size(); index++) {
		seed[index] = static_cast<char>((start + index) & 0xff);
	}
	return seed;
}

TransportConfig makeConfig(const IdentityKeys& keys, const QString& name) {
	TransportConfig config;
	config.appId = QByteArrayLiteral("redcomplex.tools");
	config.displayName = name;
	config.appVersion = QStringLiteral("test");
	config.identity = Identity::createCard(keys, name);
	config.signTranscript = [keys](const QByteArray& transcript) {
		return Identity::sign(keys, transcript);
	};
	config.channels = {
		{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
		{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
		{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
	};
	config.features = { QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") };
	return config;
}

class CollabPeer : public IPeerTransportListener {
public:
	explicit CollabPeer(const QString& name)
		: name(name)
		, text(QStringLiteral("pending"))
		, board(QStringLiteral("pending")) {
	}

	void prepare(IPeerTransport* transport, const QString& replicaId) {
		this->transport = transport;
		text.setReplicaId(replicaId);
		board.setReplicaId(replicaId);
	}

	void onPeerConnected(const PeerSessionInfo& peer) override {
		session = std::make_unique<CollabSession>(QString::fromLatin1(peer.id),
			peer.displayName, &text, &board);
		const auto remote = peer.id;
		session->setSendFunction([this, remote](ChannelId channel,
			const QByteArray& payload) {
			auto* peerChannel = transport ? transport->channel(remote, channel) : nullptr;
			return peerChannel && peerChannel->send(payload) == SendStatus::Ok;
		});
		session->start();
	}

	void onPeerDisconnected(const PeerId&, DisconnectReason) override {
		session.reset();
	}

	void onMessage(const PeerId&, ChannelId channel,
		const QByteArray& payload) override {
		if (session) {
			session->onChannelData(channel, payload);
		}
	}

	QString name;
	IPeerTransport* transport = nullptr;
	TextReplica text;
	WhiteboardReplica board;
	std::unique_ptr<CollabSession> session;
};

} // namespace

class TestCollab : public QObject {
	Q_OBJECT

private slots:
	void testText_ConcurrentInsertsConverge();
	void testText_DeleteConverges();
	void testText_Snapshot();
	void testBoard_LastWriterWins();
	void testSession_OverLoopbackHandshake();
};

void TestCollab::testText_ConcurrentInsertsConverge() {
	TextReplica alice(QStringLiteral("alice"));
	TextReplica bob(QStringLiteral("bob"));

	const auto aliceOps = alice.insertLocal(0, QStringLiteral("A"));
	const auto bobOps = bob.insertLocal(0, QStringLiteral("B"));
	for (const auto& op : aliceOps) {
		bob.applyInsert(op);
	}
	for (const auto& op : bobOps) {
		alice.applyInsert(op);
	}

	QCOMPARE(alice.text(), bob.text());
	QVERIFY(alice.text().contains(QLatin1Char('A')));
	QVERIFY(alice.text().contains(QLatin1Char('B')));
}

void TestCollab::testText_DeleteConverges() {
	TextReplica alice(QStringLiteral("alice"));
	TextReplica bob(QStringLiteral("bob"));

	const auto inserted = alice.insertLocal(0, QStringLiteral("abc"));
	QVERIFY(bob.applyInsert(inserted.at(0)));
	QVERIFY(bob.applyInsert(inserted.at(1)));
	QVERIFY(bob.applyInsert(inserted.at(2)));
	QCOMPARE(bob.text(), QStringLiteral("abc"));

	const auto removed = alice.removeLocal(1, 1);
	for (const auto& id : removed) {
		bob.applyDelete(id);
	}
	QCOMPARE(alice.text(), QStringLiteral("ac"));
	QCOMPARE(bob.text(), QStringLiteral("ac"));
}

void TestCollab::testText_Snapshot() {
	TextReplica alice(QStringLiteral("alice"));
	TextReplica bob(QStringLiteral("bob"));
	alice.insertLocal(0, QStringLiteral("hello"));

	QVERIFY(bob.applySnapshot(alice.snapshot()));
	QCOMPARE(bob.text(), QStringLiteral("hello"));

	// Повторное применение идемпотентно.
	QVERIFY(bob.applySnapshot(alice.snapshot()));
	QCOMPARE(bob.text(), QStringLiteral("hello"));
}

void TestCollab::testBoard_LastWriterWins() {
	WhiteboardReplica alice(QStringLiteral("alice"));
	WhiteboardReplica bob(QStringLiteral("bob"));

	const auto shape = alice.addLocal(QStringLiteral("stroke"),
		{ QPointF(0, 0), QPointF(10, 10) }, QStringLiteral("#ffffff"), 2.0);
	QVERIFY(bob.upsertRemote(shape));
	QCOMPARE(bob.shapes().size(), 1);

	auto older = shape;
	older.lamport = shape.lamport > 0 ? shape.lamport - 1 : 0;
	bob.upsertRemote(older);
	QCOMPARE(bob.shapes().size(), 1);

	QVERIFY(bob.removeRemote(shape.id));
	QVERIFY(bob.shapes().isEmpty());
	QVERIFY(!bob.upsertRemote(older));
}

void TestCollab::testSession_OverLoopbackHandshake() {
	LoopbackNetwork network;

	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(41));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(42));
	QVERIFY(aliceKeys.has_value());
	QVERIFY(bobKeys.has_value());

	CollabPeer alice(QStringLiteral("Alice"));
	CollabPeer bob(QStringLiteral("Bob"));
	LoopbackTransport aliceTransport(&network);
	LoopbackTransport bobTransport(&network);
	aliceTransport.setListener(&alice);
	bobTransport.setListener(&bob);

	QVERIFY(aliceTransport.start(makeConfig(*aliceKeys, QStringLiteral("Alice"))));
	QVERIFY(bobTransport.start(makeConfig(*bobKeys, QStringLiteral("Bob"))));

	alice.prepare(&aliceTransport, QString::fromLatin1(aliceTransport.localPeerId()));
	bob.prepare(&bobTransport, QString::fromLatin1(bobTransport.localPeerId()));

	QVERIFY(aliceTransport.connectTo(aliceTransport.discoveredPeers().first()));
	QTRY_VERIFY_WITH_TIMEOUT(aliceTransport.peers().size() == 1
		&& bobTransport.peers().size() == 1, 5000);
	QTRY_VERIFY_WITH_TIMEOUT(alice.session != nullptr && bob.session != nullptr, 5000);

	const auto inserted = alice.text.insertLocal(0, QStringLiteral("hello"));
	alice.session->sendTextInsert(inserted);
	QTRY_VERIFY_WITH_TIMEOUT(bob.text.text() == QStringLiteral("hello"), 5000);

	// Одновременные вставки в разные позиции должны сойтись у обоих пиров.
	const auto fromAlice = alice.text.insertLocal(alice.text.length(), QStringLiteral("!"));
	alice.session->sendTextInsert(fromAlice);
	const auto fromBob = bob.text.insertLocal(0, QStringLiteral(">"));
	bob.session->sendTextInsert(fromBob);

	QTRY_VERIFY_WITH_TIMEOUT(alice.text.text() == bob.text.text(), 5000);
	QVERIFY(alice.text.text().contains(QLatin1Char('>')));
	QVERIFY(alice.text.text().contains(QLatin1Char('!')));

	const auto shape = alice.board.addLocal(QStringLiteral("stroke"),
		{ QPointF(1, 2), QPointF(3, 4) }, QStringLiteral("#61afef"), 2.0);
	alice.session->sendBoardUpsert(shape);
	QTRY_VERIFY_WITH_TIMEOUT(bob.board.shapes().size() == 1, 5000);
	QCOMPARE(bob.board.shapes().first().points.size(), 2);
}

QTEST_MAIN(TestCollab)

#include "test_collab.moc"
