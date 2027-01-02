#include "Content/ChatClientModule/store/i_chat_client_store.h"
#include "Content/ChatClientModule/store/in_memory_chat_client_store.h"
#include "Content/ChatClientModule/store/sqlcipher_chat_client_store.h"

#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <functional>

namespace {

ChatMessage makeMessage(const QString& id, const QString& serviceId, qint64 seq,
  const QString& text) {
  ChatMessage m;
  m.id = id;
  m.serviceId = serviceId;
  m.serverSeq = seq;
  m.author = QStringLiteral("author-") + id;
  m.authorName = QStringLiteral("Автор");
  m.text = text;
  m.timestampMs = 1700000000000LL + seq * 1000;
  return m;
}

ChatCursorKey cursorKey(const QString& account, const QString& server) {
  return ChatCursorKey{ account, server, QStringLiteral("room-alpha") };
}

QByteArray randomKeyHex() {
  QByteArray bytes(32, Qt::Uninitialized);
  for (int i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
  }
  return bytes.toHex();
}

void runContractChecks(IChatClientStore* store, const QString& path,
  const QByteArray& keyHex,
  const std::function<void(bool)>* fakeWriteFailure) {
  QString error;
  const ChatCursorKey mainKey = cursorKey(QStringLiteral("acc-1"),
    QStringLiteral("srv-1"));
  qint64 cursor = -1;
  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 0);

