#include <QtTest/QtTest>

#include "Libs/Replica/crdt/crdt_state.h"
#include "Libs/Replica/crdt/crdt_strategy.h"
#include "Libs/Replica/crdt/lww_map_state.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"
#include "Libs/Replica/journal/journal_strategy.h"
#include "Libs/Replica/replica/replica_engine.h"

namespace {

class MapCrdtState final : public ICrdtState {
public:
	bool validate(const ReplicaOp& op, bool remote,
		QString* error) const override {
		if (op.type != QStringLiteral("set")) {
			if (error) {
				*error = QStringLiteral("Неизвестный тип операции.");
			}
			return false;
		}
		if (remote && op.serverSeq == 0) {
			if (error) {
				*error = QStringLiteral("Нет serverSeq.");
			}
			return false;
		}
		return true;
	}

	bool apply(const ReplicaOp& op, QString*) override {
		const QString key = op.payload.value(QStringLiteral("key")).toString();
		values.insert(key, op.payload.value(QStringLiteral("value")).toString());
		version++;
		return true;
	}

	QJsonObject snapshot() const override {
		QJsonObject object;
		for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
			object.insert(it.key(), it.value());
		}
		return object;
	}

	bool restore(const QJsonObject& snapshot, QString*) override {
		values.clear();
		for (auto it = snapshot.constBegin(); it != snapshot.constEnd(); ++it) {
			values.insert(it.key(), it.value().toString());
		}
		version++;
		return true;
	}

	quint64 revision() const override {
		return version;
	}

private:
	QHash<QString, QString> values;
	quint64 version = 0;
};

ReplicaOp makeSet(const QString& actor, const QString& key,
	const QString& value) {
	QString error;
	ReplicaOp op;
	op.type = QStringLiteral("set");
	op.payload = QJsonObject{
		{ QStringLiteral("key"), key },
		{ QStringLiteral("value"), value },
	};
	op.actor = actor;
	return op;
}

} // namespace

class TestReplica : public QObject {
	Q_OBJECT

private slots:
	void testJournal_AuthoritativeAppend();
	void testJournal_ClientAckAndSync();
	void testCrdt_ApplyAndRestore();
	void testStore_ClearAndTail();
	void testSyncMessages_RoundTrip();
	void testCompaction();
	void testLwwMap_LastWriterWins();
};

void TestReplica::testJournal_AuthoritativeAppend() {
	auto strategy = std::make_unique<JournalStrategy>();
	JournalStrategy* journal = strategy.get();
	ReplicaEngine engine(QStringLiteral("chat:svc-1"), QStringLiteral("alice"),
		std::make_unique<InMemoryOperationStore>(),
		std::make_unique<InMemorySnapshotStore>(), std::move(strategy), true);

	ReplicaOp op;
	op.type = QStringLiteral("message");
	op.payload = QJsonObject{ { QStringLiteral("text"), QStringLiteral("привет") } };
	QString error;
	QVERIFY2(engine.appendLocal(op, &error), qPrintable(error));
	QCOMPARE(engine.lastServerSeq(), quint64(1));
	QVERIFY(engine.pendingOperations().isEmpty());
	QCOMPARE(journal->revision(), quint64(1));
}

void TestReplica::testJournal_ClientAckAndSync() {
	auto strategy = std::make_unique<JournalStrategy>();
	JournalStrategy* journal = strategy.get();
	auto operations = std::make_unique<InMemoryOperationStore>();
	auto snapshots = std::make_unique<InMemorySnapshotStore>();
	ReplicaEngine client(QStringLiteral("chat:svc-1"), QStringLiteral("bob"),
		std::move(operations), std::move(snapshots), std::move(strategy), false);

	ReplicaOp op;
	op.type = QStringLiteral("message");
	op.payload = QJsonObject{ { QStringLiteral("text"), QStringLiteral("йо") } };
	QString error;
	QVERIFY2(client.appendLocal(op, &error), qPrintable(error));
	QCOMPARE(client.pendingOperations().size(), 1);
	const QString id = client.pendingOperations().first().id;
	QVERIFY2(client.acknowledge(id, 7, &error), qPrintable(error));
	QVERIFY(client.pendingOperations().isEmpty());
	QCOMPARE(client.lastServerSeq(), quint64(7));

	ReplicaOp remote;
	remote.id = QStringLiteral("remote-1");
	remote.streamId = QStringLiteral("chat:svc-1");
	remote.actor = QStringLiteral("alice");
	remote.type = QStringLiteral("message");
	remote.serverSeq = 8;
	remote.payload = QJsonObject{ { QStringLiteral("text"), QStringLiteral("ok") } };
	QVERIFY2(client.receive(remote, &error), qPrintable(error));
	QCOMPARE(journal->revision(), quint64(8));
	QCOMPARE(client.lastServerSeq(), quint64(8));
	QVERIFY2(client.receive(remote, &error), qPrintable(error));
}

