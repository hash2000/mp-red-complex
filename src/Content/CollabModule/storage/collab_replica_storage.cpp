#include "Content/CollabModule/storage/collab_replica_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

#include <utility>

namespace {

void setError(QString* error, QString* text, const QString& message) {
	*text = message;
	if (error) {
		*error = message;
	}
}

void saveChatProjection(SQLiteConnection* db, const ReplicaOp& op) {
	if (!db || op.type != QStringLiteral("message")) {
		return;
	}
	const QJsonObject payload = op.payload;
	QString messageId = payload.value(QStringLiteral("messageId")).toString();
	if (messageId.isEmpty()) {
		messageId = op.id;
	}
	if (payload.value(QStringLiteral("deleted")).toBool(false)) {
		auto remove = db->prepare(QStringLiteral(
			"DELETE FROM chat_messages WHERE id = :id"));
		if (remove) {
			remove->bindValue(QStringLiteral(":id"), messageId);
			remove->exec();
		}
		return;
	}
	auto projection = db->prepare(QStringLiteral(
		"INSERT OR REPLACE INTO chat_messages"
		" (id, service_id, author, author_name, text, created_at)"
		" VALUES (:id, :service_id, :author, :author_name, :text, :created_at)"));
	if (!projection) {
		return;
	}
	projection->bindValues({
		{ QStringLiteral(":id"), messageId },
		{ QStringLiteral(":service_id"),
			payload.value(QStringLiteral("service")).toString() },
		{ QStringLiteral(":author"),
			payload.value(QStringLiteral("author")).toString() },
		{ QStringLiteral(":author_name"),
			payload.value(QStringLiteral("authorName")).toString() },
		{ QStringLiteral(":text"),
			payload.value(QStringLiteral("text")).toString() },
		{ QStringLiteral(":created_at"),
			payload.value(QStringLiteral("timestampMs")).toInteger() },
	});
	projection->exec();
}

} // namespace

CollabReplicaStorage::CollabReplicaStorage(DatabasesService* databases,
	QString databaseType, QString path)
	: databases(databases)
	, databaseType(std::move(databaseType))
	, databasePath(std::move(path)) {
}

SQLiteConnection* CollabReplicaStorage::connection(QString* error) const {
	if (!databases) {
		setError(error, &errorText, QStringLiteral("Служба баз данных недоступна."));
		return nullptr;
	}
	auto* db = databasePath.isEmpty()
		? databases->connection(databaseType)
		: databases->connection(databaseType, databasePath);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База %1 недоступна.")
			.arg(databaseType));
	}
	return db;
}

bool CollabReplicaStorage::append(const ReplicaOp& op, QString* error) {
	errorText.clear();
	if (!databases) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT OR IGNORE INTO collab_replica_ops"
		" (op_id, stream_id, actor, actor_seq, server_seq, clock, type, payload,"
		" created_at)"
		" VALUES (:op_id, :stream_id, :actor, :actor_seq, :server_seq, :clock,"
		" :type, :payload, :created_at)"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":op_id"), op.id },
		{ QStringLiteral(":stream_id"), op.streamId },
		{ QStringLiteral(":actor"), op.actor },
		{ QStringLiteral(":actor_seq"),
			QVariant::fromValue<qint64>(static_cast<qint64>(op.actorSeq)) },
		{ QStringLiteral(":server_seq"),
			QVariant::fromValue<qint64>(static_cast<qint64>(op.serverSeq)) },
		{ QStringLiteral(":clock"),
			QVariant::fromValue<qint64>(static_cast<qint64>(op.clock)) },
		{ QStringLiteral(":type"), op.type },
		{ QStringLiteral(":payload"),
			QString::fromUtf8(QJsonDocument(op.payload).toJson(
				QJsonDocument::Compact)) },
		{ QStringLiteral(":created_at"),
			QVariant::fromValue<qint64>(op.createdAtMs) },
	});
	if (!statement->exec()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	if (databaseType == QStringLiteral("collab_chat")
		&& op.type == QStringLiteral("message")) {
		saveChatProjection(db, op);
	}
	return true;
}

