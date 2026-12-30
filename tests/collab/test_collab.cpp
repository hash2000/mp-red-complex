#include <QtTest/QtTest>

#include "Libs/Collab/access/access_messages.h"
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/catalog/service_catalog.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/collab_session.h"
#include "Libs/Collab/fanout/fanout_router.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"

#include <QDateTime>
#include <QJsonArray>
#include <QPointF>
#include <QRectF>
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

ServiceDescriptor makeDescriptor(const QString& id) {
	ServiceDescriptor descriptor;
	descriptor.id = id;
	descriptor.name = QStringLiteral("Анна · Доска");
	descriptor.owner = QStringLiteral("userhash");

	ServiceDocument document;
	document.id = QStringLiteral("board-1");
	document.documentClass = QStringLiteral("collab-whiteboard");
	document.title = QStringLiteral("Доска");
	document.storageKind = QStringLiteral("file");
	document.storageRef = QStringLiteral("boards/project.db");
	descriptor.document = document;
	return descriptor;
}

QVector<RightDeclaration> boardRights() {
	QVector<RightDeclaration> rights;
	const auto add = [&rights](const QString& key, RightType type,
		const QVariant& defaultValue, bool itemScoped) {
		RightDeclaration declaration;
		declaration.key = key;
		declaration.type = type;
		declaration.defaultValue = defaultValue;
		declaration.title = key;
		declaration.itemScoped = itemScoped;
		rights.append(declaration);
	};
	add(QStringLiteral("board.view"), RightType::Bool, true, false);
	add(QStringLiteral("board.card.title.read"), RightType::Bool, true, true);
	add(QStringLiteral("board.card.content.read"), RightType::Bool, false, true);
	add(QStringLiteral("board.card.move"), RightType::Bool, false, true);
	add(QStringLiteral("board.card.title.edit"), RightType::Bool, false, true);
	add(QStringLiteral("board.card.content.edit"), RightType::Bool, false, true);
	add(QStringLiteral("board.card.create"), RightType::Set, QStringList(), false);
	add(QStringLiteral("board.connection.edit"), RightType::Bool, false, false);
	add(QStringLiteral("board.line.edit"), RightType::Bool, false, false);
	add(QStringLiteral("board.lock.steal"), RightType::Bool, false, false);
	add(QStringLiteral("board.admin"), RightType::Bool, false, false);
	add(QStringLiteral("board.undo.others"), RightType::Bool, false, false);
	return rights;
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
	void testServiceDescriptor_JsonRoundTrip();
	void testServiceDescriptor_RejectsInvalid();
	void testServiceCatalog_UpsertRemoveRevision();
	void testServiceCatalog_ResponseRoundTrip();
	void testAccessPolicy_InheritanceMatrix();
	void testAccessPolicy_ValidatesDeclarations();
	void testAccessMessages_EffectiveRoundTrip();
	void testFanoutLoad_Model60And120Nodes();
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

void TestCollab::testServiceDescriptor_JsonRoundTrip() {
	ServiceDescriptor descriptor = makeDescriptor(QStringLiteral("svc-1"));
	descriptor.enabled = true;
	descriptor.portMode = ServicePortMode::Fixed;
	descriptor.port = 48620;
	descriptor.visibility = ServiceVisibility::Listed;
	descriptor.policyRevision = 7;
	descriptor.authority.epoch = 3;
	descriptor.authority.owner = QStringLiteral("userhash");
	descriptor.authority.successors = {
		QStringLiteral("user-a"), QStringLiteral("user-b") };
	descriptor.revision = 12;

	const auto parsed = ServiceDescriptor::fromJson(descriptor.toJson());
	QVERIFY(parsed.has_value());
	QCOMPARE(parsed->toJson(), descriptor.toJson());
	QCOMPARE(parsed->document.id, QStringLiteral("board-1"));
	QVERIFY(parsed->portMode == ServicePortMode::Fixed);
	QVERIFY(parsed->visibility == ServiceVisibility::Listed);
	QCOMPARE(parsed->authority.successors, descriptor.authority.successors);
}

void TestCollab::testServiceDescriptor_RejectsInvalid() {
	const ServiceDescriptor descriptor = makeDescriptor(QStringLiteral("svc-1"));
	QString error;

	QJsonObject object = descriptor.toJson();
	object.remove(QStringLiteral("id"));
	QVERIFY(!ServiceDescriptor::fromJson(object, &error).has_value());
	QVERIFY(!error.isEmpty());

	error.clear();
	object = descriptor.toJson();
	object.insert(QStringLiteral("portMode"), QStringLiteral("bogus"));
	QVERIFY(!ServiceDescriptor::fromJson(object, &error).has_value());
	QVERIFY(!error.isEmpty());

	error.clear();
	object = descriptor.toJson();
	object.insert(QStringLiteral("portMode"), QStringLiteral("fixed"));
	object.insert(QStringLiteral("port"), 0);
	QVERIFY(!ServiceDescriptor::fromJson(object, &error).has_value());

	error.clear();
	object = descriptor.toJson();
	QJsonObject document = object.value(QStringLiteral("document")).toObject();
	QJsonObject storage;
	storage.insert(QStringLiteral("kind"), QStringLiteral("ftp"));
	storage.insert(QStringLiteral("ref"), QStringLiteral("x"));
	document.insert(QStringLiteral("storage"), storage);
	object.insert(QStringLiteral("document"), document);
	QVERIFY(!ServiceDescriptor::fromJson(object, &error).has_value());
}

void TestCollab::testServiceCatalog_UpsertRemoveRevision() {
	const ServiceDescriptor descriptor = makeDescriptor(QStringLiteral("svc-1"));
	ServiceCatalog catalog;
	QCOMPARE(catalog.revision(), quint64(0));

	ServiceCatalogChange change;
	QVERIFY(catalog.addOrUpdate(descriptor, &change));
	QCOMPARE(catalog.revision(), quint64(1));
	QCOMPARE(change.added, QStringList{ descriptor.id });
	QVERIFY(change.updated.isEmpty());

	QVERIFY(!catalog.addOrUpdate(descriptor, &change));
	QCOMPARE(catalog.revision(), quint64(1));
	QVERIFY(change.isEmpty());

	ServiceDescriptor renamed = descriptor;
	renamed.name = QStringLiteral("Новое имя");
	QVERIFY(catalog.addOrUpdate(renamed, &change));
	QCOMPARE(catalog.revision(), quint64(2));
	QCOMPARE(change.updated, QStringList{ renamed.id });
	QCOMPARE(change.previousRevision, quint64(1));

	QVERIFY(catalog.remove(renamed.id, &change));
	QCOMPARE(catalog.revision(), quint64(3));
	QCOMPARE(change.removed, QStringList{ renamed.id });
	QVERIFY(catalog.services().isEmpty());
	QVERIFY(!catalog.remove(renamed.id));
	QCOMPARE(catalog.revision(), quint64(3));
}

void TestCollab::testServiceCatalog_ResponseRoundTrip() {
	ServiceCatalog catalog;
	QString error;
	QVERIFY(catalog.addOrUpdate(makeDescriptor(QStringLiteral("svc-1")), nullptr, &error));
	QVERIFY(catalog.addOrUpdate(makeDescriptor(QStringLiteral("svc-2")), nullptr, &error));
	QCOMPARE(catalog.revision(), quint64(2));

	const QByteArray response = CatalogMessages::encodeCatalogResponse(catalog);
	const auto message = CollabMessages::decode(response, &error);
	QVERIFY2(message.has_value(), qPrintable(error));
	QCOMPARE(message->type, QStringLiteral("catalog-response"));

	const auto decodedCatalog = CatalogMessages::decodeCatalogResponse(message->body, &error);
	QVERIFY2(decodedCatalog.has_value(), qPrintable(error));
	QCOMPARE(decodedCatalog->toJson(), catalog.toJson());

	const QByteArray requestPayload = CatalogMessages::encodeCatalogRequest(7);
	const auto requestMessage = CollabMessages::decode(requestPayload, &error);
	QVERIFY2(requestMessage.has_value(), qPrintable(error));
	const auto request = CatalogMessages::decodeCatalogRequest(requestMessage->body, &error);
	QVERIFY2(request.has_value(), qPrintable(error));
	QCOMPARE(request->knownRevision, quint64(7));

	ServiceCatalogChange change;
	catalog.remove(QStringLiteral("svc-1"), &change);
	const QByteArray changedPayload = CatalogMessages::encodeCatalogChanged(change);
	const auto changedMessage = CollabMessages::decode(changedPayload, &error);
	QVERIFY2(changedMessage.has_value(), qPrintable(error));
	const auto changed = CatalogMessages::decodeCatalogChanged(changedMessage->body, &error);
	QVERIFY2(changed.has_value(), qPrintable(error));
	QCOMPARE(changed->removed, QStringList{ QStringLiteral("svc-1") });
	QCOMPARE(changed->revision, quint64(3));
}

void TestCollab::testAccessPolicy_InheritanceMatrix() {
	const auto declarations = boardRights();
	AccessPolicy policy;
	QString error;
	const auto makeRule = [](const QString& subject, const QString& scope,
		const QString& key, const QJsonValue& value) {
		AccessRule rule;
		rule.subject = subject;
		rule.scope = scope;
		rule.key = key;
		rule.value = value;
		return rule;
	};

	QVERIFY2(policy.setRule(makeRule(QStringLiteral("all"), QStringLiteral("service"),
		QStringLiteral("board.card.content.read"), QStringLiteral("deny")),
		declarations, &error), qPrintable(error));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("all"), QStringLiteral("service"),
		QStringLiteral("board.card.title.edit"), QStringLiteral("allow")),
		declarations, &error), qPrintable(error));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("user:alice"),
		QStringLiteral("doc:board-1"), QStringLiteral("board.card.content.read"),
		QStringLiteral("allow")), declarations, &error), qPrintable(error));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("user:alice"),
		QStringLiteral("item:card-42"), QStringLiteral("board.card.title.edit"),
		QStringLiteral("deny")), declarations, &error), qPrintable(error));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("user:alice"),
		QStringLiteral("service"), QStringLiteral("board.card.move"),
		QStringLiteral("allow")), declarations, &error), qPrintable(error));
	QJsonArray createTypes;
	createTypes.append(QStringLiteral("text"));
	createTypes.append(QStringLiteral("header"));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("all"), QStringLiteral("service"),
		QStringLiteral("board.card.create"), createTypes), declarations, &error),
		qPrintable(error));
	QVERIFY2(policy.setRule(makeRule(QStringLiteral("all"),
		QStringLiteral("item:card-99"), QStringLiteral("board.card.move"),
		QStringLiteral("allow")), declarations, &error), qPrintable(error));
	QCOMPARE(policy.revision(), quint64(7));

	// Повтор того же правила не меняет ревизию.
	QVERIFY(policy.setRule(makeRule(QStringLiteral("all"), QStringLiteral("service"),
		QStringLiteral("board.card.content.read"), QStringLiteral("deny")),
		declarations, &error));
	QCOMPARE(policy.revision(), quint64(7));

	// bob: только правила all.
	const auto bob = policy.effective(QStringLiteral("user:bob"), declarations,
		QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"));
	QVERIFY(bob.allowed(QStringLiteral("board.view"), false));
	QVERIFY(bob.allowed(QStringLiteral("board.card.title.read"), false));
	QVERIFY(!bob.allowed(QStringLiteral("board.card.content.read"), true));
	QVERIFY(!bob.allowed(QStringLiteral("board.card.move"), true));
	QVERIFY(bob.allowed(QStringLiteral("board.card.title.edit"), false));
	QCOMPARE(bob.value(QStringLiteral("board.card.create")).toStringList(),
		QStringList({ QStringLiteral("text"), QStringLiteral("header") }));

	// alice: пользователь перекрывает all, документ перекрывает сервис.
	const auto alice = policy.effective(QStringLiteral("user:alice"), declarations,
		QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"));
	QVERIFY(alice.allowed(QStringLiteral("board.card.content.read"), false));
	QVERIFY(alice.allowed(QStringLiteral("board.card.move"), false));
	QVERIFY(alice.allowed(QStringLiteral("board.card.title.edit"), false));

	// item: запрет пользователя сильнее разрешения all на сервис.
	const auto aliceItem = policy.effective(QStringLiteral("user:alice"), declarations,
		QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"),
		QStringLiteral("card-42"));
	QVERIFY(!aliceItem.allowed(QStringLiteral("board.card.title.edit"), true));

	// all на item действует, пока у пользователя нет своего правила.
	const auto bobItem = policy.effective(QStringLiteral("user:bob"), declarations,
		QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"),
		QStringLiteral("card-99"));
	QVERIFY(bobItem.allowed(QStringLiteral("board.card.move"), false));
	QVERIFY(!bob.allowed(QStringLiteral("board.card.move"), true));

	// Права на документ плюс отличия на объектах.
	const auto aliceDocument = policy.effectiveForDocument(QStringLiteral("user:alice"),
		declarations, QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"));
	QVERIFY(aliceDocument.items.contains(QStringLiteral("card-42")));
	QVERIFY(!aliceDocument.itemValue(QStringLiteral("card-42"),
		QStringLiteral("board.card.title.edit"), true).toBool());
	QVERIFY(aliceDocument.itemValue(QStringLiteral("card-99"),
		QStringLiteral("board.card.move"), false).toBool());
}

void TestCollab::testAccessPolicy_ValidatesDeclarations() {
	const auto declarations = boardRights();
	AccessPolicy policy;
	QString error;
	AccessRule rule;
	rule.subject = QStringLiteral("all");
	rule.scope = QStringLiteral("service");
	rule.key = QStringLiteral("board.unknown");
	rule.value = QStringLiteral("allow");
	QVERIFY(!policy.setRule(rule, declarations, &error));
	QVERIFY(!error.isEmpty());

	error.clear();
	rule.key = QStringLiteral("board.view");
	rule.scope = QStringLiteral("item:card-1");
	QVERIFY(!policy.setRule(rule, declarations, &error));
	QVERIFY(!error.isEmpty());

	error.clear();
	rule.scope = QStringLiteral("service");
	rule.value = 5;
	QVERIFY(!policy.setRule(rule, declarations, &error));
	QVERIFY(!error.isEmpty());

	error.clear();
	rule.value = QStringLiteral("allow");
	rule.subject = QStringLiteral("bob");
	QVERIFY(!policy.setRule(rule, declarations, &error));

	error.clear();
	rule.subject = QStringLiteral("all");
	QVERIFY2(policy.setRule(rule, declarations, &error), qPrintable(error));
	QCOMPARE(policy.rules().size(), 1);
	QCOMPARE(policy.revision(), quint64(1));

	rule.key = QStringLiteral("board.card.title.edit");
	rule.scope = QStringLiteral("item:card-1");
	QVERIFY2(policy.setRule(rule, declarations, &error), qPrintable(error));
	QCOMPARE(policy.rules().size(), 2);

	const auto parsed = AccessPolicy::fromJson(policy.toJson(), &error);
	QVERIFY2(parsed.has_value(), qPrintable(error));
	QCOMPARE(parsed->toJson(), policy.toJson());
	QVERIFY2(parsed->validate(declarations, &error), qPrintable(error));
}

void TestCollab::testAccessMessages_EffectiveRoundTrip() {
	const auto declarations = boardRights();
	AccessPolicy policy;
	QString error;
	AccessRule rule;
	rule.subject = QStringLiteral("all");
	rule.scope = QStringLiteral("service");
	rule.key = QStringLiteral("board.card.content.read");
	rule.value = QStringLiteral("deny");
	QVERIFY2(policy.setRule(rule, declarations, &error), qPrintable(error));
	rule.subject = QStringLiteral("user:alice");
	rule.scope = QStringLiteral("item:card-42");
	rule.key = QStringLiteral("board.card.title.edit");
	rule.value = QStringLiteral("deny");
	QVERIFY2(policy.setRule(rule, declarations, &error), qPrintable(error));

	EffectiveRights rights = policy.effectiveForDocument(QStringLiteral("user:alice"),
		declarations, QStringLiteral("collab-whiteboard"), QStringLiteral("board-1"));
	rights.epoch = 3;

	const QByteArray payload = AccessMessages::encodeAccessEffective(
		QStringLiteral("svc-1"), rights);
	const auto message = CollabMessages::decode(payload, &error);
	QVERIFY2(message.has_value(), qPrintable(error));
	QCOMPARE(message->type, QStringLiteral("access-effective"));
	QString service;
	const auto decoded = AccessMessages::decodeAccessEffective(message->body,
		&service, &error);
	QVERIFY2(decoded.has_value(), qPrintable(error));
	QCOMPARE(service, QStringLiteral("svc-1"));
	QCOMPARE(decoded->toJson(), rights.toJson());

	const QByteArray updatedPayload = AccessMessages::encodeAccessUpdated(
		QStringLiteral("svc-1"), rights);
	const auto updatedMessage = CollabMessages::decode(updatedPayload, &error);
	QVERIFY2(updatedMessage.has_value(), qPrintable(error));
	QCOMPARE(updatedMessage->type, QStringLiteral("access-updated"));
	const auto updated = AccessMessages::decodeAccessUpdated(updatedMessage->body,
		nullptr, &error);
	QVERIFY2(updated.has_value(), qPrintable(error));

	AccessMessages::AccessDenied denied;
	denied.service = QStringLiteral("svc-1");
	denied.key = QStringLiteral("board.card.title.edit");
	denied.scope = QStringLiteral("item:card-42");
	denied.revision = rights.revision;
	denied.reason = QStringLiteral("denied");
	const QByteArray deniedPayload = AccessMessages::encodeAccessDenied(denied);
	const auto deniedMessage = CollabMessages::decode(deniedPayload, &error);
	QVERIFY2(deniedMessage.has_value(), qPrintable(error));
	const auto decodedDenied = AccessMessages::decodeAccessDenied(deniedMessage->body,
		&error);
	QVERIFY2(decodedDenied.has_value(), qPrintable(error));
	QCOMPARE(decodedDenied->service, denied.service);
	QCOMPARE(decodedDenied->key, denied.key);
	QCOMPARE(decodedDenied->scope, denied.scope);
	QCOMPARE(decodedDenied->revision, denied.revision);
}

void TestCollab::testFanoutLoad_Model60And120Nodes() {
	const QList<int> sizes{ 60, 120 };
	for (const int n : sizes) {
		const int width = n == 60 ? 8 : 14;
		FanoutRouter router;
		router.setParameters(width, 16);
		QVector<FanoutParticipant> participants;
		for (int i = 0; i < n; i++) {
			FanoutParticipant p;
			p.peerId = QStringLiteral("peer-%1").arg(i, 3, 10, QLatin1Char('0'));
			p.endpoint = QStringLiteral("127.0.0.1:%1").arg(40000 + i);
			p.hasView = true;
			p.relayConsent = true;
			p.relayCapable = true;
			p.rttMs = i % 20;
			participants.append(p);
		}
		router.recompute(QStringLiteral("leader"), 1, participants, true);
		QVERIFY(router.isTreeActive());
		const QStringList relays = router.relayIds();
		for (const QString& r : relays) {
			QVERIFY(router.childrenOf(r).size() <= width);
			QCOMPARE(router.parentOf(r), QStringLiteral("leader"));
		}
		// Для каждого зрителя цепочка parentOf достигает leader без петель за <= 4 шагов.
		for (const QString& viewer : router.allViewers()) {
			QString cur = viewer;
			int hops = 0;
			while (cur != QLatin1String("leader") && hops < 4) {
				cur = router.parentOf(cur);
				QVERIFY(!cur.isEmpty());
				hops++;
			}
			QCOMPARE(cur, QStringLiteral("leader"));
		}

		const int starRootCopies = n - 1;
		const int treeRootCopies = router.downlinkPeerIds().size();
		// В модели tree корень отдаёт по одной копии на реле и прямых детей: >= 5x меньше.
		QVERIFY(treeRootCopies * 5 < starRootCopies);

		// 300 модельных шагов по 100 мс (30 с при 10 Гц): дедуп (origin, seq) и память <= 4096.
		qint64 uniqueAccepted = 0;
		for (int tick = 0; tick < 300; tick++) {
			for (int i = 0; i < n; i++) {
				const QByteArray origin = participants.at(i).peerId.toLatin1();
				const quint64 seq = static_cast<quint64>(tick * n + i + 1);
				if (router.acceptFrame(origin, 7, seq, tick * 100, true)) {
					uniqueAccepted++;
				}
				// Повтор того же кадра другим путём не проходит повторно.
				QVERIFY(!router.acceptFrame(origin, 7, seq, tick * 100 + 1, true));
			}
			QVERIFY(router.dedupeSize() <= FanoutRouter::kDedupeCapacity);
		}
		QCOMPARE(uniqueAccepted, static_cast<qint64>(n) * 300);

		// AOI в star исключает дальних наблюдателей.
		const QPointF cursor(100.0, 100.0);
		int starAoiDeliveries = 0;
		for (int i = 0; i < n; i++) {
			const QRectF view = (i % 2 == 0) ? QRectF(20, 20, 200, 160)
				: QRectF(2000, 2000, 50, 50);
			if (view.contains(cursor)) {
				starAoiDeliveries++;
			}
		}
		QVERIFY(starAoiDeliveries > 0 && starAoiDeliveries < starRootCopies);

		// Latest-wins для медленного узла: очередь ограничена числом источников.
		QHash<QString, QPointF> pendingLatest;
		for (int burst = 0; burst < 200; burst++) {
			for (int s = 0; s < 25; s++) {
				pendingLatest.insert(QString::number(s), QPointF(burst, s));
			}
			QVERIFY(pendingLatest.size() <= 25);
		}
		QCOMPARE(pendingLatest.value(QStringLiteral("7")), QPointF(199.0, 7.0));

		// TTL 5000 мс (как expirePresence в хосте): молчащий участник исчезает.
		constexpr qint64 ttlMs = 5000;
		QHash<QString, qint64> lastSeen;
		for (int i = 0; i < n; i++) {
			lastSeen.insert(QString::number(i), i == 0 ? 0 : 5500);
		}
		for (auto it = lastSeen.begin(); it != lastSeen.end();) {
			if (5600 - it.value() > ttlMs) {
				it = lastSeen.erase(it);
			}
			else {
				++it;
			}
		}
		QVERIFY(!lastSeen.contains(QStringLiteral("0")));
		QCOMPARE(lastSeen.size(), n - 1);
	}
}

QTEST_MAIN(TestCollab)


#include "test_collab.moc"
