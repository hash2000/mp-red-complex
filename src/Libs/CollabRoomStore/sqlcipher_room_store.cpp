#include "Libs/CollabRoomStore/sqlcipher_room_store.h"

#include "Libs/Collab/chat/chat_sync_messages.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

#include <sqlite3.h>

namespace {

bool execSql(sqlite3* db, const QString& sql, QString* error) {
  char* rawError = nullptr;
  const QByteArray utf8 = sql.toUtf8();
  const int rc = sqlite3_exec(db, utf8.constData(), nullptr, nullptr, &rawError);
  if (rc != SQLITE_OK) {
    if (error) {
      *error = QString::fromUtf8(rawError ? rawError : sqlite3_errmsg(db));
    }
    if (rawError) {
      sqlite3_free(rawError);
    }
    return false;
  }
  return true;
}

class Statement {
public:
  Statement(sqlite3* db, const char* sql) {
    okPrepare = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK;
  }
  ~Statement() {
    if (stmt) {
      sqlite3_finalize(stmt);
    }
  }
  bool ready() const { return okPrepare && stmt != nullptr; }
  Statement& bindText(int index, const QString& value) {
    const QByteArray utf8 = value.toUtf8();
    sqlite3_bind_text(stmt, index, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
    return *this;
  }
  Statement& bindInt(int index, qint64 value) {
    sqlite3_bind_int64(stmt, index, static_cast<sqlite3_int64>(value));
    return *this;
  }
  bool stepRow() {
    return stmt && sqlite3_step(stmt) == SQLITE_ROW;
  }
  bool stepDone() {
    return stmt && sqlite3_step(stmt) == SQLITE_DONE;
  }
  QString text(int column) const {
    const unsigned char* raw = sqlite3_column_text(stmt, column);
    const int size = sqlite3_column_bytes(stmt, column);
    return raw ? QString::fromUtf8(reinterpret_cast<const char*>(raw), size) : QString();
  }
  qint64 number(int column) const {
    return sqlite3_column_int64(stmt, column);
  }

private:
  sqlite3_stmt* stmt = nullptr;
  bool okPrepare = false;
};

class SqliteTransaction {
public:
  SqliteTransaction(sqlite3* db, QString* error) : db(db) {
    if (!db) {
      if (error) {
        *error = QStringLiteral("База данных не открыта.");
      }
      return;
    }
    active = execSql(db, QStringLiteral("BEGIN IMMEDIATE"), error);
  }

  ~SqliteTransaction() {
    if (active) {
      execSql(db, QStringLiteral("ROLLBACK"), nullptr);
    }
  }

  bool isActive() const { return active; }

