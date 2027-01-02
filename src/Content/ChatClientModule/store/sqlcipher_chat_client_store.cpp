#include "Content/ChatClientModule/store/sqlcipher_chat_client_store.h"

#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace {

void setError(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
}

QString connectionError(SQLiteConnection* conn) {
  return conn ? conn->lastError()
    : QStringLiteral("соединение с БД чата закрыто");
}

bool execConnection(SQLiteConnection* conn, const QString& sql, QString* error) {
  if (!conn || !conn->execute(sql)) {
    setError(error, connectionError(conn));
    return false;
  }
  return true;
}

std::unique_ptr<SQLiteReader> prepareReader(SQLiteConnection* conn,
  const QString& sql, QString* error) {
  if (!conn || !conn->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return nullptr;
  }
  auto reader = std::make_unique<SQLiteReader>(*conn);
  if (!reader->prepare(sql)) {
    setError(error, reader->error().isEmpty()
      ? connectionError(conn) : reader->error());
    return nullptr;
  }
  return reader;
}

void bindText(SQLiteReader& reader, int index, const QString& value) {
  reader.bindValue(index, QVariant(value));
}

void bindInt64(SQLiteReader& reader, int index, qint64 value) {
  reader.bindValue(index, QVariant::fromValue<qint64>(value));
}

bool stepWrite(SQLiteReader& reader, QString* error) {
  if (!reader.exec()) {
    setError(error, reader.error().isEmpty()
      ? QStringLiteral("ошибка выполнения запроса SQLite") : reader.error());
    return false;
  }
  return true;
}

class ConnectionTransaction {
public:
  ConnectionTransaction(SQLiteConnection* conn, QString* error) : _conn(conn) {
    _active = execConnection(conn, QStringLiteral("BEGIN IMMEDIATE"), error);
  }

  ~ConnectionTransaction() {
    if (_active && _conn && _conn->inTransaction()) {
      _conn->rollback();
    }
  }

  bool isActive() const { return _active; }

  bool commit(QString* error) {
    if (!_active || !_conn) {
      setError(error, QStringLiteral("Транзакция БД чата не активна."));
      return false;
    }
    if (!_conn->commit()) {
      setError(error, connectionError(_conn));
      return false;
    }
    _active = false;
    return true;
  }

private:
  SQLiteConnection* _conn = nullptr;
  bool _active = false;
};

bool isValidKeyHex(const QByteArray& keyHex) {
  const QString text = QString::fromLatin1(keyHex.trimmed());
  static const QRegularExpression hexRegex(QStringLiteral("^[0-9a-fA-F]+$"));
  return text.size() >= 32 && text.size() % 2 == 0 && hexRegex.match(text).hasMatch();
}

bool migrateSchema(SQLiteConnection* conn, QString* error) {
  qint64 userVersion = 0;
  {
    auto versionReader = prepareReader(conn, QStringLiteral("PRAGMA user_version"), error);
    if (!versionReader) {
      return false;
    }
    if (versionReader->next()) {
      userVersion = versionReader->value(0).toLongLong();
    }
    if (versionReader->hasError()) {
      setError(error, QStringLiteral("Не удалось прочитать версию схемы БД чата: %1")
        .arg(versionReader->error()));
      return false;
    }
  }
  if (userVersion > 1) {
    setError(error, QStringLiteral(
      "Версия схемы БД чата (%1) новее поддерживаемой (1).").arg(userVersion));
    return false;
  }

  ConnectionTransaction tx(conn, error);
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
    if (!execConnection(conn, QString::fromUtf8(sql), error)) {
      return false;
    }
  }
  return tx.commit(error);
}

} // namespace

class SqlCipherChatClientStore::Private {
public:
  std::unique_ptr<SQLiteConnection> connection;

  bool isOpen() const {
    return connection && connection->isOpen();
  }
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

