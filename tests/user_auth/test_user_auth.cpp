#include "Libs/UserAuth/user_auth_service.h"

#include "Libs/Identity/identity.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtTest/QtTest>

#include <sqlite3.h>

#include <memory>

namespace {

bool execSql(sqlite3* db, const QByteArray& sql) {
  return sqlite3_exec(db, sql.constData(), nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool sqlCipherKeyWorks(const QString& path, const QByteArray& keyHex) {
  sqlite3* db = nullptr;
  bool ok = sqlite3_open_v2(path.toUtf8().constData(), &db,
    SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK;
  if (ok) {
    const QByteArray pragma = QByteArrayLiteral("PRAGMA key = \"x'")
      + keyHex + QByteArrayLiteral("'\"");
    ok = execSql(db, pragma) && execSql(db, "SELECT count(*) FROM sqlite_master");
  }
  if (db) {
    sqlite3_close_v2(db);
  }
  return ok;
}

} // namespace

class TestUserAuth : public QObject {
  Q_OBJECT

private:
  QString _wordlistPath;

  std::unique_ptr<UserAuthService> makeAuth(const QString& rootDir) {
    return std::make_unique<UserAuthService>(rootDir, _wordlistPath);
  }

private slots:
  void initTestCase() {
    _wordlistPath = QStringLiteral(RED_TEST_BIP39_WORDLIST);
    QVERIFY2(QFileInfo::exists(_wordlistPath), qPrintable(_wordlistPath));
  }

  void registerCreatesProfileAndSession() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    auto auth = makeAuth(temp.path());
    QSignalSpy loggedInSpy(auth.get(), &UserAuthService::loggedIn);
    QSignalSpy loggedOutSpy(auth.get(), &UserAuthService::loggedOut);

    const QString password = QStringLiteral("SecretPass!42");
    QStringList words;
    QString error;
    QVERIFY2(auth->registerUser(QStringLiteral("Alice"), password, &words,
      QStringLiteral("Алиса"), {}, &error), qPrintable(error));

    QCOMPARE(loggedInSpy.count(), 1);
    QCOMPARE(loggedOutSpy.count(), 0);
    QVERIFY(auth->isAuthenticated());
    const auto s = auth->session();
    QVERIFY(s != nullptr);
    QVERIFY(s->isValid());
    QVERIFY(s->keys.isValid());
    QCOMPARE(words.size(), 12);
    QCOMPARE(s->storeKey.size(), 32);
    QCOMPARE(s->card.displayName, QStringLiteral("Алиса"));
    QVERIFY(Identity::verifyCard(s->card));
    QCOMPARE(s->profileDir.absolutePath(),
      QDir::cleanPath(temp.path() + QStringLiteral("/users/") + s->userHash));
    QVERIFY(QFile::exists(s->profileDir.filePath(QStringLiteral("auth.enc"))));
    QVERIFY(QFile::exists(s->profileDir.filePath(QStringLiteral("identity.json"))));

    const QByteArray signature = auth->signMessage(QByteArrayLiteral("ping"));
    QVERIFY(!signature.isEmpty());
    QVERIFY(Identity::verify(s->keys.signPublicKey, QByteArrayLiteral("ping"),
      signature));

    // Ключ storeKey пригоден для SQLCipher (сырой hex ключ 32 байта).
    const QString dbPath = temp.path() + QStringLiteral("/wallet_test.db");
    const QByteArray hexKey = s->storeKey.toHex();
    sqlite3* db = nullptr;
    QVERIFY(sqlite3_open_v2(dbPath.toUtf8().constData(), &db,
      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK);
    QVERIFY(execSql(db, QByteArrayLiteral("PRAGMA key = \"x'") + hexKey
      + QByteArrayLiteral("'\"")));
    QVERIFY(execSql(db, "CREATE TABLE probe(x)"));
    QVERIFY(execSql(db, "INSERT INTO probe VALUES(1)"));
    sqlite3_close_v2(db);
    QVERIFY(sqlCipherKeyWorks(dbPath, hexKey));
    QVERIFY(!sqlCipherKeyWorks(dbPath, QByteArray(64, '0')));

    // В открытом реестре нет пароля, seed-фразы, ключа БД или лишних полей.
    QFile registry(temp.path() + QStringLiteral("/users/accounts.json"));
    QVERIFY(registry.open(QIODevice::ReadOnly));
    const QByteArray raw = registry.readAll();
    registry.close();
    QVERIFY(!raw.contains(password.toUtf8()));
    QVERIFY(!raw.contains(words.join(QLatin1Char(' ')).toUtf8()));
    QVERIFY(!raw.contains(hexKey));
    for (const QString& word : words) {
      QVERIFY(!raw.contains(QByteArrayLiteral(" ") + word.toUtf8()
        + QByteArrayLiteral(" ")));
    }

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    QVERIFY(doc.isArray());
    QCOMPARE(doc.array().size(), 1);
    const QJsonObject entry = doc.array().first().toObject();
    const QSet<QString> keys = {
      QStringLiteral("userHash"), QStringLiteral("username"),
      QStringLiteral("displayName"), QStringLiteral("createdAtMs"),
      QStringLiteral("lastLoginMs")
    };
    QSet<QString> actualKeys;
    for (auto it = entry.constBegin(); it != entry.constEnd(); ++it) {
      actualKeys.insert(it.key());
    }
    QCOMPARE(actualKeys, keys);

    auth->logout();
    QCOMPARE(loggedOutSpy.count(), 1);
    QVERIFY(!auth->isAuthenticated());
    QVERIFY(auth->session() == nullptr);
  }

  void logoutAndPasswordLogin() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    auto auth = makeAuth(temp.path());
    const QString password = QStringLiteral("PassWord-777");
    QString error;
    QVERIFY2(auth->registerUser(QStringLiteral("Alice"), password, nullptr,
      QStringLiteral("Алиса"), {}, &error), qPrintable(error));
    const QString userHash = auth->session()->userHash;
    const QString peerId = auth->session()->keys.peerId;
    const QByteArray storeKey = auth->session()->storeKey;

    auth->logout();
    QVERIFY(!auth->isAuthenticated());
    QVERIFY(auth->session() == nullptr);

    QVERIFY(!auth->login(QStringLiteral("alice"), QStringLiteral("wrong-pass"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!auth->isAuthenticated());
    QVERIFY(auth->session() == nullptr);

    QVERIFY2(auth->login(QStringLiteral("ALICE"), password, &error),
      qPrintable(error));
    QVERIFY(auth->isAuthenticated());
    QCOMPARE(auth->session()->userHash, userHash);
    QCOMPARE(auth->session()->keys.peerId, peerId);
    QCOMPARE(auth->session()->storeKey, storeKey);
    QCOMPARE(auth->session()->displayName, QStringLiteral("Алиса"));

    // Неудачный повторный вход не оставляет старую сессию активной.
    QVERIFY(!auth->login(QStringLiteral("Alice"), QStringLiteral("bad"), &error));
    QVERIFY(!auth->isAuthenticated());
    QVERIFY(auth->session() == nullptr);
  }

  void importAndRestartPersistence() {
    QTemporaryDir temp1;
    QTemporaryDir temp2;
    QVERIFY(temp1.isValid() && temp2.isValid());
    const QString password = QStringLiteral("FirstPass-123");

    QStringList words;
    QString userHash;
    QString peerId;
    QByteArray storeKey;
    QString error;
    {
      auto first = makeAuth(temp1.path());
      QVERIFY2(first->registerUser(QStringLiteral("Bob"), password, &words,
        QStringLiteral("Боб"), {}, &error), qPrintable(error));
      userHash = first->session()->userHash;
      peerId = first->session()->keys.peerId;
      storeKey = first->session()->storeKey;
    }

    // Новый экземпляр сервиса на том же rootDir (перезапуск приложения).
    {
      auto restarted = makeAuth(temp1.path());
      QVERIFY(!restarted->isAuthenticated());
      QVERIFY2(restarted->login(QStringLiteral("Bob"), password, &error),
        qPrintable(error));
      QCOMPARE(restarted->session()->userHash, userHash);
      QCOMPARE(restarted->session()->keys.peerId, peerId);
      QCOMPARE(restarted->session()->storeKey, storeKey);
      QCOMPARE(restarted->session()->card.displayName, QStringLiteral("Боб"));
    }

    // Перенос ключа в другое корневое хранилище с другим паролем.
    {
      auto imported = makeAuth(temp2.path());
      QVERIFY2(imported->importSeedPhrase(words.join(QStringLiteral("   ")),
        QStringLiteral("OtherPass-456"), QStringLiteral("Bob"),
        QStringLiteral("Боб импорт"), &error), qPrintable(error));
      QCOMPARE(imported->session()->userHash, userHash);
      QCOMPARE(imported->session()->keys.peerId, peerId);
      QCOMPARE(imported->session()->storeKey, storeKey);
      imported->logout();
      QVERIFY2(imported->login(QStringLiteral("Bob"),
        QStringLiteral("OtherPass-456"), &error), qPrintable(error));
    }
  }

  void invalidSeedPhrasesRejected() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    auto auth = makeAuth(temp.path());
    QString error;

    QVERIFY(!auth->importSeedPhrase(QStringLiteral("one two three four five"),
      QStringLiteral("pass"), QStringLiteral("U1"), {}, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!auth->isAuthenticated());

    QVERIFY(!auth->importSeedPhrase(QStringLiteral(
      "notaword1 notaword2 notaword3 notaword4 notaword5 notaword6 "
      "notaword7 notaword8 notaword9 notaword10 notaword11 notaword12"),
      QStringLiteral("pass"), QStringLiteral("U2"), {}, &error));
    QVERIFY(error.contains(QStringLiteral("Некорректная seed-фраза")));
    QVERIFY(!auth->isAuthenticated());

    // Известная фраза с валидной контрольной суммой, но испорченное последнее слово.
    const QString badChecksum = QStringLiteral(
      "abandon abandon abandon abandon abandon abandon abandon abandon "
      "abandon abandon abandon ability");
    QVERIFY(!auth->importSeedPhrase(badChecksum, QStringLiteral("pass"),
      QStringLiteral("U3"), {}, &error));
    QVERIFY(error.contains(QStringLiteral("Некорректная seed-фраза")));
    QVERIFY(!auth->isAuthenticated());
    QVERIFY(auth->session() == nullptr);

    QVERIFY(!auth->importSeedPhrase(QStringLiteral(
      "abandon abandon abandon abandon abandon abandon abandon abandon "
      "abandon abandon abandon about"), QString(), QStringLiteral("U4"), {}, &error));
    QVERIFY(!auth->isAuthenticated());

    QVERIFY2(auth->importSeedPhrase(QStringLiteral(
      "abandon abandon abandon abandon abandon abandon abandon abandon "
      "abandon abandon abandon about"), QStringLiteral("pass"),
      QStringLiteral("U5"), {}, &error), qPrintable(error));
    QVERIFY(auth->isAuthenticated());
  }

  void duplicateUsernameAndSeedRejected() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    auto auth = makeAuth(temp.path());
    QStringList words;
    QString error;
    QVERIFY2(auth->registerUser(QStringLiteral("DupUser"),
      QStringLiteral("Password-1"), &words, {}, {}, &error), qPrintable(error));
    auth->logout();

    QVERIFY(!auth->registerUser(QStringLiteral("dupuser"),
      QStringLiteral("Password-2"), nullptr, {}, {}, &error));
    QVERIFY(error.contains(QStringLiteral("уже зарегистрирован")));
    QVERIFY(!auth->isAuthenticated());

    QVERIFY(!auth->importSeedPhrase(words.join(QLatin1Char(' ')),
      QStringLiteral("Password-3"), QStringLiteral("AnotherName"), {}, &error));
    QVERIFY(error.contains(QStringLiteral("уже зарегистрирован")));
    QVERIFY(!auth->isAuthenticated());

    QFile registry(temp.path() + QStringLiteral("/users/accounts.json"));
    QVERIFY(registry.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(registry.readAll());
    QVERIFY(doc.isArray());
    QCOMPARE(doc.array().size(), 1);
  }
};

QTEST_MAIN(TestUserAuth)
#include "test_user_auth.moc"