bool CollabReplicaStorage::contains(const QString& opId) const {
	if (!databases) {
		return false;
	}
	auto* db = connection(nullptr);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT 1 FROM collab_replica_ops WHERE op_id = :op_id LIMIT 1"));
	if (!statement) {
		return false;
	}
	statement->bindValue(QStringLiteral(":op_id"), opId);
	return statement->execQuesry() && statement->next();
}

bool CollabReplicaStorage::setServerSeq(const QString& opId,
	quint64 serverSeq, QString* error) {
	errorText.clear();
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"UPDATE collab_replica_ops SET server_seq = :server_seq"
		" WHERE op_id = :op_id"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":server_seq"),
			QVariant::fromValue<qint64>(static_cast<qint64>(serverSeq)) },
		{ QStringLiteral(":op_id"), opId },
	});
	if (!statement->exec()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	return true;
}

bool CollabReplicaStorage::loadSince(const QString& streamId,
	quint64 afterServerSeq, QVector<ReplicaOp>* out, QString* error) const {
	errorText.clear();
	if (!out) {
		setError(error, &errorText, QStringLiteral("Не задан приёмник операций."));
		return false;
	}
	out->clear();
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT op_id, stream_id, actor, actor_seq, server_seq, clock, type,"
		" payload, created_at FROM collab_replica_ops"
		" WHERE stream_id = :stream_id AND server_seq > :after"
		" ORDER BY server_seq"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":stream_id"), streamId },
		{ QStringLiteral(":after"),
			QVariant::fromValue<qint64>(static_cast<qint64>(afterServerSeq)) },
	});
	if (!statement->execQuesry()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	while (statement->next()) {
		ReplicaOp op;
		op.id = statement->value(QStringLiteral("op_id")).toString();
		op.streamId = statement->value(QStringLiteral("stream_id")).toString();
		op.actor = statement->value(QStringLiteral("actor")).toString();
		op.actorSeq = static_cast<quint64>(
			statement->value(QStringLiteral("actor_seq")).toLongLong());
		op.serverSeq = static_cast<quint64>(
			statement->value(QStringLiteral("server_seq")).toLongLong());
		op.clock = static_cast<quint64>(
			statement->value(QStringLiteral("clock")).toLongLong());
		op.type = statement->value(QStringLiteral("type")).toString();
		op.payload = QJsonDocument::fromJson(
			statement->value(QStringLiteral("payload")).toString().toUtf8())
			.object();
		op.createdAtMs = statement->value(QStringLiteral("created_at")).toLongLong();
		out->append(op);
		if (databaseType == QStringLiteral("collab_chat")) {
			saveChatProjection(db, op);
		}
	}
	return true;
}

bool CollabReplicaStorage::loadAll(const QString& streamId,
	QVector<ReplicaOp>* out, QString* error) const {
	if (!out) {
		setError(error, &errorText, QStringLiteral("Не задан приёмник операций."));
		return false;
	}
	out->clear();
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT op_id, stream_id, actor, actor_seq, server_seq, clock, type,"
		" payload, created_at FROM collab_replica_ops"
		" WHERE stream_id = :stream_id ORDER BY server_seq, created_at"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":stream_id"), streamId },
	});
	if (!statement->execQuesry()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	if (databaseType == QStringLiteral("collab_chat")) {
		// Проекция `chat_messages` полностью пересобирается из журнала: так
		// исправляются и ручные правки самой таблицы, и старые строки удалённых.
		QString serviceFilter = streamId;
		if (serviceFilter.startsWith(QStringLiteral("chat:"))) {
			serviceFilter = serviceFilter.mid(5);
		}
		auto clear = db->prepare(QStringLiteral(
			"DELETE FROM chat_messages WHERE service_id = :service_id"));
		if (clear) {
			clear->bindValue(QStringLiteral(":service_id"), serviceFilter);
			clear->exec();
		}
	}
	while (statement->next()) {
		ReplicaOp op;
		op.id = statement->value(QStringLiteral("op_id")).toString();
		op.streamId = statement->value(QStringLiteral("stream_id")).toString();
		op.actor = statement->value(QStringLiteral("actor")).toString();
		op.actorSeq = static_cast<quint64>(
			statement->value(QStringLiteral("actor_seq")).toLongLong());
		op.serverSeq = static_cast<quint64>(
			statement->value(QStringLiteral("server_seq")).toLongLong());
		op.clock = static_cast<quint64>(
			statement->value(QStringLiteral("clock")).toLongLong());
		op.type = statement->value(QStringLiteral("type")).toString();
		op.payload = QJsonDocument::fromJson(
			statement->value(QStringLiteral("payload")).toString().toUtf8())
			.object();
		op.createdAtMs = statement->value(QStringLiteral("created_at")).toLongLong();
		out->append(op);
		if (databaseType == QStringLiteral("collab_chat")) {
			saveChatProjection(db, op);
		}
	}
	return true;
}

