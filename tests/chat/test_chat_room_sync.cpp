#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/access/room_board_rules.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/room/collab_room_core.h"
#include "Servers/CollabRoom/collab_room_server.h"
#include "Libs/CollabRoomStore/sqlcipher_room_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <sqlite3.h>

namespace {

constexpr char kDbKeyHex[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

struct SentRecord {
  PeerId to;
  ChannelId channel = 0;
  QByteArray payload;
};

struct RoomHarness {
  QVector<SentRecord> outbox;
  QHash<PeerId, QString> subjects;
  QHash<PeerId, QString> hashes;

  CollabRoomCallbacks callbacks() {
    CollabRoomCallbacks cb;
    cb.sendToPeer = [this](const PeerId& to, ChannelId ch, const QByteArray& data) {
      outbox.append(SentRecord{ to, ch, data });
    };
    cb.isPeerConnected = [](const PeerId&) { return true; };
    cb.userHashForPeer = [this](const PeerId& p) { return hashes.value(p); };
    cb.subjectForPeer = [this](const PeerId& p) {
      const QString subject = subjects.value(p);
      return subject.isEmpty() ? QStringLiteral("all") : subject;
    };
    return cb;
  }

  QVector<QJsonObject> bodies(const PeerId& peer, const QString& type) const {
    QVector<QJsonObject> result;
    for (const auto& item : outbox) {
      if (item.to != peer) {
        continue;
      }
      const QJsonObject obj = QJsonDocument::fromJson(item.payload).object();
      if (obj.value(QStringLiteral("type")).toString() == type) {
        result.append(obj);
      }
    }
    return result;
  }

  QVector<QPair<ChannelId, QByteArray>> rawFor(const PeerId& peer,
    const QString& type) const {
    QVector<QPair<ChannelId, QByteArray>> result;
    for (const auto& item : outbox) {
      if (item.to != peer) {
        continue;
      }
      const QJsonObject obj = QJsonDocument::fromJson(item.payload).object();
      if (obj.value(QStringLiteral("type")).toString() == type) {
        result.append(qMakePair(item.channel, item.payload));
      }
    }
    return result;
  }
};

PeerId makePeerId(char fill) {
  return QByteArray(32, fill);
}

ServiceDescriptor makeDescriptor(const QString& id, bool enabled = true) {
  ServiceDescriptor descriptor;
  descriptor.id = id;
  descriptor.name = id;
  descriptor.kind = QStringLiteral("document-room");
  descriptor.enabled = enabled;
  descriptor.owner = QStringLiteral("user:owner");
  descriptor.trustMode = ServiceTrustMode::Open;
  descriptor.document.id = QStringLiteral("board-1");
  descriptor.document.documentClass = QStringLiteral("collab-whiteboard");
  descriptor.document.title = QStringLiteral("Board");
  descriptor.document.storageKind = QStringLiteral("buffer");
  descriptor.document.storageRef = QStringLiteral("room:") + id;
  descriptor.authority.owner = descriptor.owner;
  return descriptor;
}

AccessRule boolRule(const QString& subject, const QString& key, bool allow,
  const QString& scope = QStringLiteral("service")) {
  AccessRule rule;
  rule.subject = subject;
  rule.scope = scope;
  rule.key = key;
  rule.value = allow ? QStringLiteral("allow") : QStringLiteral("deny");
  return rule;
}

AccessPolicy makePolicy(const QVector<AccessRule>& rules,
  const QVector<RightDeclaration>& declarations = DocumentRights::whiteboardDeclarations()) {
  AccessPolicy policy;
  for (const auto& rule : rules) {
    QString error;
    policy.setRule(rule, declarations, &error);
  }
  return policy;
}

ChatMessage makeChat(const QString& id, const QString& serviceId,
  const QString& text, const QString& author = QStringLiteral("user:author")) {
  ChatMessage message;
  message.id = id;
  message.serviceId = serviceId;
  message.author = author;
  message.text = text;
  message.timestampMs = 1700000000000LL;
  return message;
}

QByteArray encodeChatJoinPacket(const QString& serviceId) {
  return ChatSyncMessages::encodeChatJoin(serviceId);
}

QByteArray encodeSyncRequestPacket(const QString& serviceId) {
  return CollabMessages::encodeSyncRequest(serviceId, QStringLiteral("board-1"));
}

bool execRaw(sqlite3* db, const QString& sql) {
  char* err = nullptr;
  const int rc = sqlite3_exec(db, sql.toUtf8().constData(), nullptr, nullptr, &err);
  if (err) {
    sqlite3_free(err);
  }
  return rc == SQLITE_OK;
}

bool openRawKey(sqlite3*& db, const QString& path, const QString& keyHex) {
  db = nullptr;
  if (sqlite3_open_v2(path.toUtf8().constData(), &db,
      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
    return false;
  }
  return execRaw(db, QStringLiteral("PRAGMA key = \"x'%1'\"").arg(keyHex));
}

} // namespace

class TestChatRoomSync : public QObject {
  Q_OBJECT

private slots:
  void channelsDefaultsMatchServer();
  void chatSyncCodecsRoundTripAndValidation();
  void storeMigrationFromV1AndVersionGuard();
  void storeAppendDedupAndPageBudget();
  void storeLoadsMoreThan1000Messages();
  void coreChatJoinLiveDeliveryAndLegacyCompatibility();
  void coreAccessEnforcementOnJoinAndSync();
  void coreAckRetryDedupAuthorSpoofAndInvalid();
  void coreRestartPagingAndLeaveDisconnect();
  void serverTransportOptionValidation();
};

void TestChatRoomSync::channelsDefaultsMatchServer() {
  const auto specs = CollabDefaults::defaultChannelSpecs();
  QCOMPARE(specs.size(), 4);
  QCOMPARE(specs.at(0).id, 0);
  QCOMPARE(specs.at(0).name, QStringLiteral("control"));
  QCOMPARE(specs.at(0).defaultReliability, Reliability::ReliableOrdered);
  QCOMPARE(specs.at(0).maxPayloadBytes, 64u * 1024u);
  QCOMPARE(specs.at(1).id, 1);
  QCOMPARE(specs.at(1).name, QStringLiteral("document"));
  QCOMPARE(specs.at(1).maxPayloadBytes, 256u * 1024u);
  QCOMPARE(specs.at(2).id, 2);
  QCOMPARE(specs.at(2).name, QStringLiteral("assets"));
  QCOMPARE(specs.at(2).defaultReliability, Reliability::Reliable);
  QCOMPARE(specs.at(2).maxPayloadBytes, 64u * 1024u);
  QCOMPARE(specs.at(3).id, 7);
  QCOMPARE(specs.at(3).name, QStringLiteral("presence"));
  QCOMPARE(specs.at(3).defaultReliability, Reliability::Unreliable);
  QCOMPARE(specs.at(3).maxPayloadBytes, 16u * 1024u);

  const QStringList features = CollabDefaults::defaultCollabFeatures();
  QCOMPARE(features, QStringList({ QStringLiteral("doc.text"),
    QStringLiteral("doc.whiteboard"), QStringLiteral("doc.chat"),
    QStringLiteral("media.assets"), QStringLiteral("collab.e2e.v1") }));
}

void TestChatRoomSync::chatSyncCodecsRoundTripAndValidation() {
  using namespace ChatSyncMessages;
  QString error;

  const auto joinDecoded = CollabMessages::decode(encodeChatJoin(QStringLiteral("svc-a")), &error);
  QVERIFY2(joinDecoded.has_value(), qPrintable(error));
  QCOMPARE(joinDecoded->type, QStringLiteral("chat-join"));
  QString joinService;
  QVERIFY(decodeChatJoin(joinDecoded->body, &joinService, &error));
  QCOMPARE(joinService, QStringLiteral("svc-a"));

  QJsonObject aliasJoin = joinDecoded->body;
  aliasJoin.remove(QStringLiteral("service"));
  aliasJoin.insert(QStringLiteral("serviceId"), QStringLiteral("svc-alias"));
  QVERIFY(decodeChatJoin(aliasJoin, &joinService, &error));
  QCOMPARE(joinService, QStringLiteral("svc-alias"));

  QJsonObject badJoin = joinDecoded->body;
  badJoin.insert(QStringLiteral("service"), 123);
  QVERIFY(!decodeChatJoin(badJoin, &joinService, &error));
  QJsonObject badVersion = joinDecoded->body;
  badVersion.insert(QStringLiteral("v"), 2);
  QVERIFY(!decodeChatJoin(badVersion, &joinService, &error));
  QJsonObject wrongType = joinDecoded->body;
  wrongType.insert(QStringLiteral("type"), QStringLiteral("chat-ack"));
  QVERIFY(!decodeChatJoin(wrongType, &joinService, &error));

  ChatJoinedInfo joinedIn{ QStringLiteral("svc-a"), QStringLiteral("editor"), true, 42, 3 };
  const auto joinedBytes = encodeChatJoined(joinedIn);
  const auto joinedEnvelope = CollabMessages::decode(joinedBytes, &error);
  QVERIFY(joinedEnvelope.has_value());
  ChatJoinedInfo joinedOut;
  QVERIFY(decodeChatJoined(joinedEnvelope->body, &joinedOut, &error));
  QCOMPARE(joinedOut.serviceId, joinedIn.serviceId);
  QCOMPARE(joinedOut.role, joinedIn.role);
  QCOMPARE(joinedOut.canSend, true);
  QCOMPARE(joinedOut.latestSeq, 42);
  QCOMPARE(joinedOut.oldestAvailableSeq, 3);
  QJsonObject badJoined = joinedEnvelope->body;
  badJoined.insert(QStringLiteral("canSend"), QStringLiteral("yes"));
  QVERIFY(!decodeChatJoined(badJoined, &joinedOut, &error));

  const auto reqEnvelope = CollabMessages::decode(
    encodeChatSyncRequest(QStringLiteral("svc-a"), 10, 9999), &error);
  QVERIFY(reqEnvelope.has_value());
  ChatSyncRequest reqOut;
  QVERIFY(decodeChatSyncRequest(reqEnvelope->body, &reqOut, &error));
  QCOMPARE(reqOut.afterSeq, 10);
  QCOMPARE(reqOut.limit, kMaxSyncPageLimit);
  QJsonObject negAfter = reqEnvelope->body;
  negAfter.insert(QStringLiteral("afterSeq"), -1);
  QVERIFY(!decodeChatSyncRequest(negAfter, &reqOut, &error));
  QJsonObject strLimit = reqEnvelope->body;
  strLimit.insert(QStringLiteral("limit"), QStringLiteral("ten"));
  QVERIFY(!decodeChatSyncRequest(strLimit, &reqOut, &error));

  ChatMessage item1 = makeChat(QStringLiteral("m1"), QStringLiteral("svc-a"), QStringLiteral("one"));
  item1.serverSeq = 11;
  ChatMessage item2 = makeChat(QStringLiteral("m2"), QStringLiteral("svc-a"), QStringLiteral("two"));
  item2.serverSeq = 12;
  const QVector<ChatMessage> items{ item1, item2 };
  const auto pageEnvelope = CollabMessages::decode(
    encodeChatSyncPage(QStringLiteral("svc-a"), items, 12, true, 3), &error);
  QVERIFY(pageEnvelope.has_value());
  ChatSyncPageData pageOut;
  QVERIFY(decodeChatSyncPage(pageEnvelope->body, &pageOut, &error));
  QCOMPARE(pageOut.messages.size(), 2);
  QCOMPARE(pageOut.messages.at(0).serverSeq, 11);
  QCOMPARE(pageOut.messages.at(1).id, QStringLiteral("m2"));
  QCOMPARE(pageOut.nextCursor, 12);
  QVERIFY(pageOut.hasMore);
  QCOMPARE(pageOut.oldestAvailableSeq, 3);
  QJsonObject badPage = pageEnvelope->body;
  badPage.insert(QStringLiteral("messages"), QJsonArray{ 5 });
  QVERIFY(!decodeChatSyncPage(badPage, &pageOut, &error));

  // Совместимость: старый декодер сообщений чата игнорирует serverSeq и неизвестные поля.
  QJsonObject legacyObj = item1.toJson();
  legacyObj.insert(QStringLiteral("v"), 1);
  legacyObj.insert(QStringLiteral("type"), QStringLiteral("chat-message"));
  legacyObj.insert(QStringLiteral("unknownField"), QStringLiteral("keep"));
  const auto legacyMsg = ChatMessages::decode(
    QJsonDocument(legacyObj).toJson(QJsonDocument::Compact), &error);
  QVERIFY2(legacyMsg.has_value(), qPrintable(error));
  QCOMPARE(legacyMsg->id, item1.id);
  QCOMPARE(legacyMsg->serverSeq, 11);

  // Новые типы проходят общий CollabMessages::decode без поломки legacy-маршрутизатора.
  const auto ackEnvelope = CollabMessages::decode(
    encodeChatAck(QStringLiteral("svc-a"), QStringLiteral("m1"), 11, true), &error);
  QVERIFY(ackEnvelope.has_value());
  QCOMPARE(ackEnvelope->type, QStringLiteral("chat-ack"));
  ChatAck ackOut;
  QVERIFY(decodeChatAck(ackEnvelope->body, &ackOut, &error));
  QCOMPARE(ackOut.messageId, QStringLiteral("m1"));
  QCOMPARE(ackOut.serverSeq, 11);
  QVERIFY(ackOut.duplicate);
  QJsonObject badAck = ackEnvelope->body;
  badAck.remove(QStringLiteral("messageId"));
  QVERIFY(!decodeChatAck(badAck, &ackOut, &error));
  badAck.insert(QStringLiteral("messageId"), 77);
  QVERIFY(!decodeChatAck(badAck, &ackOut, &error));

  const auto errEnvelope = CollabMessages::decode(
    encodeChatError(QStringLiteral("svc-a"), QStringLiteral("store-error"),
      QStringLiteral("retry later"), true, QStringLiteral("m9")), &error);
  QVERIFY(errEnvelope.has_value());
  ChatError errOut;
  QVERIFY(decodeChatError(errEnvelope->body, &errOut, &error));
  QCOMPARE(errOut.code, QStringLiteral("store-error"));
  QCOMPARE(errOut.reason, QStringLiteral("retry later"));
  QVERIFY(errOut.retryable);
  QCOMPARE(errOut.messageId, QStringLiteral("m9"));
  QJsonObject badErr = errEnvelope->body;
  badErr.insert(QStringLiteral("retryable"), 1);
  QVERIFY(!decodeChatError(badErr, &errOut, &error));
}

void TestChatRoomSync::storeMigrationFromV1AndVersionGuard() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("v1.db"));
  const QString keyHex = QString::fromLatin1(kDbKeyHex);
  QString error;