  const QString absolutePath = QFileInfo(filePath).absoluteFilePath();
  // Строка подключения SQLiteConnection — пары «ключ=значение» через «;».
  if (absolutePath.contains(QLatin1Char(';')) || absolutePath.contains(QLatin1Char('='))) {
    setError(error, QStringLiteral(
      "Путь к файлу БД чата не должен содержать разделители ';' или '=' (формат SQLiteConnection)."));
    return false;
  }
  const QFileInfo info(absolutePath);
  if (!QDir().mkpath(info.absolutePath())) {
    setError(error, QStringLiteral("Не удалось создать каталог БД чата: %1")
      .arg(info.absolutePath()));
    return false;
  }

  auto connection = std::make_unique<SQLiteConnection>();
  const QString lowerHex = QString::fromLatin1(keyHex.trimmed()).toLower();
  if (!connection->open(QStringLiteral("file=%1;token=%2")
      .arg(absolutePath, lowerHex))) {
    setError(error, QStringLiteral(
      "Не удалось открыть зашифрованную БД чата — неверный ключ шифрования или недоступный файл."));
    return false;
  }

  // Явная проверка ключа до миграций: при неверном ключе SQLCipher отказывает чтение схемы.
  {
    QString checkError;
    auto check = prepareReader(connection.get(),
      QStringLiteral("SELECT count(*) FROM sqlite_master"), &checkError);
    const bool hasRow = check && check->next();
    const bool failed = !check || !hasRow || check->hasError();
    if (failed) {
      connection->close();
      setError(error, QStringLiteral(
        "Не удалось прочитать БД чата — неверный ключ шифрования или повреждённый файл."));
      return false;
    }
  }

  if (!migrateSchema(connection.get(), error)) {
    connection->close();
    return false;
  }

  d->connection = std::move(connection);
  return true;
}

void SqlCipherChatClientStore::close() {
  if (d->connection) {
    d->connection->close();
    d->connection.reset();
  }
}

bool SqlCipherChatClientStore::isOpen() const {
  return d->isOpen();
}

bool SqlCipherChatClientStore::saveMessagesPage(const ChatCursorKey& cursorKey,
  const QVector<ChatMessage>& messages, qint64 newCursor, QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (newCursor < 0) {
    setError(error, QStringLiteral("Курсор сообщений не может быть отрицательным."));
    return false;
  }

  ConnectionTransaction tx(d->connection.get(), error);
  if (!tx.isActive()) {
    return false;
  }

  {
    auto stmt = prepareReader(d->connection.get(),
      QStringLiteral("INSERT INTO chat_messages(service_id, message_id, server_seq, timestamp_ms, payload_json) "
        "VALUES (?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(service_id, message_id) DO UPDATE SET "
        "server_seq=excluded.server_seq, timestamp_ms=excluded.timestamp_ms, "
        "payload_json=excluded.payload_json "
        "WHERE excluded.server_seq >= chat_messages.server_seq"), error);
    if (!stmt) {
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
      const QByteArray json =
        QJsonDocument(row.toJson()).toJson(QJsonDocument::Compact);
      // После прошлого sqlite3_step statement уже завершён: повторный bind возможен
      // только после sqlite3_reset(). exec() внутри SQLiteReader сбрасывает его позже,
      // уже после вызовов bindValue, поэтому сбрасываем statement здесь до биндинга.
      // Все пять параметров задаются на каждой итерации, clearBindings не требуется.
      stmt->reset();
      bindText(*stmt, 1, row.serviceId);
      bindText(*stmt, 2, row.id);
      bindInt64(*stmt, 3, row.serverSeq);
      bindInt64(*stmt, 4, row.timestampMs);
      bindText(*stmt, 5, QString::fromUtf8(json));
      if (!stepWrite(*stmt, error)) {
        return false;
      }
    }
  }

  {
    auto cursorStmt = prepareReader(d->connection.get(),
      QStringLiteral("INSERT INTO chat_cursors(account_hash, server_identity, room_id, after_seq, updated_at_ms) "
        "VALUES (?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(account_hash, server_identity, room_id) DO UPDATE SET "
        "after_seq = MAX(chat_cursors.after_seq, excluded.after_seq), "
        "updated_at_ms = excluded.updated_at_ms"), error);
    if (!cursorStmt) {
      return false;
    }
    bindText(*cursorStmt, 1, cursorKey.accountUserHash);
    bindText(*cursorStmt, 2, cursorKey.serverIdentity);
    bindText(*cursorStmt, 3, cursorKey.roomId);
    bindInt64(*cursorStmt, 4, newCursor);
    bindInt64(*cursorStmt, 5, QDateTime::currentMSecsSinceEpoch());
    if (!stepWrite(*cursorStmt, error)) {
      return false;
    }
  }

  return tx.commit(error);
}

