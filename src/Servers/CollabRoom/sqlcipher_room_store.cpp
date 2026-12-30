#include "sqlcipher_room_store.h"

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
	Statement check(db, "SELECT count(*) FROM room_schema_version");
	qint64 count = 0;
	if (check.stepRow()) {
		count = check.number(0);
	}
	if (count == 0) {
		return execSql(db, QStringLiteral("INSERT INTO room_schema_version(version) VALUES (1)"), error);
	}
	return true;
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
	Statement stmt(db, "INSERT OR IGNORE INTO room_chat(message_id, service_id, author, timestamp_ms, payload_json) VALUES (?1, ?2, ?3, ?4, ?5)");
	const QByteArray json = QJsonDocument(message.toJson()).toJson(QJsonDocument::Compact);
	stmt.bindText(1, message.id).bindText(2, message.serviceId)
		.bindText(3, message.author).bindInt(4, message.timestampMs)
		.bindText(5, QString::fromUtf8(json));
	if (!stmt.stepDone()) {
		if (error) {
			*error = QString::fromUtf8(sqlite3_errmsg(db));
		}
		return false;
	}
	return true;
}

bool SqlCipherRoomStore::loadRecentChat(const QString& serviceId, int limit,
	QVector<ChatMessage>* out, QString* error) {
	if (!out) {
		return false;
	}
	out->clear();
	Statement stmt(db, "SELECT payload_json FROM room_chat WHERE service_id=?1 ORDER BY id DESC LIMIT ?2");
	stmt.bindText(1, serviceId).bindInt(2, qMax(1, limit));
	while (stmt.stepRow()) {
		const auto message = ChatMessage::fromJson(
			QJsonDocument::fromJson(stmt.text(0).toUtf8()).object(), error);
		if (message) {
			out->prepend(*message);
		}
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