  {
    sqlite3* raw = nullptr;
    QVERIFY(openRawKey(raw, path, keyHex));
    QVERIFY(execRaw(raw, QStringLiteral("CREATE TABLE room_schema_version (version INTEGER NOT NULL)")));
    QVERIFY(execRaw(raw, QStringLiteral("INSERT INTO room_schema_version(version) VALUES (1)")));
    QVERIFY(execRaw(raw, QStringLiteral("CREATE TABLE room_chat (id INTEGER PRIMARY KEY AUTOINCREMENT, message_id TEXT NOT NULL, service_id TEXT NOT NULL, author TEXT NOT NULL, timestamp_ms INTEGER NOT NULL, payload_json TEXT NOT NULL)")));
    QVERIFY(execRaw(raw, QStringLiteral("CREATE UNIQUE INDEX idx_room_chat_mid ON room_chat(service_id, message_id)")));
    for (int i = 1; i <= 3; ++i) {
      ChatMessage oldMsg = makeChat(QStringLiteral("old-%1").arg(i), QStringLiteral("svc-1"),
        QStringLiteral("old text %1").arg(i));
      const QString payload = QString::fromUtf8(
        QJsonDocument(oldMsg.toJson()).toJson(QJsonDocument::Compact)).replace('\'', QStringLiteral("''"));
      const QString sql = QStringLiteral("INSERT INTO room_chat(message_id, service_id, author, timestamp_ms, payload_json) VALUES ('old-%1', 'svc-1', 'user:author', %2, '%3')")
        .arg(i).arg(oldMsg.timestampMs).arg(payload);
      QVERIFY(execRaw(raw, sql));
    }
    sqlite3_close_v2(raw);
  }