bool SqlCipherChatClientStore::loadCursor(const ChatCursorKey& cursorKey,
  qint64* afterSeq, QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  auto stmt = prepareReader(d->connection.get(),
    QStringLiteral("SELECT after_seq FROM chat_cursors "
      "WHERE account_hash=?1 AND server_identity=?2 AND room_id=?3"), error);
  if (!stmt) {
    return false;
  }
  bindText(*stmt, 1, cursorKey.accountUserHash);
  bindText(*stmt, 2, cursorKey.serverIdentity);
  bindText(*stmt, 3, cursorKey.roomId);
  const bool found = stmt->next();
  if (!found && stmt->hasError()) {
    setError(error, stmt->error());
    return false;
  }
  if (afterSeq) {
    *afterSeq = found ? stmt->value(0).toLongLong() : 0;
  }
  return true;
}

bool SqlCipherChatClientStore::loadHistory(const QString& serviceId, int limit,
  QVector<ChatMessage>* out, QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для загрузки истории."));
    return false;
  }
  out->clear();

  const QString sql = limit > 0
    ? QStringLiteral("SELECT payload_json, server_seq FROM chat_messages "
        "WHERE service_id=?1 ORDER BY server_seq DESC, timestamp_ms DESC LIMIT ?2")
    : QStringLiteral("SELECT payload_json, server_seq FROM chat_messages "
        "WHERE service_id=?1 ORDER BY server_seq ASC, timestamp_ms ASC");

  QVector<ChatMessage> rows;
  {
    auto stmt = prepareReader(d->connection.get(), sql, error);
    if (!stmt) {
      return false;
    }
    bindText(*stmt, 1, serviceId);
    if (limit > 0) {
      bindInt64(*stmt, 2, limit);
    }
    while (stmt->next()) {
      const QJsonDocument doc = QJsonDocument::fromJson(
        stmt->value(0).toString().toUtf8());
      if (!doc.isObject()) {
        continue;
      }
      auto message = ChatMessage::fromJson(doc.object(), nullptr);
      if (!message) {
        continue;
      }
      message->serverSeq = stmt->value(1).toLongLong();
      rows.append(*message);
    }
    if (stmt->hasError()) {
      setError(error, stmt->error());
      return false;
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
  if (!d->isOpen()) {
    return false;
  }
  auto stmt = prepareReader(d->connection.get(),
    QStringLiteral("SELECT server_seq FROM chat_messages WHERE service_id=?1 AND message_id=?2"),
    nullptr);
  if (!stmt) {
    return false;
  }
  bindText(*stmt, 1, serviceId);
  bindText(*stmt, 2, messageId);
  if (!stmt->next()) {
    return false;
  }
  if (serverSeq) {
    *serverSeq = stmt->value(0).toLongLong();
  }
  return true;
}

bool SqlCipherChatClientStore::enqueueOutbox(const ChatOutboxItem& item,
  QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  auto stmt = prepareReader(d->connection.get(),
    QStringLiteral("INSERT INTO chat_outbox(service_id, message_id, text, author_name, created_at_ms, "
      "attempts, last_attempt_ms, last_error, failed) "
      "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
      "ON CONFLICT(service_id, message_id) DO NOTHING"), error);
  if (!stmt) {
    return false;
  }
  bindText(*stmt, 1, item.serviceId);
  bindText(*stmt, 2, item.messageId);
  bindText(*stmt, 3, item.text);
  bindText(*stmt, 4, item.authorName);
  bindInt64(*stmt, 5, item.createdAtMs);
  bindInt64(*stmt, 6, item.attempts);
  bindInt64(*stmt, 7, item.lastAttemptAtMs);
  bindText(*stmt, 8, item.lastError);
  bindInt64(*stmt, 9, item.failed ? 1 : 0);
  return stepWrite(*stmt, error);
}

bool SqlCipherChatClientStore::listOutbox(const QString& serviceId,
  QVector<ChatOutboxItem>* out, QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  if (!out) {
    setError(error, QStringLiteral("Не задан массив для списка outbox."));
    return false;
  }
  out->clear();

  const bool filterRoom = !serviceId.isEmpty();
  const QString sql = filterRoom
    ? QStringLiteral("SELECT service_id, message_id, text, author_name, created_at_ms, "
        "attempts, last_attempt_ms, last_error, failed FROM chat_outbox "
        "WHERE service_id=?1 ORDER BY created_at_ms ASC, rowid ASC")
    : QStringLiteral("SELECT service_id, message_id, text, author_name, created_at_ms, "
        "attempts, last_attempt_ms, last_error, failed FROM chat_outbox "
        "ORDER BY created_at_ms ASC, rowid ASC");

  auto stmt = prepareReader(d->connection.get(), sql, error);
  if (!stmt) {
    return false;
  }
  if (filterRoom) {
    bindText(*stmt, 1, serviceId);
  }
  while (stmt->next()) {
    ChatOutboxItem item;
    item.serviceId = stmt->value(0).toString();
    item.messageId = stmt->value(1).toString();
    item.text = stmt->value(2).toString();
    item.authorName = stmt->value(3).toString();
    item.createdAtMs = stmt->value(4).toLongLong();
    item.attempts = stmt->value(5).toInt();
    item.lastAttemptAtMs = stmt->value(6).toLongLong();
    item.lastError = stmt->value(7).toString();
    item.failed = stmt->value(8).toInt() != 0;
    item.serverSeq = 0;
    out->append(item);
  }
  if (stmt->hasError()) {
    setError(error, stmt->error());
    return false;
  }
  return true;
}

bool SqlCipherChatClientStore::markOutboxAttempt(const QString& serviceId,
  const QString& messageId, const QString& errorText, bool permanentFailure,
  QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  auto stmt = prepareReader(d->connection.get(),
    QStringLiteral("UPDATE chat_outbox SET attempts = attempts + 1, last_attempt_ms = ?3, "
      "last_error = ?4, failed = MAX(failed, ?5) "
      "WHERE service_id=?1 AND message_id=?2"), error);
  if (!stmt) {
    return false;
  }
  bindText(*stmt, 1, serviceId);
  bindText(*stmt, 2, messageId);
  bindInt64(*stmt, 3, QDateTime::currentMSecsSinceEpoch());
  bindText(*stmt, 4, errorText);
  bindInt64(*stmt, 5, permanentFailure ? 1 : 0);
  return stepWrite(*stmt, error);
}

bool SqlCipherChatClientStore::removeOutbox(const QString& serviceId,
  const QString& messageId, QString* error) {
  if (!d->isOpen()) {
    setError(error, QStringLiteral("База чата не открыта."));
    return false;
  }
  auto stmt = prepareReader(d->connection.get(),
    QStringLiteral("DELETE FROM chat_outbox WHERE service_id=?1 AND message_id=?2"), error);
  if (!stmt) {
    return false;
  }
  bindText(*stmt, 1, serviceId);
  bindText(*stmt, 2, messageId);
  return stepWrite(*stmt, error);
}