void TestReplica::testCrdt_ApplyAndRestore() {
	auto strategy = std::make_unique<CrdtStrategy>(
		std::make_unique<MapCrdtState>());
	auto snapshots = std::make_unique<InMemorySnapshotStore>();
	auto* snapshotsPtr = snapshots.get();
	ReplicaEngine engine(QStringLiteral("board:doc-1"), QStringLiteral("alice"),
		std::make_unique<InMemoryOperationStore>(), std::move(snapshots),
		std::move(strategy), true);

	QString error;
	QVERIFY2(engine.appendLocal(makeSet(QStringLiteral("alice"),
		QStringLiteral("x"), QStringLiteral("10")), &error), qPrintable(error));
	QVERIFY2(engine.appendLocal(makeSet(QStringLiteral("alice"),
		QStringLiteral("y"), QStringLiteral("20")), &error), qPrintable(error));
	QVERIFY2(engine.saveSnapshot(&error), qPrintable(error));
	const auto snapshot = snapshotsPtr->load(QStringLiteral("board:doc-1"));
	QVERIFY(snapshot.has_value());
	QCOMPARE(snapshot->revision, quint64(2));
	QCOMPARE(snapshot->state.value(QStringLiteral("x")).toString(),
		QStringLiteral("10"));
}

void TestReplica::testStore_ClearAndTail() {
	InMemoryOperationStore store;
	QString error;
	for (int i = 1; i <= 3; i++) {
		ReplicaOp op;
		op.id = QStringLiteral("op-%1").arg(i);
		op.streamId = QStringLiteral("stream");
		op.type = QStringLiteral("message");
		op.serverSeq = static_cast<quint64>(i);
		QVERIFY2(store.append(op, &error), qPrintable(error));
	}
	QCOMPARE(store.lastServerSeq(QStringLiteral("stream")), quint64(3));
	QVector<ReplicaOp> tail;
	QVERIFY2(store.loadSince(QStringLiteral("stream"), 1, &tail, &error),
		qPrintable(error));
	QCOMPARE(tail.size(), 2);
	QCOMPARE(tail.first().serverSeq, quint64(2));
	QVERIFY2(store.clearBefore(QStringLiteral("stream"), 3, &error),
		qPrintable(error));
	QVERIFY2(store.loadAll(QStringLiteral("stream"), &tail, &error),
		qPrintable(error));
	QCOMPARE(tail.size(), 1);
}

void TestReplica::testSyncMessages_RoundTrip() {
	ReplicaSyncRequest request;
	request.streamId = QStringLiteral("chat:svc-1");
	request.lastServerSeq = 42;
	request.version.insert(QStringLiteral("alice"), 7);
	const auto restoredRequest = ReplicaSyncRequest::fromJson(request.toJson());
	QCOMPARE(restoredRequest.streamId, request.streamId);
	QCOMPARE(restoredRequest.lastServerSeq, quint64(42));
	QCOMPARE(restoredRequest.version.value(QStringLiteral("alice")),
		quint64(7));

	ReplicaOp op;
	op.id = QStringLiteral("op-1");
	op.streamId = request.streamId;
	op.type = QStringLiteral("message");
	op.serverSeq = 42;
	ReplicaSyncResponse response;
	response.streamId = request.streamId;
	response.revision = 42;
	response.operations.append(op);
	response.snapshot = QJsonObject{
		{ QStringLiteral("version"), 1 },
	};
	const auto restoredResponse = ReplicaSyncResponse::fromJson(response.toJson());
	QCOMPARE(restoredResponse.streamId, response.streamId);
	QCOMPARE(restoredResponse.operations.size(), 1);
	QCOMPARE(restoredResponse.operations.first().id, op.id);
	QCOMPARE(restoredResponse.snapshot.value(QStringLiteral("version")).toInt(),
		1);
}

void TestReplica::testCompaction() {
	auto operations = std::make_unique<InMemoryOperationStore>();
	InMemoryOperationStore* store = operations.get();
	ReplicaEngine engine(QStringLiteral("chat:svc-2"), QStringLiteral("alice"),
		std::move(operations), std::make_unique<InMemorySnapshotStore>(),
		std::make_unique<JournalStrategy>(), true);
	for (int i = 0; i < 3; i++) {
		ReplicaOp op;
		op.type = QStringLiteral("message");
		op.payload = QJsonObject{ { QStringLiteral("n"), i } };
		QString error;
		QVERIFY2(engine.appendLocal(op, &error), qPrintable(error));
	}
	QString error;
	QVERIFY2(engine.compact(&error), qPrintable(error));
	QVector<ReplicaOp> left;
	QVERIFY2(store->loadAll(QStringLiteral("chat:svc-2"), &left, &error),
		qPrintable(error));
	QVERIFY(left.isEmpty());
}

void TestReplica::testLwwMap_LastWriterWins() {
	LwwMapState state;
	ReplicaOp first;
	first.type = QStringLiteral("set");
	first.actor = QStringLiteral("alice");
	first.clock = 2;
	first.payload = QJsonObject{
		{ QStringLiteral("key"), QStringLiteral("x") },
		{ QStringLiteral("value"), QStringLiteral("10") },
	};
	ReplicaOp older = first;
	older.actor = QStringLiteral("bob");
	older.clock = 1;
	older.payload.insert(QStringLiteral("value"), QStringLiteral("5"));
	QString error;
	QVERIFY2(state.apply(first, &error), qPrintable(error));
	QVERIFY2(state.apply(older, &error), qPrintable(error));
	QCOMPARE(state.snapshot().value(QStringLiteral("values")).toObject()
		.value(QStringLiteral("x")).toString(), QStringLiteral("10"));
}

QTEST_MAIN(TestReplica)
#include "test_replica.moc"