  {
    SqlCipherRoomStore store;
    QVERIFY2(store.open(path, keyHex, &error), qPrintable(error));
    QVector<ChatMessage> recent;
    QVERIFY2(store.loadRecentChat(QStringLiteral("svc-1"), 10, &recent, &error), qPrintable(error));
    QCOMPARE(recent.size(), 3);
    QSet<qint64> seqs;
    for (const auto& m : recent) {
      QVERIFY(m.serverSeq > 0);
      seqs.insert(m.serverSeq);
    }
    QCOMPARE(seqs.size(), 3);

    qint64 seqA = 0, seqB = 0;
    bool insertedA = false, insertedB = true;
    ChatMessage extra = makeChat(QStringLiteral("new-1"), QStringLiteral("svc-1"), QStringLiteral("after migration"));
    QVERIFY(store.appendChatMessageWithSeq(extra, &seqA, &insertedA, &error));
    QVERIFY(insertedA);
    QVERIFY(seqA > 3);
    QVERIFY(store.appendChatMessageWithSeq(extra, &seqB, &insertedB, &error));
    QVERIFY(!insertedB);
    QCOMPARE(seqA, seqB);
    store.close();
  }

  {
    sqlite3* raw = nullptr;
    QVERIFY(openRawKey(raw, path, keyHex));
    sqlite3_stmt* stmt = nullptr;
    QVERIFY(sqlite3_prepare_v2(raw, "SELECT version FROM room_schema_version", -1, &stmt, nullptr) == SQLITE_OK);
    QVERIFY(sqlite3_step(stmt) == SQLITE_ROW);
    QCOMPARE(sqlite3_column_int64(stmt, 0), 2);
    sqlite3_finalize(stmt);
    stmt = nullptr;
    QVERIFY(sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &stmt, nullptr) == SQLITE_OK);
    QVERIFY(sqlite3_step(stmt) == SQLITE_ROW);
    QCOMPARE(sqlite3_column_int64(stmt, 0), 2);
    sqlite3_finalize(stmt);
    sqlite3_close_v2(raw);
  }

  // Монотонность продолжается и после повторного открытия БД.
  {
    SqlCipherRoomStore store;
    QVERIFY2(store.open(path, keyHex, &error), qPrintable(error));
    qint64 seq = 0;
    QVERIFY(store.appendChatMessageWithSeq(
      makeChat(QStringLiteral("new-2"), QStringLiteral("svc-1"), QStringLiteral("again")),
      &seq, nullptr, &error));
    QVERIFY(seq >= 5);
    store.close();
  }

  // База с более новой версией схемы должна отклоняться на open.
  const QString futurePath = dir.filePath(QStringLiteral("future.db"));
  {
    sqlite3* raw = nullptr;
    QVERIFY(openRawKey(raw, futurePath, keyHex));
    QVERIFY(execRaw(raw, QStringLiteral("CREATE TABLE room_schema_version (version INTEGER NOT NULL)")));
    QVERIFY(execRaw(raw, QStringLiteral("INSERT INTO room_schema_version(version) VALUES (9)")));
    sqlite3_close_v2(raw);
  }
  SqlCipherRoomStore futureStore;
  QVERIFY(!futureStore.open(futurePath, keyHex, &error));
  QVERIFY2(error.contains(QStringLiteral("новой версией")), qPrintable(error));
}

