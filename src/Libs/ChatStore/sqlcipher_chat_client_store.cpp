#include "Libs/ChatStore/sqlcipher_chat_client_store.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

#include <sqlite3.h>

#include <algorithm>

namespace {

void setError(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
}

QString sqliteError(sqlite3* db) {
  return db ? QString::fromUtf8(sqlite3_errmsg(db))
    : QStringLiteral("неизвестная ошибка SQLite");
}

bool execSql(sqlite3* db, const char* sql, QString* error) {
  char* rawError = nullptr;
  const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &rawError);
  if (rc != SQLITE_OK) {
    setError(error, rawError ? QString::fromUtf8(rawError) : sqliteError(db));
    if (rawError) {
      sqlite3_free(rawError);
    }
    return false;
  }
  if (rawError) {
    sqlite3_free(rawError);
  }
  return true;
}

class Statement {
public:
  Statement(sqlite3* db, const char* sql) : _db(db) {
    _ready = sqlite3_prepare_v2(db, sql, -1, &_stmt, nullptr) == SQLITE_OK;
  }

  ~Statement() {
    if (_stmt) {
      sqlite3_finalize(_stmt);
    }
  }

  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  bool ready() const { return _ready && _stmt != nullptr; }

  void reset() {
    if (_stmt) {
      sqlite3_reset(_stmt);
      sqlite3_clear_bindings(_stmt);
    }
  }

  bool bindText(int index, const QString& value) {
    const QByteArray utf8 = value.toUtf8();
    return sqlite3_bind_text(_stmt, index, utf8.constData(), utf8.size(),
      SQLITE_TRANSIENT) == SQLITE_OK;
  }

  bool bindInt64(int index, qint64 value) {
    return sqlite3_bind_int64(_stmt, index,
      static_cast<sqlite3_int64>(value)) == SQLITE_OK;
  }

  bool stepRow() {
    return _stmt && sqlite3_step(_stmt) == SQLITE_ROW;
  }

  bool stepDone() {
    return _stmt && sqlite3_step(_stmt) == SQLITE_DONE;
  }

  QString text(int column) const {
    const unsigned char* raw = sqlite3_column_text(_stmt, column);
    const int size = sqlite3_column_bytes(_stmt, column);
    return raw ? QString::fromUtf8(reinterpret_cast<const char*>(raw), size)
      : QString();
  }

  qint64 number(int column) const {
    return sqlite3_column_int64(_stmt, column);
  }

  QString lastError() const {
    return sqliteError(_db);
  }

private:
  sqlite3* _db = nullptr;
  sqlite3_stmt* _stmt = nullptr;
  bool _ready = false;
};

class SqliteTransaction {
public:
  SqliteTransaction(sqlite3* db, QString* error) : _db(db) {
    _active = execSql(db, "BEGIN IMMEDIATE", error);
  }

  ~SqliteTransaction() {
    if (_active) {
      sqlite3_exec(_db, "ROLLBACK", nullptr, nullptr, nullptr);
    }
  }

  bool isActive() const { return _active; }

  bool commit(QString* error) {
    if (!_active) {
      return false;
    }
    if (!execSql(_db, "COMMIT", error)) {
      return false;
    }
    _active = false;
    return true;
  }

private:
  sqlite3* _db = nullptr;
  bool _active = false;
};

bool isValidKeyHex(const QByteArray& keyHex) {
  const QString text = QString::fromLatin1(keyHex.trimmed());
  static const QRegularExpression hexRegex(QStringLiteral("^[0-9a-fA-F]+$"));
  return text.size() >= 32 && text.size() % 2 == 0 && hexRegex.match(text).hasMatch();
}