  bool commit(QString* error) {
    if (!active || !execSql(db, QStringLiteral("COMMIT"), error)) {
      return false;
    }
    active = false;
    return true;
  }

private:
  sqlite3* db = nullptr;
  bool active = false;
};

bool dbError(sqlite3* db, const QString& prefix, QString* error) {
  if (error) {
    *error = prefix + QString::fromUtf8(sqlite3_errmsg(db));
  }
  return false;
}

} // namespace

SqlCipherRoomStore::~SqlCipherRoomStore() {
  close();
}

bool SqlCipherRoomStore::open(const QString& filePath, const QString& keyHex,
  QString* error) {
  close();
  if (keyHex.trimmed().isEmpty()) {
    if (error) {
      *error = QStringLiteral("Ключ SQLCipher пуст.");
    }
    return false;
  }
  const QFileInfo info(filePath);
  if (!QDir().mkpath(info.absolutePath())) {
    if (error) {
      *error = QStringLiteral("Не удалось создать каталог БД: %1").arg(info.absolutePath());
    }
    return false;
  }
  const QByteArray pathUtf8 = filePath.toUtf8();
  if (sqlite3_open_v2(pathUtf8.constData(), &db,
    SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
    nullptr) != SQLITE_OK) {
    if (error) {
      *error = QStringLiteral("Ошибка sqlite3_open_v2: %1")
        .arg(db ? QString::fromUtf8(sqlite3_errmsg(db)) : QStringLiteral("unknown"));
    }
    close();
    return false;
  }
  const QString pragmaKey = QStringLiteral("PRAGMA key = \"x'%1'\"").arg(keyHex.trimmed().toLower());
  if (!execSql(db, pragmaKey, error)
    || !execSql(db, QStringLiteral("PRAGMA journal_mode=WAL"), error)
    || !execSql(db, QStringLiteral("PRAGMA synchronous=NORMAL"), error)
    || !execSql(db, QStringLiteral("PRAGMA busy_timeout=5000"), error)
    || !execSql(db, QStringLiteral("SELECT count(*) FROM sqlite_master"), error)) {
    close();
    return false;
  }
  return migrate(error);
}

void SqlCipherRoomStore::close() {
  if (db) {
    sqlite3_close_v2(db);
    db = nullptr;
  }
}

bool SqlCipherRoomStore::isOpen() const {
  return db != nullptr;
}

bool SqlCipherRoomStore::migrate(QString* error) {
  {
    Statement pragmaVersion(db, "PRAGMA user_version");
    if (pragmaVersion.stepRow() && pragmaVersion.number(0) > 2) {
      if (error) {
        *error = QStringLiteral("База создана более новой версией приложения (user_version=%1).")
          .arg(pragmaVersion.number(0));
      }
      return false;
    }
  }

  SqliteTransaction tx(db, error);
  if (!tx.isActive()) {
    return false;
  }

  static const QStringList statements = {
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_schema_version (version INTEGER NOT NULL)"),
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_services (service_id TEXT PRIMARY KEY, enabled INTEGER NOT NULL, descriptor_json TEXT NOT NULL)"),
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_access (service_id TEXT PRIMARY KEY, policy_json TEXT NOT NULL)"),
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_states (service_id TEXT PRIMARY KEY, epoch INTEGER NOT NULL, leader TEXT NOT NULL, state_json TEXT NOT NULL, updated_at INTEGER NOT NULL)"),
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_chat (id INTEGER PRIMARY KEY AUTOINCREMENT, message_id TEXT NOT NULL, service_id TEXT NOT NULL, author TEXT NOT NULL, timestamp_ms INTEGER NOT NULL, payload_json TEXT NOT NULL)"),
    QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_room_chat_mid ON room_chat(service_id, message_id)"),
    QStringLiteral("CREATE INDEX IF NOT EXISTS idx_room_chat_service ON room_chat(service_id, id)"),
    QStringLiteral("CREATE TABLE IF NOT EXISTS room_roles (service_id TEXT NOT NULL, subject TEXT NOT NULL, role TEXT NOT NULL, PRIMARY KEY(service_id, subject))")
  };
  for (const QString& sql : statements) {
    if (!execSql(db, sql, error)) {
      return false;
    }
  }

  qint64 schemaVersion = 0;
  {
    Statement currentVersion(db, "SELECT version FROM room_schema_version LIMIT 1");
    if (currentVersion.stepRow()) {
      schemaVersion = currentVersion.number(0);
    }
  }
  {
    Statement pragmaVersion(db, "PRAGMA user_version");
    if (pragmaVersion.stepRow()) {
      schemaVersion = qMax(schemaVersion, pragmaVersion.number(0));
    }
  }
  if (schemaVersion > 2) {
    if (error) {
      *error = QStringLiteral("База создана более новой версией приложения (версия схемы %1).")
        .arg(schemaVersion);
    }
    return false;
  }

  bool hasServerSeq = false;
  {
    Statement columns(db, "PRAGMA table_info(room_chat)");
    while (columns.stepRow()) {
      if (columns.text(1) == QLatin1String("server_seq")) {
        hasServerSeq = true;
      }
    }
  }
  if (!hasServerSeq
    && !execSql(db, QStringLiteral("ALTER TABLE room_chat ADD COLUMN server_seq INTEGER NOT NULL DEFAULT 0"), error)) {
    return false;
  }
  if (!execSql(db, QStringLiteral("UPDATE room_chat SET server_seq = id WHERE server_seq = 0"), error)
    || !execSql(db, QStringLiteral("CREATE TABLE IF NOT EXISTS room_chat_seq (service_id TEXT PRIMARY KEY, last_seq INTEGER NOT NULL)"), error)
    || !execSql(db, QStringLiteral("INSERT OR IGNORE INTO room_chat_seq(service_id, last_seq) SELECT service_id, COALESCE(MAX(server_seq), 0) FROM room_chat WHERE server_seq > 0 GROUP BY service_id"), error)
    || !execSql(db, QStringLiteral("UPDATE room_chat_seq SET last_seq = MAX(last_seq, (SELECT COALESCE(MAX(server_seq), 0) FROM room_chat WHERE service_id = room_chat_seq.service_id))"), error)
    || !execSql(db, QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_room_chat_server_seq ON room_chat(service_id, server_seq)"), error)) {
    return false;
  }

  Statement updateVersion(db, "UPDATE room_schema_version SET version = 2");
  if (!updateVersion.stepDone()) {
    return dbError(db, QStringLiteral("room_schema_version: "), error);
  }
  if (sqlite3_changes(db) == 0
    && !execSql(db, QStringLiteral("INSERT INTO room_schema_version(version) VALUES (2)"), error)) {
    return false;
  }
  if (!execSql(db, QStringLiteral("PRAGMA user_version = 2"), error)) {
    return false;
  }
  return tx.commit(error);
}

bool SqlCipherRoomStore::loadServices(QVector<ServiceDescriptor>* out, QString* error) {
  if (!out) {
    return false;
  }
  out->clear();
  Statement stmt(db, "SELECT descriptor_json FROM room_services");
  if (!stmt.ready()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  while (stmt.stepRow()) {
    const auto doc = QJsonDocument::fromJson(stmt.text(0).toUtf8());
    const auto descriptor = ServiceDescriptor::fromJson(doc.object(), error);
    if (descriptor) {
      out->append(*descriptor);
    }
  }
  return true;
}

bool SqlCipherRoomStore::saveService(const ServiceDescriptor& descriptor,
  QString* error) {
  Statement stmt(db, "INSERT OR REPLACE INTO room_services(service_id, enabled, descriptor_json) VALUES (?1, ?2, ?3)");
  const QByteArray json = QJsonDocument(descriptor.toJson()).toJson(QJsonDocument::Compact);
  stmt.bindText(1, descriptor.id).bindInt(2, descriptor.enabled ? 1 : 0).bindText(3, QString::fromUtf8(json));
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}

bool SqlCipherRoomStore::removeService(const QString& id, QString* error) {
  Statement stmt(db, "DELETE FROM room_services WHERE service_id=?1");
  stmt.bindText(1, id);
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}

bool SqlCipherRoomStore::saveAccessPolicy(const QString& serviceId,
  const AccessPolicy& policy, QString* error) {
  Statement stmt(db, "INSERT OR REPLACE INTO room_access(service_id, policy_json) VALUES (?1, ?2)");
  const QByteArray json = QJsonDocument(policy.toJson()).toJson(QJsonDocument::Compact);
  stmt.bindText(1, serviceId).bindText(2, QString::fromUtf8(json));
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}

bool SqlCipherRoomStore::loadAccessPolicy(const QString& serviceId,
  AccessPolicy* out, QString* error) {
  if (!out) {
    return false;
  }
  Statement stmt(db, "SELECT policy_json FROM room_access WHERE service_id=?1");
  stmt.bindText(1, serviceId);
  if (!stmt.stepRow()) {
    return false;
  }
  const auto policy = AccessPolicy::fromJson(
    QJsonDocument::fromJson(stmt.text(0).toUtf8()).object(), error);
  if (!policy) {
    return false;
  }
  *out = *policy;
  return true;
}

bool SqlCipherRoomStore::saveRoomState(const QString& serviceId,
  const CollabRoomPersistedState& state, QString* error) {
  Statement stmt(db, "INSERT OR REPLACE INTO room_states(service_id, epoch, leader, state_json, updated_at) VALUES (?1, ?2, ?3, ?4, ?5)");
  const QByteArray json = QJsonDocument(state.documentsState).toJson(QJsonDocument::Compact);
  stmt.bindText(1, serviceId).bindInt(2, static_cast<qint64>(state.epoch))
    .bindText(3, state.leaderPeerId).bindText(4, QString::fromUtf8(json))
    .bindInt(5, QDateTime::currentMSecsSinceEpoch());
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}

bool SqlCipherRoomStore::loadRoomState(const QString& serviceId,
  CollabRoomPersistedState* out, QString* error) {
  if (!out) {
    return false;
  }
  Statement stmt(db, "SELECT epoch, leader, state_json FROM room_states WHERE service_id=?1");
  stmt.bindText(1, serviceId);
  if (!stmt.stepRow()) {
    return false;
  }
  out->epoch = static_cast<quint64>(qMax<qint64>(1, stmt.number(0)));
  out->leaderPeerId = stmt.text(1);
  out->documentsState = QJsonDocument::fromJson(stmt.text(2).toUtf8()).object();
  return true;
}

bool SqlCipherRoomStore::appendChatMessage(const ChatMessage& message,
  QString* error) {
  return appendChatMessageWithSeq(message, nullptr, nullptr, error);
}

bool SqlCipherRoomStore::appendChatMessageWithSeq(const ChatMessage& message,
  qint64* serverSeq, bool* inserted, QString* error) {
  if (serverSeq) {
    *serverSeq = 0;
  }
  if (inserted) {
    *inserted = false;
  }
  if (!db || message.id.isEmpty() || message.serviceId.isEmpty()) {
    if (error) {
      *error = QStringLiteral("Некорректное сообщение или неоткрытая БД чата.");
    }
    return false;
  }

  SqliteTransaction tx(db, error);
  if (!tx.isActive()) {
    return false;
  }

  qint64 foundSeq = 0;
  {
    Statement existing(db, "SELECT server_seq FROM room_chat WHERE service_id=?1 AND message_id=?2");
    existing.bindText(1, message.serviceId).bindText(2, message.id);
    if (existing.stepRow()) {
      foundSeq = existing.number(0);
    }
  }
  if (foundSeq > 0) {
    if (!tx.commit(error)) {
      return false;
    }
    if (serverSeq) {
      *serverSeq = foundSeq;
    }
    return true;
  }

  qint64 nextSeq = 1;
  {
    Statement seqRow(db, "SELECT last_seq FROM room_chat_seq WHERE service_id=?1");
    seqRow.bindText(1, message.serviceId);
    if (seqRow.stepRow()) {
      nextSeq = seqRow.number(0) + 1;
    }
  }
  {
    Statement upsertSeq(db, "INSERT OR REPLACE INTO room_chat_seq(service_id, last_seq) VALUES (?1, ?2)");
    upsertSeq.bindText(1, message.serviceId).bindInt(2, nextSeq);
    if (!upsertSeq.stepDone()) {
      return dbError(db, QStringLiteral("room_chat_seq: "), error);
    }
  }

  ChatMessage stored = message;
  stored.serverSeq = nextSeq;
  const QByteArray json = QJsonDocument(stored.toJson()).toJson(QJsonDocument::Compact);
  {
    Statement insert(db, "INSERT INTO room_chat(message_id, service_id, author, timestamp_ms, payload_json, server_seq) VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
    insert.bindText(1, stored.id).bindText(2, stored.serviceId)
      .bindText(3, stored.author).bindInt(4, stored.timestampMs)
      .bindText(5, QString::fromUtf8(json)).bindInt(6, nextSeq);
    if (!insert.stepDone()) {
      return dbError(db, QStringLiteral("room_chat: "), error);
    }
  }
  if (!tx.commit(error)) {
    return false;
  }
  if (serverSeq) {
    *serverSeq = nextSeq;
  }
  if (inserted) {
    *inserted = true;
  }
  return true;
}

bool SqlCipherRoomStore::loadRecentChat(const QString& serviceId, int limit,
  QVector<ChatMessage>* out, QString* error) {
  if (!out || !db) {
    return false;
  }
  out->clear();
  Statement stmt(db, "SELECT payload_json, server_seq FROM room_chat WHERE service_id=?1 ORDER BY server_seq DESC LIMIT ?2");
  stmt.bindText(1, serviceId).bindInt(2, qMax(1, limit));
  while (stmt.stepRow()) {
    const auto message = ChatMessage::fromJson(
      QJsonDocument::fromJson(stmt.text(0).toUtf8()).object(), error);
    if (message) {
      ChatMessage item = *message;
      item.serverSeq = stmt.number(1);
      out->prepend(item);
    }
  }
  return true;
}

bool SqlCipherRoomStore::loadChatPage(const QString& serviceId, qint64 afterSeq,
  int limit, ChatSyncStorePage* out, QString* error) {
  if (!out || !db) {
    return false;
  }
  out->messages.clear();
  out->nextCursor = qMax<qint64>(0, afterSeq);
  out->hasMore = false;
  out->oldestAvailableSeq = 0;

  if (!loadChatSeqBounds(serviceId, &out->oldestAvailableSeq, nullptr, error)) {
    return false;
  }

  const int pageLimit = qBound(1, limit, ChatSyncMessages::kMaxSyncPageLimit);
  {
    Statement stmt(db, "SELECT payload_json, server_seq FROM room_chat WHERE service_id=?1 AND server_seq > ?2 ORDER BY server_seq ASC LIMIT ?3");
    stmt.bindText(1, serviceId).bindInt(2, afterSeq).bindInt(3, pageLimit + 1);
    QJsonArray jsonItems;
    while (out->messages.size() < pageLimit && stmt.stepRow()) {
      auto message = ChatMessage::fromJson(
        QJsonDocument::fromJson(stmt.text(0).toUtf8()).object(), error);
      if (!message) {
        return false;
      }
      ChatMessage item = *message;
      item.serverSeq = stmt.number(1);

      QJsonArray candidateItems = jsonItems;
      candidateItems.append(item.toJson());
      const QJsonObject probe{
        { QStringLiteral("v"), 1 },
        { QStringLiteral("type"), QStringLiteral("chat-sync-page") },
        { QStringLiteral("service"), serviceId },
        { QStringLiteral("messages"), candidateItems },
        { QStringLiteral("nextCursor"), item.serverSeq },
        { QStringLiteral("hasMore"), true },
        { QStringLiteral("oldestAvailableSeq"), out->oldestAvailableSeq },
      };
      const qsizetype bytes = QJsonDocument(probe).toJson(QJsonDocument::Compact).size();
      if (!out->messages.isEmpty()
        && bytes > ChatSyncMessages::kMaxChatSyncPageBytes) {
        break;
      }
      out->messages.append(item);
      jsonItems = candidateItems;
      out->nextCursor = item.serverSeq;
    }
  }

  Statement more(db, "SELECT 1 FROM room_chat WHERE service_id=?1 AND server_seq > ?2 LIMIT 1");
  more.bindText(1, serviceId).bindInt(2, out->nextCursor);
  out->hasMore = more.stepRow();
  return true;
}

bool SqlCipherRoomStore::loadChatSeqBounds(const QString& serviceId,
  qint64* oldestSeq, qint64* latestSeq, QString* error) {
  if (!db) {
    return false;
  }
  Statement stmt(db, "SELECT COALESCE(MIN(server_seq), 0), COALESCE(MAX(server_seq), 0) FROM room_chat WHERE service_id=?1");
  stmt.bindText(1, serviceId);
  if (!stmt.stepRow()) {
    return dbError(db, QStringLiteral("room_chat bounds: "), error);
  }
  if (oldestSeq) {
    *oldestSeq = stmt.number(0);
  }
  if (latestSeq) {
    *latestSeq = stmt.number(1);
  }
  return true;
}

bool SqlCipherRoomStore::saveRole(const QString& serviceId,
  const QString& subject, const QString& role, QString* error) {
  Statement stmt(db, "INSERT OR REPLACE INTO room_roles(service_id, subject, role) VALUES (?1, ?2, ?3)");
  stmt.bindText(1, serviceId).bindText(2, subject).bindText(3, role);
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}

bool SqlCipherRoomStore::loadRoles(const QString& serviceId,
  QHash<QString, QString>* out, QString* error) {
  if (!out) {
    return false;
  }
  out->clear();
  Statement stmt(db, "SELECT subject, role FROM room_roles WHERE service_id=?1");
  stmt.bindText(1, serviceId);
  while (stmt.stepRow()) {
    out->insert(stmt.text(0), stmt.text(1));
  }
  Q_UNUSED(error);
  return true;
}

bool SqlCipherRoomStore::removeRole(const QString& serviceId,
  const QString& subject, QString* error) {
  Statement stmt(db, "DELETE FROM room_roles WHERE service_id=?1 AND subject=?2");
  stmt.bindText(1, serviceId).bindText(2, subject);
  if (!stmt.stepDone()) {
    if (error) {
      *error = QString::fromUtf8(sqlite3_errmsg(db));
    }
    return false;
  }
  return true;
}