void TestChatRoomSync::storeAppendDedupAndPageBudget() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SqlCipherRoomStore store;
  QString error;
  QVERIFY2(store.open(dir.filePath(QStringLiteral("budget.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));

  const QString serviceId = QStringLiteral("svc-budget");
  const QString longText(4096, QChar(0x0436));
  for (int i = 0; i < 100; ++i) {
    qint64 seq = 0;
    bool inserted = false;
    ChatMessage m = makeChat(QStringLiteral("m-%1").arg(i, 4, 10, QLatin1Char('0')),
      serviceId, longText);
    QVERIFY2(store.appendChatMessageWithSeq(m, &seq, &inserted, &error), qPrintable(error));
    QVERIFY(inserted);
    QCOMPARE(seq, static_cast<qint64>(i + 1));
  }
  qint64 dupSeq = 0;
  bool dupInserted = true;
  QVERIFY(store.appendChatMessageWithSeq(makeChat(QStringLiteral("m-0000"), serviceId, QStringLiteral("changed")),
    &dupSeq, &dupInserted, &error));
  QVERIFY(!dupInserted);
  QCOMPARE(dupSeq, 1);

  qint64 oldest = 0, latest = 0;
  QVERIFY(store.loadChatSeqBounds(serviceId, &oldest, &latest, &error));
  QCOMPARE(oldest, 1);
  QCOMPARE(latest, 100);

  QVector<qint64> collectedSeqs;
  qint64 cursor = 0;
  int pages = 0;
  bool byteBudgetLimited = false;
  while (true) {
    ChatSyncStorePage page;
    QVERIFY2(store.loadChatPage(serviceId, cursor, 500, &page, &error), qPrintable(error));
    ++pages;
    QVERIFY(!page.messages.isEmpty());
    QCOMPARE(page.oldestAvailableSeq, 1);
    const QByteArray encoded = ChatSyncMessages::encodeChatSyncPage(
      serviceId, page.messages, page.nextCursor, page.hasMore, page.oldestAvailableSeq);
    QVERIFY(encoded.size() <= ChatSyncMessages::kMaxChatSyncPageBytes);
    QVERIFY(encoded.size() < 60000);
    const auto envelope = CollabMessages::decode(encoded, &error);
    QVERIFY(envelope.has_value());
    ChatSyncMessages::ChatSyncPageData decodedPage;
    QVERIFY(ChatSyncMessages::decodeChatSyncPage(envelope->body, &decodedPage, &error));
    QCOMPARE(decodedPage.messages.size(), page.messages.size());

    if (page.messages.size() < 500 && page.hasMore) {
      byteBudgetLimited = true;
    }
    for (const auto& m : page.messages) {
      collectedSeqs.append(m.serverSeq);
      QCOMPARE(m.text, longText);
    }
    QVERIFY(page.nextCursor > cursor);
    cursor = page.nextCursor;
    if (!page.hasMore) {
      break;
    }
  }
  QVERIFY(byteBudgetLimited);
  QVERIFY(pages > 2);
  QCOMPARE(collectedSeqs.size(), 100);
  for (int i = 0; i < 100; ++i) {
    QCOMPARE(collectedSeqs.at(i), static_cast<qint64>(i + 1));
  }

  ChatSyncStorePage tail;
  QVERIFY(store.loadChatPage(serviceId, 100, 50, &tail, &error));
  QVERIFY(tail.messages.isEmpty());
  QVERIFY(!tail.hasMore);
  QCOMPARE(tail.nextCursor, 100);
}

void TestChatRoomSync::storeLoadsMoreThan1000Messages() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SqlCipherRoomStore store;
  QString error;
  QVERIFY2(store.open(dir.filePath(QStringLiteral("big.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));
  const QString serviceId = QStringLiteral("svc-big");
  for (int i = 1; i <= 1500; ++i) {
    QVERIFY2(store.appendChatMessage(
      makeChat(QStringLiteral("big-%1").arg(i), serviceId, QStringLiteral("text %1").arg(i)),
      &error), qPrintable(error));
  }

  QVector<qint64> seqs;
  qint64 cursor = 0;
  while (true) {
    ChatSyncStorePage page;
    QVERIFY(store.loadChatPage(serviceId, cursor, 200, &page, &error));
    for (const auto& m : page.messages) {
      seqs.append(m.serverSeq);
    }
    cursor = page.nextCursor;
    if (!page.hasMore) {
      break;
    }
  }
  QCOMPARE(seqs.size(), 1500);
  for (int i = 0; i < 1500; ++i) {
    QCOMPARE(seqs.at(i), static_cast<qint64>(i + 1));
  }
}

void TestChatRoomSync::coreChatJoinLiveDeliveryAndLegacyCompatibility() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SqlCipherRoomStore store;
  QString error;
  QVERIFY2(store.open(dir.filePath(QStringLiteral("core.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));

  const QString serviceId = QStringLiteral("svc-core-sync");
  QVERIFY(store.appendChatMessage(makeChat(QStringLiteral("pre-1"), serviceId, QStringLiteral("pre 1")), &error));
  QVERIFY(store.appendChatMessage(makeChat(QStringLiteral("pre-2"), serviceId, QStringLiteral("pre 2")), &error));
  const auto initialPolicy = makePolicy({ boolRule(QStringLiteral("all"), QStringLiteral("board.view"), true) });
  QVERIFY(store.saveService(makeDescriptor(serviceId), &error));
  QVERIFY(store.saveAccessPolicy(serviceId, initialPolicy, &error));

  RoomHarness harness;
  const PeerId peerA = makePeerId('a');
  const PeerId peerB = makePeerId('b');
  const PeerId peerC = makePeerId('c');
  const PeerId peerD = makePeerId('d');
  harness.subjects.insert(peerA, QStringLiteral("user:aaaa"));
  harness.subjects.insert(peerB, QStringLiteral("user:bbbb"));
  harness.subjects.insert(peerC, QStringLiteral("user:cccc"));
  harness.subjects.insert(peerD, QStringLiteral("user:dddd"));

  CollabRoomCoreConfig config;
  config.serverPeerIdHex = QStringLiteral("dddddddddddddddddddddddddddddddd");
  CollabRoomCore core(config, &store, harness.callbacks());
  QVERIFY2(core.initialize(&error), qPrintable(error));
  const auto policy = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("board.view"), true),
    boolRule(QStringLiteral("all"), QStringLiteral("chat.send"), true),
  });
  QHash<QString, QString> roles{ { QStringLiteral("user:bbbb"), QStringLiteral("moderator") } };
  QVERIFY2(core.addOrUpdateService(makeDescriptor(serviceId), policy, roles, &error), qPrintable(error));

  harness.outbox.clear();
  core.handleMessage(peerB, 0, encodeChatJoinPacket(serviceId));
  const auto joinedBodies = harness.bodies(peerB, QStringLiteral("chat-joined"));
  QCOMPARE(joinedBodies.size(), 1);
  ChatSyncMessages::ChatJoinedInfo joinedInfo;
  QVERIFY(ChatSyncMessages::decodeChatJoined(joinedBodies.first(), &joinedInfo, &error));
  QCOMPARE(joinedInfo.serviceId, serviceId);
  QCOMPARE(joinedInfo.role, QStringLiteral("moderator"));
  QVERIFY(joinedInfo.canSend);
  QCOMPARE(joinedInfo.latestSeq, 2);
  QCOMPARE(joinedInfo.oldestAvailableSeq, 1);

  // Legacy-клиент C входит по sync-request, D состоит в обоих наборах.
  harness.outbox.clear();
  core.handleMessage(peerC, 1, encodeSyncRequestPacket(serviceId));
  core.handleMessage(peerD, 0, encodeChatJoinPacket(serviceId));
  core.handleMessage(peerD, 1, encodeSyncRequestPacket(serviceId));
  core.handleMessage(peerA, 1, encodeSyncRequestPacket(serviceId));
  const auto legacySyncChat = harness.rawFor(peerC, QStringLiteral("chat-message"));
  QVERIFY(legacySyncChat.size() >= 2);
  for (const auto& entry : legacySyncChat) {
    QCOMPARE(entry.first, 0);
    const auto decoded = ChatMessages::decode(entry.second, &error);
    QVERIFY2(decoded.has_value(), qPrintable(error));
    QVERIFY(decoded->sync);
  }

  harness.outbox.clear();
  const ChatMessage outgoing = makeChat(QStringLiteral("live-1"), serviceId,
    QStringLiteral("hello all"), QStringLiteral("user:spoofed"));
  core.handleMessage(peerA, 0, ChatMessages::encode(outgoing));

  const auto bLive = harness.bodies(peerB, QStringLiteral("chat-message"));
  const auto cLive = harness.bodies(peerC, QStringLiteral("chat-message"));
  const auto dLive = harness.bodies(peerD, QStringLiteral("chat-message"));
  QCOMPARE(bLive.size(), 1);
  QCOMPARE(cLive.size(), 1);
  QCOMPARE(dLive.size(), 1);
  QCOMPARE(bLive.first().value(QStringLiteral("fromAuthor")).toBool(), true);
  QCOMPARE(bLive.first().value(QStringLiteral("sync")).toBool(), false);
  QVERIFY(bLive.first().value(QStringLiteral("serverSeq")).toInteger() > 0);

  for (const auto& entry : harness.rawFor(peerC, QStringLiteral("chat-message"))) {
    QCOMPARE(entry.first, 0);
    QVERIFY(ChatMessages::decode(entry.second, &error).has_value());
  }

  // Подписчик B (не в legacy peers) тоже может отправлять чат.
  harness.outbox.clear();
  core.handleMessage(peerB, 0, ChatMessages::encode(
    makeChat(QStringLiteral("live-2"), serviceId, QStringLiteral("from subscriber"))));
  QCOMPARE(harness.bodies(peerC, QStringLiteral("chat-message")).size(), 1);
  QCOMPARE(harness.bodies(peerB, QStringLiteral("chat-message")).size(), 1);
}

void TestChatRoomSync::coreAccessEnforcementOnJoinAndSync() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SqlCipherRoomStore store;
  QString error;
  QVERIFY2(store.open(dir.filePath(QStringLiteral("acl.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));

  const QString okId = QStringLiteral("svc-ok");
  const QString disabledId = QStringLiteral("svc-disabled");
  const QString guestId = QStringLiteral("svc-guest");
  const QString denyId = QStringLiteral("svc-deny");
  QVERIFY(store.appendChatMessage(makeChat(QStringLiteral("secret-1"), guestId,
    QStringLiteral("secret text")), &error));
  QVERIFY(store.appendChatMessage(makeChat(QStringLiteral("secret-2"), denyId,
    QStringLiteral("deny text")), &error));

  RoomHarness harness;
  const PeerId stranger = makePeerId('e');
  const PeerId member = makePeerId('f');
  harness.subjects.insert(stranger, QStringLiteral("user:stranger"));
  harness.subjects.insert(member, QStringLiteral("user:member"));

  CollabRoomCoreConfig config;
  config.serverPeerIdHex = QStringLiteral("dddddddddddddddddddddddddddddddd");
  CollabRoomCore core(config, &store, harness.callbacks());
  QVERIFY2(core.initialize(&error), qPrintable(error));

  const auto allowView = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("board.view"), true),
    boolRule(QStringLiteral("all"), QStringLiteral("chat.send"), true),
  });
  QVERIFY(core.addOrUpdateService(makeDescriptor(okId), allowView, {}, &error));
  QVERIFY(core.addOrUpdateService(makeDescriptor(disabledId, false), allowView, {}, &error));

  ServiceDescriptor guestDesc = makeDescriptor(guestId);
  guestDesc.trustMode = ServiceTrustMode::GuestRoom;
  QVERIFY(core.addOrUpdateService(guestDesc, allowView, {}, &error));

  ServiceDescriptor denyDesc = makeDescriptor(denyId);
  const auto denyView = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("board.view"), false),
  });
  QVERIFY(core.addOrUpdateService(denyDesc, denyView, {}, &error));

  auto expectError = [&](const PeerId& peer, const QString& code) {
    const auto errs = harness.bodies(peer, QStringLiteral("chat-error"));
    QVERIFY(!errs.isEmpty());
    ChatSyncMessages::ChatError decoded;
    QVERIFY(ChatSyncMessages::decodeChatError(errs.last(), &decoded, &error));
    QCOMPARE(decoded.code, code);
    QCOMPARE(decoded.retryable, false);
  };

  harness.outbox.clear();
  core.handleMessage(stranger, 0, encodeChatJoinPacket(QStringLiteral("svc-missing")));
  expectError(stranger, QStringLiteral("room-not-found"));

  harness.outbox.clear();
  core.handleMessage(stranger, 0, encodeChatJoinPacket(disabledId));
  expectError(stranger, QStringLiteral("room-disabled"));

  for (const QString& sid : { guestId, denyId }) {
    harness.outbox.clear();
    core.handleMessage(stranger, 0, encodeChatJoinPacket(sid));
    expectError(stranger, QStringLiteral("access-denied"));
    harness.outbox.clear();
    core.handleMessage(stranger, 0, ChatSyncMessages::encodeChatSyncRequest(sid, 0, 100));
    expectError(stranger, QStringLiteral("access-denied"));
    QCOMPARE(harness.bodies(stranger, QStringLiteral("chat-sync-page")).size(), 0);
  }

  harness.outbox.clear();
  core.handleMessage(stranger, 0, ChatSyncMessages::encodeChatSyncRequest(disabledId, 0, 10));
  expectError(stranger, QStringLiteral("room-disabled"));
  harness.outbox.clear();
  core.handleMessage(stranger, 0, ChatSyncMessages::encodeChatSyncRequest(QStringLiteral("svc-missing"), 0, 10));
  expectError(stranger, QStringLiteral("room-not-found"));

  // Участник GuestRoom с ролью входит, после удаления роли следующий sync запрещён.
  harness.outbox.clear();
  const QHash<QString, QString> memberRoles{ { QStringLiteral("user:member"), QStringLiteral("reader") } };
  QVERIFY(core.addOrUpdateService(guestDesc, allowView, memberRoles, &error));
  core.handleMessage(member, 0, encodeChatJoinPacket(guestId));
  QCOMPARE(harness.bodies(member, QStringLiteral("chat-joined")).size(), 1);

  harness.outbox.clear();
  QVERIFY(core.addOrUpdateService(guestDesc, allowView, {}, &error));
  core.handleMessage(member, 0, ChatSyncMessages::encodeChatSyncRequest(guestId, 0, 50));
  expectError(member, QStringLiteral("access-denied"));
  QCOMPARE(harness.bodies(member, QStringLiteral("chat-sync-page")).size(), 0);

  // Проверка границ и пагинации корректного сервиса: afterSeq < 0 отклоняется кодеком/сервером.
  harness.outbox.clear();
  QJsonObject badReq{ { QStringLiteral("v"), 1 },
    { QStringLiteral("type"), QStringLiteral("chat-sync-request") },
    { QStringLiteral("service"), okId }, { QStringLiteral("afterSeq"), -5 } };
  core.handleMessage(stranger, 0, QJsonDocument(badReq).toJson(QJsonDocument::Compact));
  QCOMPARE(harness.bodies(stranger, QStringLiteral("chat-sync-page")).size(), 0);
}

void TestChatRoomSync::coreAckRetryDedupAuthorSpoofAndInvalid() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SqlCipherRoomStore store;
  QString error;
  QVERIFY2(store.open(dir.filePath(QStringLiteral("ack.db")),
    QString::fromLatin1(kDbKeyHex), &error), qPrintable(error));

  const QString serviceId = QStringLiteral("svc-ack");
  RoomHarness harness;
  const PeerId peerA = makePeerId('a');
  const PeerId peerB = makePeerId('b');
  const QString subjectA = QStringLiteral("user:author-a");
  harness.subjects.insert(peerA, subjectA);
  harness.subjects.insert(peerB, QStringLiteral("user:author-b"));

  CollabRoomCoreConfig config;
  config.serverPeerIdHex = QStringLiteral("dddddddddddddddddddddddddddddddd");
  CollabRoomCore core(config, &store, harness.callbacks());
  QVERIFY2(core.initialize(&error), qPrintable(error));
  ServiceDescriptor chatDesc = makeDescriptor(serviceId);
  chatDesc.document.documentClass = QStringLiteral("collab-chat");
  auto policy = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("chat.read"), true),
    boolRule(QStringLiteral("all"), QStringLiteral("chat.send"), true),
  }, DocumentRights::declarationsFor(chatDesc.document.documentClass));
  QVERIFY(core.addOrUpdateService(chatDesc, policy, {}, &error));

  core.handleMessage(peerA, 1, encodeSyncRequestPacket(serviceId));
  core.handleMessage(peerB, 0, encodeChatJoinPacket(serviceId));

  harness.outbox.clear();
  ChatMessage m1 = makeChat(QStringLiteral("m-retry-1"), serviceId,
    QStringLiteral("first payload"), QStringLiteral("user:spoofed-author"));
  const QByteArray wire = ChatMessages::encode(m1);
  core.handleMessage(peerA, 0, wire);

  const auto acks1 = harness.bodies(peerA, QStringLiteral("chat-ack"));
  QCOMPARE(acks1.size(), 1);
  ChatSyncMessages::ChatAck ack1;
  QVERIFY(ChatSyncMessages::decodeChatAck(acks1.first(), &ack1, &error));
  QCOMPARE(ack1.messageId, m1.id);
  QVERIFY(ack1.serverSeq > 0);
  QVERIFY(!ack1.duplicate);
  QCOMPARE(harness.bodies(peerB, QStringLiteral("chat-message")).size(), 1);

  QVector<ChatMessage> rows;
  QVERIFY(store.loadRecentChat(serviceId, 10, &rows, &error));
  QCOMPARE(rows.size(), 1);
  QCOMPARE(rows.first().author, subjectA);
  QCOMPARE(rows.first().serverSeq, ack1.serverSeq);

  // Повтор после потери ACK: duplicate=true, повторной live-рассылки нет, строка одна.
  harness.outbox.clear();
  core.handleMessage(peerA, 0, wire);
  const auto acks2 = harness.bodies(peerA, QStringLiteral("chat-ack"));
  QCOMPARE(acks2.size(), 1);
  ChatSyncMessages::ChatAck ack2;
  QVERIFY(ChatSyncMessages::decodeChatAck(acks2.first(), &ack2, &error));
  QCOMPARE(ack2.serverSeq, ack1.serverSeq);
  QVERIFY(ack2.duplicate);
  QCOMPARE(harness.bodies(peerB, QStringLiteral("chat-message")).size(), 0);
  QVERIFY(store.loadRecentChat(serviceId, 10, &rows, &error));
  QCOMPARE(rows.size(), 1);

  // Невалидный текст с id даёт chat-error invalid-message автору.
  harness.outbox.clear();
  ChatMessage invalid = m1;
  invalid.id = QStringLiteral("m-bad");
  invalid.text = QString();
  QJsonObject invalidObj = invalid.toJson();
  invalidObj.insert(QStringLiteral("v"), 1);
  invalidObj.insert(QStringLiteral("type"), QStringLiteral("chat-message"));
  core.handleMessage(peerA, 0, QJsonDocument(invalidObj).toJson(QJsonDocument::Compact));
  const auto invalidErrs = harness.bodies(peerA, QStringLiteral("chat-error"));
  QCOMPARE(invalidErrs.size(), 1);
  ChatSyncMessages::ChatError invalidErr;
  QVERIFY(ChatSyncMessages::decodeChatError(invalidErrs.first(), &invalidErr, &error));
  QCOMPARE(invalidErr.code, QStringLiteral("invalid-message"));
  QCOMPARE(invalidErr.messageId, QStringLiteral("m-bad"));
  QVERIFY(!invalidErr.retryable);

  // Запрет chat.send даёт и access-denied, и chat-error для outbox нового клиента.
  policy = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("chat.read"), true),
    boolRule(QStringLiteral("all"), QStringLiteral("chat.send"), true),
    boolRule(QStringLiteral("user:author-b"), QStringLiteral("chat.send"), false),
  }, DocumentRights::declarationsFor(chatDesc.document.documentClass));
  QVERIFY(core.addOrUpdateService(chatDesc, policy, {}, &error));
  harness.outbox.clear();
  core.handleMessage(peerB, 0, ChatMessages::encode(
    makeChat(QStringLiteral("m-denied"), serviceId, QStringLiteral("denied"))));
  QCOMPARE(harness.bodies(peerB, QStringLiteral("access-denied")).size(), 1);
  const auto denyErrs = harness.bodies(peerB, QStringLiteral("chat-error"));
  QCOMPARE(denyErrs.size(), 1);
  QVERIFY(ChatSyncMessages::decodeChatError(denyErrs.first(), &invalidErr, &error));
  QCOMPARE(invalidErr.code, QStringLiteral("access-denied"));
  QCOMPARE(invalidErr.messageId, QStringLiteral("m-denied"));
  QVERIFY(!invalidErr.retryable);
}