bool migrateSchema(sqlite3* db, QString* error) {
  qint64 userVersion = 0;
  {
    Statement versionStmt(db, "PRAGMA user_version");
    if (!versionStmt.ready() || !versionStmt.stepRow()) {
      setError(error, QStringLiteral("Не удалось прочитать версию схемы БД чата."));
      return false;
    }
    userVersion = versionStmt.number(0);
  }
  if (userVersion > 1) {
    setError(error, QStringLiteral(
      "Версия схемы БД чата (%1) новее поддерживаемой (1).").arg(userVersion));
    return false;
  }

  SqliteTransaction tx(db, error);
  if (!tx.isActive()) {
    return false;
  }
  static const char* const ddl[] = {
    "CREATE TABLE IF NOT EXISTS chat_messages("
      "service_id TEXT NOT NULL, "
      "message_id TEXT NOT NULL, "
      "server_seq INTEGER NOT NULL, "
      "timestamp_ms INTEGER NOT NULL, "
      "payload_json TEXT NOT NULL, "
      "PRIMARY KEY(service_id, message_id))",
    "CREATE INDEX IF NOT EXISTS idx_chat_client_messages_seq "
      "ON chat_messages(service_id, server_seq)",
    "CREATE TABLE IF NOT EXISTS chat_cursors("
      "account_hash TEXT NOT NULL, "
      "server_identity TEXT NOT NULL, "
      "room_id TEXT NOT NULL, "
      "after_seq INTEGER NOT NULL DEFAULT 0, "
      "updated_at_ms INTEGER NOT NULL, "
      "PRIMARY KEY(account_hash, server_identity, room_id))",
    "CREATE TABLE IF NOT EXISTS chat_outbox("
      "service_id TEXT NOT NULL, "
      "message_id TEXT NOT NULL, "
      "text TEXT NOT NULL, "
      "author_name TEXT NOT NULL DEFAULT '', "
      "created_at_ms INTEGER NOT NULL, "
      "attempts INTEGER NOT NULL DEFAULT 0, "
      "last_attempt_ms INTEGER NOT NULL DEFAULT 0, "
      "last_error TEXT NOT NULL DEFAULT '', "
      "failed INTEGER NOT NULL DEFAULT 0, "
      "PRIMARY KEY(service_id, message_id))",
    "PRAGMA user_version = 1"
  };
  for (const char* sql : ddl) {
    if (!execSql(db, sql, error)) {
      return false;
    }
  }
  return tx.commit(error);
}

} // namespace

class SqlCipherChatClientStore::Private {
public:
  sqlite3* db = nullptr;
};

SqlCipherChatClientStore::SqlCipherChatClientStore()
  : d(std::make_unique<Private>()) {
}

SqlCipherChatClientStore::~SqlCipherChatClientStore() {
  close();
}

bool SqlCipherChatClientStore::open(const QString& filePath,
  const QByteArray& keyHex, QString* error) {
  close();
  if (!isValidKeyHex(keyHex)) {
    setError(error, QStringLiteral(
      "Ключ SQLCipher должен быть непустой чётной hex-строкой длиной не менее 32 символов."));
    return false;
  }
  if (filePath.trimmed().isEmpty()) {
    setError(error, QStringLiteral("Не указан путь к файлу БД чата."));
    return false;
  }

  const QFileInfo info(filePath);
  if (!QDir().mkpath(info.absolutePath())) {
    setError(error, QStringLiteral("Не удалось создать каталог БД чата: %1")
      .arg(info.absolutePath()));
    return false;
  }

  const QByteArray pathUtf8 = filePath.toUtf8();
  if (sqlite3_open_v2(pathUtf8.constData(), &d->db,
    SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
    nullptr) != SQLITE_OK) {
    setError(error, QStringLiteral("Не удалось открыть файл БД чата: %1")
      .arg(sqliteError(d->db)));
    close();
    return false;
  }

  const QString lowerHex = QString::fromLatin1(keyHex.trimmed()).toLower();
  const QByteArray pragmaKey =
    QStringLiteral("PRAGMA key = \"x'%1'\"").arg(lowerHex).toUtf8();
  if (!execSql(d->db, pragmaKey.constData(), error)) {
    close();
    return false;
  }

  // Проверка ключа до любых миграций: при неверном ключе чтение схемы падает по HMAC.
  if (!execSql(d->db, "PRAGMA busy_timeout=5000", error)
    || !execSql(d->db, "SELECT count(*) FROM sqlite_master", nullptr)) {
    setError(error, QStringLiteral(
      "Не удалось прочитать БД чата — неверный ключ шифрования или повреждённый файл."));
    close();
    return false;
  }

  if (!execSql(d->db, "PRAGMA journal_mode=WAL", error)
    || !execSql(d->db, "PRAGMA synchronous=NORMAL", error)
    || !execSql(d->db, "PRAGMA foreign_keys=ON", error)) {
    close();
    return false;
  }

  if (!migrateSchema(d->db, error)) {
    close();
    return false;
  }
  return true;
}

void SqlCipherChatClientStore::close() {
  if (d->db) {
    sqlite3_close_v2(d->db);
    d->db = nullptr;
  }
}

bool SqlCipherChatClientStore::isOpen() const {
  return d->db != nullptr;
}