  const QVector<ChatMessage> page1 = {
    makeMessage(QStringLiteral("m1"), mainKey.roomId, 101, QStringLiteral("text 1")),
    makeMessage(QStringLiteral("m2"), mainKey.roomId, 102, QStringLiteral("text 2")),
    makeMessage(QStringLiteral("m3"), mainKey.roomId, 103, QStringLiteral("text 3"))
  };
  QVERIFY2(store->saveMessagesPage(mainKey, page1, 103, &error), qPrintable(error));
  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 103);

  // Повтор страницы и перекрывающееся живое сообщение не создают дублей.
  QVector<ChatMessage> m3dup{ page1.at(2) };
  m3dup[0].text = QStringLiteral("text 3 live");
  QVector<ChatMessage> overlap = m3dup;
  overlap.append(makeMessage(QStringLiteral("m4"), mainKey.roomId, 104,
    QStringLiteral("text 4")));
  QVERIFY2(store->saveMessagesPage(mainKey, overlap, 104, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(mainKey, page1 + overlap, 104, &error),
    qPrintable(error));

  QVector<ChatMessage> history;
  QVERIFY2(store->loadHistory(mainKey.roomId, 0, &history, &error),
    qPrintable(error));
  QCOMPARE(history.size(), 4);
  for (int i = 0; i < history.size(); ++i) {
    QCOMPARE(history.at(i).serverSeq, static_cast<qint64>(101 + i));
    QCOMPARE(history.at(i).id, QStringLiteral("m%1").arg(i + 1));
  }
  QCOMPARE(history.at(2).text, QStringLiteral("text 3 live"));

  qint64 seq = 0;
  QVERIFY(store->containsMessage(mainKey.roomId, QStringLiteral("m2"), &seq));
  QCOMPARE(seq, 102);
  QVERIFY(!store->containsMessage(mainKey.roomId, QStringLiteral("absent")));

  QVERIFY2(store->loadHistory(mainKey.roomId, 2, &history, &error),
    qPrintable(error));
  QCOMPARE(history.size(), 2);
  QCOMPARE(history.at(0).id, QStringLiteral("m3"));
  QCOMPARE(history.at(1).id, QStringLiteral("m4"));

  // Курсор никогда не откатывается назад.
  const QVector<ChatMessage> m5{ makeMessage(QStringLiteral("m5"),
    mainKey.roomId, 105, QStringLiteral("text 5")) };
  QVERIFY2(store->saveMessagesPage(mainKey, m5, 500, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(mainKey, QVector<ChatMessage>{ page1.first() },
    100, &error), qPrintable(error));
  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 500);

  // Отрицательный курсор отклоняется без изменения истории.
  const QVector<ChatMessage> m6{ makeMessage(QStringLiteral("m6"),
    mainKey.roomId, 106, QStringLiteral("text 6")) };
  QVERIFY(!store->saveMessagesPage(mainKey, m6, -1, &error));
  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 500);
  QVERIFY(!store->containsMessage(mainKey.roomId, QStringLiteral("m6")));

  // Сбой записи не продвигает курсор и не портит историю.
  if (fakeWriteFailure) {
    (*fakeWriteFailure)(true);
    QVERIFY(!store->saveMessagesPage(mainKey, m6, 600, &error));
    ChatOutboxItem pending;
    pending.serviceId = mainKey.roomId;
    pending.messageId = QStringLiteral("x-write-fail");
    pending.text = QStringLiteral("no");
    pending.createdAtMs = 1;
    QVERIFY(!store->enqueueOutbox(pending, &error));
    QVERIFY(!store->markOutboxAttempt(mainKey.roomId, QStringLiteral("mA"),
      QStringLiteral("err"), false, &error));
    QVERIFY(!store->removeOutbox(mainKey.roomId, QStringLiteral("mA"), &error));
    (*fakeWriteFailure)(false);
  }
  else {
    store->close();
    QVERIFY(!store->isOpen());
    QVERIFY(!store->saveMessagesPage(mainKey, m6, 600, &error));
    QVERIFY2(store->open(path, keyHex, &error), qPrintable(error));
  }

  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 500);
  QVERIFY2(store->loadHistory(mainKey.roomId, 0, &history, &error),
    qPrintable(error));
  QCOMPARE(history.size(), 5);
  QVERIFY(!store->containsMessage(mainKey.roomId, QStringLiteral("m6")));

  // После восстановления страница сохраняется, история полная без дублей.
  QVERIFY2(store->saveMessagesPage(mainKey, m6, 600, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(mainKey, m6, 600, &error), qPrintable(error));
  QVERIFY2(store->loadHistory(mainKey.roomId, 0, &history, &error),
    qPrintable(error));
  QCOMPARE(history.size(), 6);
  QVERIFY2(store->loadCursor(mainKey, &cursor, &error), qPrintable(error));
  QCOMPARE(cursor, 600);

  // Четыре независимых курсора по (accountUserHash, serverIdentity) для одной комнаты.
  const ChatCursorKey kA = cursorKey(QStringLiteral("acc-A"), QStringLiteral("srv-1"));
  const ChatCursorKey kB = cursorKey(QStringLiteral("acc-B"), QStringLiteral("srv-1"));
  const ChatCursorKey kC = cursorKey(QStringLiteral("acc-A"), QStringLiteral("srv-2"));
  const ChatCursorKey kD = cursorKey(QStringLiteral("acc-B"), QStringLiteral("srv-2"));
  QVERIFY2(store->saveMessagesPage(kA, {}, 11, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(kB, {}, 22, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(kC, {}, 33, &error), qPrintable(error));
  QVERIFY2(store->saveMessagesPage(kD, {}, 44, &error), qPrintable(error));
  qint64 cA = -1, cB = -1, cC = -1, cD = -1, cMain = -1;
  QVERIFY(store->loadCursor(kA, &cA, &error));
  QVERIFY(store->loadCursor(kB, &cB, &error));
  QVERIFY(store->loadCursor(kC, &cC, &error));
  QVERIFY(store->loadCursor(kD, &cD, &error));
  QVERIFY(store->loadCursor(mainKey, &cMain, &error));
  QCOMPARE(cA, 11);
  QCOMPARE(cB, 22);
  QCOMPARE(cC, 33);
  QCOMPARE(cD, 44);
  QCOMPARE(cMain, 600);

  // Outbox: FIFO с одинаковым createdAtMs, сохранение при повторном enqueue,
  // попытки без удаления, точечное удаление.
  ChatOutboxItem a;
  a.serviceId = QStringLiteral("room-outbox");
  a.messageId = QStringLiteral("out-A");
  a.text = QStringLiteral("сообщение А");
  a.authorName = QStringLiteral("Автор А");
  a.createdAtMs = 1000;

  ChatOutboxItem b = a;
  b.messageId = QStringLiteral("out-B");
  b.text = QStringLiteral("сообщение Б");

  ChatOutboxItem c = a;
  c.messageId = QStringLiteral("out-C");
  c.text = QStringLiteral("сообщение В");
  c.createdAtMs = 1001;

  QVERIFY2(store->enqueueOutbox(a, &error), qPrintable(error));
  QVERIFY2(store->enqueueOutbox(b, &error), qPrintable(error));
  QVERIFY2(store->enqueueOutbox(c, &error), qPrintable(error));

  ChatOutboxItem aAgain = a;
  aAgain.text = QStringLiteral("другое текст");
  aAgain.createdAtMs = 99999;
  aAgain.attempts = 5;
  QVERIFY2(store->enqueueOutbox(aAgain, &error), qPrintable(error));

  QVector<ChatOutboxItem> outbox;
  QVERIFY2(store->listOutbox(QStringLiteral("room-outbox"), &outbox, &error),
    qPrintable(error));
  QCOMPARE(outbox.size(), 3);
  QCOMPARE(outbox.at(0).messageId, QStringLiteral("out-A"));
  QCOMPARE(outbox.at(0).text, a.text);
  QCOMPARE(outbox.at(0).createdAtMs, 1000);
  QCOMPARE(outbox.at(0).attempts, 0);
  QCOMPARE(outbox.at(1).messageId, QStringLiteral("out-B"));
  QCOMPARE(outbox.at(2).messageId, QStringLiteral("out-C"));

  ChatOutboxItem other = a;
  other.serviceId = QStringLiteral("room-other");
  other.messageId = QStringLiteral("out-other");
  QVERIFY2(store->enqueueOutbox(other, &error), qPrintable(error));
  QVERIFY2(store->listOutbox(QString(), &outbox, &error), qPrintable(error));
  QCOMPARE(outbox.size(), 4);
  QVERIFY2(store->listOutbox(QStringLiteral("room-other"), &outbox, &error),
    qPrintable(error));
  QCOMPARE(outbox.size(), 1);

  QVERIFY2(store->markOutboxAttempt(a.serviceId, a.messageId,
    QStringLiteral("network timeout"), false, &error), qPrintable(error));
  QVERIFY2(store->markOutboxAttempt(a.serviceId, a.messageId,
    QStringLiteral("permanent"), true, &error), qPrintable(error));
  QVERIFY2(store->listOutbox(a.serviceId, &outbox, &error), qPrintable(error));
  QCOMPARE(outbox.size(), 3);
  QCOMPARE(outbox.at(0).attempts, 2);
  QCOMPARE(outbox.at(0).failed, true);
  QCOMPARE(outbox.at(0).lastError, QStringLiteral("permanent"));

  QVERIFY2(store->removeOutbox(b.serviceId, b.messageId, &error), qPrintable(error));
  QVERIFY2(store->listOutbox(a.serviceId, &outbox, &error), qPrintable(error));
  QCOMPARE(outbox.size(), 2);
  QCOMPARE(outbox.at(0).messageId, QStringLiteral("out-A"));
  QCOMPARE(outbox.at(1).messageId, QStringLiteral("out-C"));

  // После close/open на том же экземпляре очередь и попытки сохраняются.
  store->close();
  QVERIFY(!store->isOpen());
  QVERIFY2(store->open(path, keyHex, &error), qPrintable(error));
  QVERIFY2(store->listOutbox(a.serviceId, &outbox, &error), qPrintable(error));
  QCOMPARE(outbox.size(), 2);
  QCOMPARE(outbox.at(0).messageId, QStringLiteral("out-A"));
  QCOMPARE(outbox.at(0).attempts, 2);
  QCOMPARE(outbox.at(1).messageId, QStringLiteral("out-C"));
}

} // namespace

class TestChatClientStore : public QObject {
  Q_OBJECT

private slots:
  void sqlCipherContract() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString path = temp.path() + QStringLiteral("/chat_client.db");
    const QByteArray keyHex = randomKeyHex();
    SqlCipherChatClientStore store;
    QString error;
    QVERIFY2(store.open(path, keyHex, &error), qPrintable(error));
    runContractChecks(&store, path, keyHex, nullptr);
  }

  void inMemoryContract() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    InMemoryChatClientStore store;
    std::function<void(bool)> setFail = [&store](bool value) {
      store.failWrites = value;
    };
    const QByteArray keyHex = randomKeyHex();
    QString error;
    QVERIFY2(store.open(temp.path() + QStringLiteral("/mem.db"), keyHex, &error),
      qPrintable(error));
    runContractChecks(&store, QString(), keyHex, &setFail);
  }

  void sqlCipherPersistenceAndKeyValidation() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString path = temp.path() + QStringLiteral("/sub/dir/persist_chat.db");
    const QByteArray keyHex = randomKeyHex();
    const ChatCursorKey key = cursorKey(QStringLiteral("acc-persist"),
      QStringLiteral("srv-persist"));
    const QString secretText = QStringLiteral("Секретный текст сообщения 4242");
    QString error;

    {
      SqlCipherChatClientStore store;
      QVERIFY2(store.open(path, keyHex, &error), qPrintable(error));
      const QVector<ChatMessage> page{
        makeMessage(QStringLiteral("p1"), key.roomId, 10, secretText),
        makeMessage(QStringLiteral("p2"), key.roomId, 20, QStringLiteral("second"))
      };
      QVERIFY2(store.saveMessagesPage(key, page, 20, &error), qPrintable(error));
      ChatOutboxItem outboxItem;
      outboxItem.serviceId = key.roomId;
      outboxItem.messageId = QStringLiteral("persist-out");
      outboxItem.text = QStringLiteral("offline item");
      outboxItem.createdAtMs = 12345;
      QVERIFY2(store.enqueueOutbox(outboxItem, &error), qPrintable(error));
      store.close();
      QVERIFY(!store.isOpen());
    }

    // Проверяем, что файл и WAL на диске действительно зашифрованы.
    QFile rawDb(path);
    QVERIFY(rawDb.open(QIODevice::ReadOnly));
    QVERIFY(!rawDb.readAll().contains(secretText.toUtf8()));
    rawDb.close();
    const QString walPath = path + QStringLiteral("-wal");
    if (QFile::exists(walPath)) {
      QFile rawWal(walPath);
      QVERIFY(rawWal.open(QIODevice::ReadOnly));
      QVERIFY(!rawWal.readAll().contains(secretText.toUtf8()));
      rawWal.close();
    }

    // Новый экземпляр с тем же ключом видит историю, курсор и outbox.
    {
      SqlCipherChatClientStore reopened;
      QVERIFY2(reopened.open(path, keyHex, &error), qPrintable(error));
      QVector<ChatMessage> history;
      QVERIFY2(reopened.loadHistory(key.roomId, 0, &history, &error),
        qPrintable(error));
      QCOMPARE(history.size(), 2);
      QCOMPARE(history.at(0).id, QStringLiteral("p1"));
      QCOMPARE(history.at(0).serverSeq, 10);
      QCOMPARE(history.at(0).text, secretText);
      QCOMPARE(history.at(1).serverSeq, 20);
      qint64 cursor = -1;
      QVERIFY(reopened.loadCursor(key, &cursor, &error));
      QCOMPARE(cursor, 20);
      QVector<ChatOutboxItem> outbox;
      QVERIFY(reopened.listOutbox(QString(), &outbox, &error));
      QCOMPARE(outbox.size(), 1);
      QCOMPARE(outbox.at(0).messageId, QStringLiteral("persist-out"));
      reopened.close();
    }

    // Неверный ключ не открывает БД.
    {
      SqlCipherChatClientStore wrongKey;
      const QByteArray wrongHex = QByteArray(64, '1');
      QVERIFY(wrongHex != keyHex);
      QVERIFY(!wrongKey.open(path, wrongHex, &error));
      QVERIFY(!wrongKey.isOpen());
    }

    // Невалидный hex отклоняется, а строка ключа не попадает в текст ошибки.
    SqlCipherChatClientStore invalid;
    const QByteArray badHex("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz");
    QVERIFY(!invalid.open(path, badHex, &error));
    QVERIFY(!error.contains(QString::fromLatin1(badHex)));
    QVERIFY(!invalid.open(path, QByteArray(""), &error));
    QVERIFY(!invalid.open(path, QByteArray("abc"), &error));
    QVERIFY(!invalid.isOpen());
  }
};

QTEST_MAIN(TestChatClientStore)
#include "test_chat_client_store.moc"