void TestChatRoomSync::coreRestartPagingAndLeaveDisconnect() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString dbPath = dir.filePath(QStringLiteral("restart.db"));
  const QString serviceId = QStringLiteral("svc-restart");
  const QString keyHex = QString::fromLatin1(kDbKeyHex);
  QString error;

  CollabRoomCoreConfig config;
  config.serverPeerIdHex = QStringLiteral("dddddddddddddddddddddddddddddddd");
  const auto policy = makePolicy({
    boolRule(QStringLiteral("all"), QStringLiteral("board.view"), true),
    boolRule(QStringLiteral("all"), QStringLiteral("chat.send"), true),
  });

  const PeerId peerA = makePeerId('a');
  const PeerId peerB = makePeerId('b');
  RoomHarness harness;
  harness.subjects.insert(peerA, QStringLiteral("user:restart-a"));
  harness.subjects.insert(peerB, QStringLiteral("user:restart-b"));

  {
    SqlCipherRoomStore store;
    QVERIFY2(store.open(dbPath, keyHex, &error), qPrintable(error));
    CollabRoomCore core(config, &store, harness.callbacks());
    QVERIFY2(core.initialize(&error), qPrintable(error));
    QHash<QString, QString> roles{ { QStringLiteral("user:restart-a"), QStringLiteral("writer") } };
    QVERIFY2(core.addOrUpdateService(makeDescriptor(serviceId), policy, roles, &error), qPrintable(error));
    for (int i = 1; i <= 1200; ++i) {
      QVERIFY(store.appendChatMessage(makeChat(
        QStringLiteral("pre-%1").arg(i, 4, 10, QLatin1Char('0')),
        serviceId, QStringLiteral("history %1").arg(i)), &error));
    }
    store.close();
  }

  {
    SqlCipherRoomStore store;
    QVERIFY2(store.open(dbPath, keyHex, &error), qPrintable(error));
    CollabRoomCore core(config, &store, harness.callbacks());
    QVERIFY2(core.initialize(&error), qPrintable(error));
    // В память ChatJournal при старте загружено только 1000 сообщений.
    QCOMPARE(core.statusSummary().value(QStringLiteral("rooms")).toArray().first()
      .toObject().value(QStringLiteral("chatMessages")).toInt(), 1000);

    core.handleMessage(peerA, 0, encodeChatJoinPacket(serviceId));
    harness.outbox.clear();
    core.handleMessage(peerA, 0, ChatMessages::encode(
      makeChat(QStringLiteral("after-restart"), serviceId, QStringLiteral("new after restart"))));
    const auto acks = harness.bodies(peerA, QStringLiteral("chat-ack"));
    QCOMPARE(acks.size(), 1);
    ChatSyncMessages::ChatAck ack;
    QVERIFY(ChatSyncMessages::decodeChatAck(acks.first(), &ack, &error));
    QVERIFY(ack.serverSeq > 1200);
    QCOMPARE(ack.serverSeq, 1201);

    // Пагинация по персистентному хранилищу возвращает все 1201, включая старше 1000.
    QVector<qint64> allSeqs;
    qint64 cursor = 0;
    while (true) {
      harness.outbox.clear();
      core.handleMessage(peerA, 0, ChatSyncMessages::encodeChatSyncRequest(
        serviceId, cursor, 500));
      const auto pages = harness.bodies(peerA, QStringLiteral("chat-sync-page"));
      QCOMPARE(pages.size(), 1);
      ChatSyncMessages::ChatSyncPageData page;
      QVERIFY(ChatSyncMessages::decodeChatSyncPage(pages.first(), &page, &error));
      for (const auto& m : page.messages) {
        allSeqs.append(m.serverSeq);
      }
      cursor = page.nextCursor;
      if (!page.hasMore) {
        break;
      }
    }
    QCOMPARE(allSeqs.size(), 1201);
    for (int i = 0; i < 1201; ++i) {
      QCOMPARE(allSeqs.at(i), static_cast<qint64>(i + 1));
    }

    // После service-leave роль в БД остаётся, live-доставка прекращается.
    core.handleMessage(peerB, 0, encodeChatJoinPacket(serviceId));
    QJsonObject leaveObj{ { QStringLiteral("v"), 1 },
      { QStringLiteral("type"), QStringLiteral("service-leave") },
      { QStringLiteral("service"), serviceId } };
    core.handleMessage(peerA, 0, QJsonDocument(leaveObj).toJson(QJsonDocument::Compact));

    harness.outbox.clear();
    core.handleMessage(peerB, 0, ChatMessages::encode(
      makeChat(QStringLiteral("after-leave"), serviceId, QStringLiteral("from b"))));
    QCOMPARE(harness.bodies(peerA, QStringLiteral("chat-message")).size(), 0);
    QCOMPARE(harness.bodies(peerB, QStringLiteral("chat-message")).size(), 1);

    QHash<QString, QString> dbRoles;
    QVERIFY2(store.loadRoles(serviceId, &dbRoles, &error), qPrintable(error));
    QCOMPARE(dbRoles.value(QStringLiteral("user:restart-a")), QStringLiteral("writer"));

    // Повторный вход и разрыв соединения: наборы live-доставки очищаются, роль в БД сохраняется.
    harness.outbox.clear();
    core.handleMessage(peerA, 0, encodeChatJoinPacket(serviceId));
    core.onPeerDisconnected(peerA);
    harness.outbox.clear();
    core.handleMessage(peerB, 0, ChatMessages::encode(
      makeChat(QStringLiteral("after-disconnect"), serviceId, QStringLiteral("from b 2"))));
    QCOMPARE(harness.bodies(peerA, QStringLiteral("chat-message")).size(), 0);
    QVERIFY(store.loadRoles(serviceId, &dbRoles, &error));
    QCOMPARE(dbRoles.value(QStringLiteral("user:restart-a")), QStringLiteral("writer"));
    store.close();
  }
}

void TestChatRoomSync::serverTransportOptionValidation() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QString error;

  CollabRoomServer::Options missingTls;
  missingTls.dataDir = dir.filePath(QStringLiteral("tcp-missing-tls"));
  missingTls.transport = QStringLiteral("tcp");
  missingTls.port = 0;
  CollabRoomServer tcpNoTls(missingTls);
  QVERIFY(!tcpNoTls.start(&error));
  QVERIFY2(error.contains(QStringLiteral("--tls-cert")), qPrintable(error));
  QVERIFY(!tcpNoTls.isRunning());

  CollabRoomServer::Options unknown;
  unknown.dataDir = dir.filePath(QStringLiteral("unknown-transport"));
  unknown.transport = QStringLiteral("carrier-pigeon");
  CollabRoomServer badTransport(unknown);
  QVERIFY(!badTransport.start(&error));
  QVERIFY(!error.isEmpty());
}

QTEST_MAIN(TestChatRoomSync)
#include "test_chat_room_sync.moc"