bool SqlCipherChatClientStore::saveMessagesPage(const ChatCursorKey& cursorKey,
  const QVector<ChatMessage>& messages, qint64 newCursor, QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (newCursor < 0) {
    setError(error, QStringLiteral("Курсор сообщений не может быть отрицательным."));
    return false;
  }

  SqliteTransaction tx(d->db, error);
  if (!tx.isActive()) {
    return false;
  }

  {
    Statement stmt(d->db,
      "INSERT INTO chat_messages(service_id, message_id, server_seq, timestamp_ms, payload_json) "
      "VALUES (?1, ?2, ?3, ?4, ?5) "
      "ON CONFLICT(service_id, message_id) DO UPDATE SET "
      "server_seq=excluded.server_seq, timestamp_ms=excluded.timestamp_ms, "
      "payload_json=excluded.payload_json "
      "WHERE excluded.server_seq >= chat_messages.server_seq");
    if (!stmt.ready()) {
      setError(error, stmt.lastError());
      return false;
    }
    for (const ChatMessage& message : messages) {
      ChatMessage row = message;
      if (row.serviceId.isEmpty()) {
        row.serviceId = cursorKey.roomId;
      }
      if (row.id.isEmpty()) {
        setError(error, QStringLiteral("Сообщение без идентификатора messageId."));
        return false;
      }
      row.serverSeq = message.serverSeq;
      const QByteArray json =
        QJsonDocument(row.toJson()).toJson(QJsonDocument::Compact);
      stmt.reset();
      if (!stmt.bindText(1, row.serviceId) || !stmt.bindText(2, row.id)
        || !stmt.bindInt64(3, row.serverSeq)
        || !stmt.bindInt64(4, row.timestampMs)
        || !stmt.bindText(5, QString::fromUtf8(json))
        || !stmt.stepDone()) {
        setError(error, stmt.lastError());
        return false;
      }
    }
  }

  {
    Statement cursorStmt(d->db,
      "INSERT INTO chat_cursors(account_hash, server_identity, room_id, after_seq, updated_at_ms) "
      "VALUES (?1, ?2, ?3, ?4, ?5) "
      "ON CONFLICT(account_hash, server_identity, room_id) DO UPDATE SET "
      "after_seq = MAX(chat_cursors.after_seq, excluded.after_seq), "
      "updated_at_ms = excluded.updated_at_ms");
    if (!cursorStmt.ready()
      || !cursorStmt.bindText(1, cursorKey.accountUserHash)
      || !cursorStmt.bindText(2, cursorKey.serverIdentity)
      || !cursorStmt.bindText(3, cursorKey.roomId)
      || !cursorStmt.bindInt64(4, newCursor)
      || !cursorStmt.bindInt64(5, QDateTime::currentMSecsSinceEpoch())
      || !cursorStmt.stepDone()) {
      setError(error, cursorStmt.ready() ? cursorStmt.lastError()
        : sqliteError(d->db));
      return false;
    }
  }

  return tx.commit(error);
}

bool SqlCipherChatClientStore::loadCursor(const ChatCursorKey& cursorKey,
  qint64* afterSeq, QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  Statement stmt(d->db,
    "SELECT after_seq FROM chat_cursors "
    "WHERE account_hash=?1 AND server_identity=?2 AND room_id=?3");
  if (!stmt.ready()) {
    setError(error, stmt.lastError());
    return false;
  }
  stmt.bindText(1, cursorKey.accountUserHash);
  stmt.bindText(2, cursorKey.serverIdentity);
  stmt.bindText(3, cursorKey.roomId);
  if (afterSeq) {
    *afterSeq = stmt.stepRow() ? stmt.number(0) : 0;
  }
  return true;
}

bool SqlCipherChatClientStore::loadHistory(const QString& serviceId, int limit,
  QVector<ChatMessage>* out, QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для загрузки истории."));
    return false;
  }
  out->clear();

  const QByteArray sql = limit > 0
    ? QByteArrayLiteral("SELECT payload_json, server_seq FROM chat_messages "
        "WHERE service_id=?1 ORDER BY server_seq DESC, timestamp_ms DESC LIMIT ?2")
    : QByteArrayLiteral("SELECT payload_json, server_seq FROM chat_messages "
        "WHERE service_id=?1 ORDER BY server_seq ASC, timestamp_ms ASC");

  QVector<ChatMessage> rows;
  {
    Statement stmt(d->db, sql.constData());
    if (!stmt.ready()) {
      setError(error, stmt.lastError());
      return false;
    }
    stmt.bindText(1, serviceId);
    if (limit > 0) {
      stmt.bindInt64(2, limit);
    }
    while (stmt.stepRow()) {
      const QJsonDocument doc = QJsonDocument::fromJson(stmt.text(0).toUtf8());
      if (!doc.isObject()) {
        continue;
      }
      auto message = ChatMessage::fromJson(doc.object(), nullptr);
      if (!message) {
        continue;
      }
      message->serverSeq = stmt.number(1);
      rows.append(*message);
    }
  }

  if (limit > 0) {
    std::reverse(rows.begin(), rows.end());
  }
  *out = rows;
  return true;
}