bool CollabReplicaStorage::clearBefore(const QString& streamId,
	quint64 serverSeq, QString* error) {
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_replica_ops"
		" WHERE stream_id = :stream_id AND server_seq < :server_seq"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":stream_id"), streamId },
		{ QStringLiteral(":server_seq"),
			QVariant::fromValue<qint64>(static_cast<qint64>(serverSeq)) },
	});
	if (!statement->exec()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	return true;
}

quint64 CollabReplicaStorage::lastServerSeq(const QString& streamId) const {
	if (!databases) {
		return 0;
	}
	auto* db = connection(nullptr);
	if (!db) {
		return 0;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT COALESCE(MAX(server_seq), 0) AS seq"
		" FROM collab_replica_ops WHERE stream_id = :stream_id"));
	if (!statement) {
		return 0;
	}
	statement->bindValue(QStringLiteral(":stream_id"), streamId);
	if (!statement->execQuesry() || !statement->next()) {
		return 0;
	}
	return static_cast<quint64>(statement->value(QStringLiteral("seq")).toLongLong());
}

bool CollabReplicaStorage::save(const ReplicaSnapshot& snapshot,
	QString* error) {
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_replica_snapshots"
		" (stream_id, revision, payload, created_at)"
		" VALUES (:stream_id, :revision, :payload, :created_at)"
		" ON CONFLICT(stream_id) DO UPDATE SET revision = excluded.revision,"
		" payload = excluded.payload, created_at = excluded.created_at"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":stream_id"), snapshot.streamId },
		{ QStringLiteral(":revision"),
			QVariant::fromValue<qint64>(static_cast<qint64>(snapshot.revision)) },
		{ QStringLiteral(":payload"),
			QString::fromUtf8(QJsonDocument(snapshot.state).toJson(
				QJsonDocument::Compact)) },
		{ QStringLiteral(":created_at"),
			QVariant::fromValue<qint64>(snapshot.createdAtMs) },
	});
	if (!statement->exec()) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	return true;
}

std::optional<ReplicaSnapshot> CollabReplicaStorage::load(
	const QString& streamId, QString* error) const {
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return std::nullopt;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT stream_id, revision, payload, created_at"
		" FROM collab_replica_snapshots WHERE stream_id = :stream_id"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return std::nullopt;
	}
	statement->bindValue(QStringLiteral(":stream_id"), streamId);
	if (!statement->execQuesry() || !statement->next()) {
		return std::nullopt;
	}
	ReplicaSnapshot snapshot;
	snapshot.streamId = statement->value(QStringLiteral("stream_id")).toString();
	snapshot.revision = static_cast<quint64>(
		statement->value(QStringLiteral("revision")).toLongLong());
	snapshot.state = QJsonDocument::fromJson(
		statement->value(QStringLiteral("payload")).toString().toUtf8()).object();
	snapshot.createdAtMs = statement->value(QStringLiteral("created_at")).toLongLong();
	return snapshot;
}

bool CollabReplicaStorage::remove(const QString& streamId, QString* error) {
	auto* db = connection(error);
	if (!db) {
		setError(error, &errorText, QStringLiteral("База collab недоступна."));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_replica_snapshots WHERE stream_id = :stream_id"));
	if (!statement) {
		setError(error, &errorText, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":stream_id"), streamId);
	return statement->exec();
}