bool SqlCipherChatClientStore::containsMessage(const QString& serviceId,
  const QString& messageId, qint64* serverSeq) {
  if (!d->db) {
    return false;
  }
  Statement stmt(d->db,
    "SELECT server_seq FROM chat_messages WHERE service_id=?1 AND message_id=?2");
  if (!stmt.ready()) {
    return false;
  }
  stmt.bindText(1, serviceId);
  stmt.bindText(2, messageId);
  if (!stmt.stepRow()) {
    return false;
  }
  if (serverSeq) {
    *serverSeq = stmt.number(0);
  }
  return true;
}

bool SqlCipherChatClientStore::enqueueOutbox(const ChatOutboxItem& item,
  QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  Statement stmt(d->db,
    "INSERT INTO chat_outbox(service_id, message_id, text, author_name, created_at_ms, "
    "attempts, last_attempt_ms, last_error, failed) "
    "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
    "ON CONFLICT(service_id, message_id) DO NOTHING");
  if (!stmt.ready()
    || !stmt.bindText(1, item.serviceId)
    || !stmt.bindText(2, item.messageId)
    || !stmt.bindText(3, item.text)
    || !stmt.bindText(4, item.authorName)
    || !stmt.bindInt64(5, item.createdAtMs)
    || !stmt.bindInt64(6, item.attempts)
    || !stmt.bindInt64(7, item.lastAttemptAtMs)
    || !stmt.bindText(8, item.lastError)
    || !stmt.bindInt64(9, item.failed ? 1 : 0)
    || !stmt.stepDone()) {
    setError(error, stmt.lastError());
    return false;
  }
  return true;
}

bool SqlCipherChatClientStore::listOutbox(const QString& serviceId,
  QVector<ChatOutboxItem>* out, QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для списка outbox."));
    return false;
  }
  out->clear();

  const bool filterRoom = !serviceId.isEmpty();
  const QByteArray sql = filterRoom
    ? QByteArrayLiteral("SELECT service_id, message_id, text, author_name, created_at_ms, "
        "attempts, last_attempt_ms, last_error, failed FROM chat_outbox "
        "WHERE service_id=?1 ORDER BY created_at_ms ASC, rowid ASC")
    : QByteArrayLiteral("SELECT service_id, message_id, text, author_name, created_at_ms, "
        "attempts, last_attempt_ms, last_error, failed FROM chat_outbox "
        "ORDER BY created_at_ms ASC, rowid ASC");

  Statement stmt(d->db, sql.constData());
  if (!stmt.ready()) {
    setError(error, stmt.lastError());
    return false;
  }
  if (filterRoom) {
    stmt.bindText(1, serviceId);
  }
  while (stmt.stepRow()) {
    ChatOutboxItem item;
    item.serviceId = stmt.text(0);
    item.messageId = stmt.text(1);
    item.text = stmt.text(2);
    item.authorName = stmt.text(3);
    item.createdAtMs = stmt.number(4);
    item.attempts = static_cast<int>(stmt.number(5));
    item.lastAttemptAtMs = stmt.number(6);
    item.lastError = stmt.text(7);
    item.failed = stmt.number(8) != 0;
    item.serverSeq = 0;
    out->append(item);
  }
  return true;
}

bool SqlCipherChatClientStore::markOutboxAttempt(const QString& serviceId,
  const QString& messageId, const QString& errorText, bool permanentFailure,
  QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  Statement stmt(d->db,
    "UPDATE chat_outbox SET attempts = attempts + 1, last_attempt_ms = ?3, "
    "last_error = ?4, failed = MAX(failed, ?5) "
    "WHERE service_id=?1 AND message_id=?2");
  if (!stmt.ready()
    || !stmt.bindText(1, serviceId)
    || !stmt.bindText(2, messageId)
    || !stmt.bindInt64(3, QDateTime::currentMSecsSinceEpoch())
    || !stmt.bindText(4, errorText)
    || !stmt.bindInt64(5, permanentFailure ? 1 : 0)
    || !stmt.stepDone()) {
    setError(error, stmt.lastError());
    return false;
  }
  return true;
}

bool SqlCipherChatClientStore::removeOutbox(const QString& serviceId,
  const QString& messageId, QString* error) {
  if (!d->db) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  Statement stmt(d->db,
    "DELETE FROM chat_outbox WHERE service_id=?1 AND message_id=?2");
  if (!stmt.ready() || !stmt.bindText(1, serviceId)
    || !stmt.bindText(2, messageId) || !stmt.stepDone()) {
    setError(error, stmt.lastError());
    return false;
  }
  return true;
}
