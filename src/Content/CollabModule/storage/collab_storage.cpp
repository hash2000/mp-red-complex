#include "Content/CollabModule/storage/collab_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <algorithm>

#include <utility>

namespace {

constexpr auto kDatabaseAlias = "collab";

QString serviceInsertSql() {
	return QStringLiteral(
		"INSERT INTO collab_services ("
		"id, name, kind, enabled, port_mode, port, visibility, visible_in_lobby,"
		" trust_mode,"
		" max_participants, owner,"
		"policy_revision, authority_epoch, authority_owner, authority_leader,"
		"authority_endpoint, revision, updated_at"
		") VALUES ("
		":id, :name, :kind, :enabled, :port_mode, :port, :visibility,"
		":visible_in_lobby, :trust_mode,"
		":max_participants, :owner,"
		":policy_revision, :authority_epoch, :authority_owner, :authority_leader,"
		":authority_endpoint, :revision, :updated_at"
		") ON CONFLICT(id) DO UPDATE SET "
		"name = excluded.name, kind = excluded.kind, enabled = excluded.enabled,"
		"port_mode = excluded.port_mode, port = excluded.port,"
		"visibility = excluded.visibility,"
		"visible_in_lobby = excluded.visible_in_lobby,"
		"trust_mode = excluded.trust_mode,"
		"max_participants = excluded.max_participants, owner = excluded.owner,"
		"policy_revision = excluded.policy_revision,"
		"authority_epoch = excluded.authority_epoch,"
		"authority_owner = excluded.authority_owner,"
		"authority_leader = excluded.authority_leader,"
		"authority_endpoint = excluded.authority_endpoint,"
		"revision = excluded.revision, updated_at = excluded.updated_at");
}

} // namespace

CollabStorage::CollabStorage(DatabasesService* databases)
	: databases(databases) {
	migrateLegacyPlaintext();
}

void CollabStorage::migrateLegacyPlaintext() {
	if (!databases) {
		return;
	}
	const auto type = databases->databaseType(QStringLiteral("collab"));
	if (!type || !type->encrypted) {
		return;
	}
	const QString path = databases->databasePath(QStringLiteral("collab"));
	if (path.isEmpty() || !QFileInfo::exists(path)) {
		return;
	}
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const QByteArray header = file.read(16);
	file.close();
	if (!header.startsWith("SQLite format 3")) {
		return;
	}
	const QByteArray key = databases->encryptionKeyHex();
	if (key.isEmpty()) {
		qWarning() << "CollabStorage: plaintext collab.db and no encryption key";
		return;
	}

	const QString encryptedPath = path + QStringLiteral(".encrypted");
	QFile::remove(encryptedPath);
	SQLiteConnection legacy;
	if (!legacy.open(QStringLiteral("file=%1;").arg(path))) {
		qWarning() << "CollabStorage: cannot open legacy collab.db";
		return;
	}
	const QString escapedPath = encryptedPath;
	const bool attached = legacy.execute(QStringLiteral(
		"ATTACH DATABASE '%1' AS encrypted KEY \"x'%2'\"")
		.arg(escapedPath, QString::fromLatin1(key)));
	if (!attached || !legacy.execute(QStringLiteral(
		"SELECT sqlcipher_export('encrypted')"))) {
		qWarning() << "CollabStorage: sqlcipher export failed";
		legacy.close();
		QFile::remove(encryptedPath);
		return;
	}
	legacy.execute(QStringLiteral("DETACH DATABASE encrypted"));
	legacy.close();

	const QString backupPath = path + QStringLiteral(".plain.bak");
	QFile::remove(backupPath);
	if (!QFile::rename(path, backupPath)
		|| !QFile::rename(encryptedPath, path)) {
		qWarning() << "CollabStorage: cannot replace plaintext collab.db";
		if (QFileInfo::exists(backupPath) && !QFileInfo::exists(path)) {
			QFile::rename(backupPath, path);
		}
		return;
	}
	QFile::remove(path + QStringLiteral("-wal"));
	QFile::remove(path + QStringLiteral("-shm"));
	qInfo() << "CollabStorage: migrated collab.db to SQLCipher";
}

SQLiteConnection* CollabStorage::connection(QString* error) const {
	if (!databases) {
		assignError(error, QStringLiteral("Служба баз данных недоступна"));
		return nullptr;
	}
	auto* db = databases->connection(QString::fromLatin1(kDatabaseAlias));
	if (!db) {
		assignError(error, QStringLiteral("База collab недоступна"));
	}
	return db;
}

void CollabStorage::assignError(QString* error, const QString& message) const {
	errorText = message;
	if (error) {
		*error = message;
	}
}

bool CollabStorage::loadServices(QVector<ServiceDescriptor>* services,
	QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!services) {
		assignError(error, QStringLiteral("Не задан приёмник сервисов"));
		return false;
	}
	services->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}

	auto reader = db->executeQuery(QStringLiteral(
		"SELECT id, name, kind, enabled, port_mode, port, visibility,"
		" visible_in_lobby, trust_mode,"
		" max_participants, owner,"
		" policy_revision, authority_epoch, authority_owner, authority_leader,"
		" authority_endpoint, revision"
		" FROM collab_services ORDER BY id"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}

	while (reader->next()) {
		ServiceDescriptor descriptor;
		descriptor.id = reader->value(QStringLiteral("id")).toString();
		descriptor.name = reader->value(QStringLiteral("name")).toString();
		descriptor.kind = reader->value(QStringLiteral("kind")).toString();
		descriptor.enabled = reader->value(QStringLiteral("enabled")).toInt() != 0;
		descriptor.portMode = servicePortModeFromName(
			reader->value(QStringLiteral("port_mode")).toString())
			.value_or(ServicePortMode::Inherit);
		descriptor.port = static_cast<quint16>(
			qBound(0, reader->value(QStringLiteral("port")).toInt(), 65535));
		descriptor.visibility = serviceVisibilityFromName(
			reader->value(QStringLiteral("visibility")).toString())
			.value_or(ServiceVisibility::Listed);
		descriptor.visibleInLobby =
			reader->value(QStringLiteral("visible_in_lobby")).toInt() != 0;
		descriptor.trustMode = serviceTrustModeFromName(
			reader->value(QStringLiteral("trust_mode")).toString())
			.value_or(ServiceTrustMode::GuestRoom);
		const int storedParticipants =
			reader->value(QStringLiteral("max_participants")).toInt();
		descriptor.maxParticipants = static_cast<quint32>(qBound(2,
			storedParticipants > 0 ? storedParticipants : 16, 64));
		descriptor.owner = reader->value(QStringLiteral("owner")).toString();
		descriptor.policyRevision = static_cast<quint64>(
			qMax<qint64>(0, reader->value(QStringLiteral("policy_revision")).toLongLong()));
		descriptor.authority.epoch = static_cast<quint64>(
			qMax<qint64>(0, reader->value(QStringLiteral("authority_epoch")).toLongLong()));
		descriptor.authority.owner =
			reader->value(QStringLiteral("authority_owner")).toString();
		descriptor.authority.leader =
			reader->value(QStringLiteral("authority_leader")).toString();
		descriptor.authority.endpoint =
			reader->value(QStringLiteral("authority_endpoint")).toString();
		descriptor.revision = static_cast<quint64>(
			qMax<qint64>(1, reader->value(QStringLiteral("revision")).toLongLong()));

		auto documentReader = db->prepare(QStringLiteral(
			"SELECT document_id, class, title, storage_kind, storage_ref"
			" FROM collab_service_documents WHERE service_id = :service_id"
			" ORDER BY document_id"));
		if (!documentReader) {
			assignError(error, db->lastError());
			return false;
		}
		documentReader->bindValue(QStringLiteral(":service_id"), descriptor.id);
		if (!documentReader->execQuesry()) {
			assignError(error, db->lastError());
			return false;
		}
		while (documentReader->next()) {
			ServiceDocument document;
			document.id = documentReader->value(QStringLiteral("document_id")).toString();
			document.documentClass =
				documentReader->value(QStringLiteral("class")).toString();
			document.title = documentReader->value(QStringLiteral("title")).toString();
			document.storageKind =
				documentReader->value(QStringLiteral("storage_kind")).toString();
			document.storageRef =
				documentReader->value(QStringLiteral("storage_ref")).toString();
			descriptor.document = document;
		}

		auto deputyReader = db->prepare(QStringLiteral(
			"SELECT user_hash, priority, mode, accepted FROM collab_deputies"
			" WHERE service_id = :service_id ORDER BY priority"));
		if (!deputyReader) {
			assignError(error, db->lastError());
			return false;
		}
		deputyReader->bindValue(QStringLiteral(":service_id"), descriptor.id);
		if (!deputyReader->execQuesry()) {
			assignError(error, db->lastError());
			return false;
		}
		while (deputyReader->next()) {
			const QString user = deputyReader->value(QStringLiteral("user_hash")).toString();
			if (!user.isEmpty()) {
				ServiceSuccessor successor;
				successor.subject = user;
				successor.priority = deputyReader->value(QStringLiteral("priority")).toInt();
				successor.mode = deputyReader->value(QStringLiteral("mode")).toString() == QLatin1String("cold")
					? QStringLiteral("cold") : QStringLiteral("hot");
				successor.accepted = deputyReader->value(QStringLiteral("accepted")).toInt() != 0;
				descriptor.authority.deputies.append(successor);
				descriptor.authority.successors.append(user);
			}
		}

		QString validationError;
		if (!descriptor.validate(&validationError)) {
			assignError(error, QStringLiteral("Сервис %1 повреждён: %2")
				.arg(descriptor.id, validationError));
			return false;
		}
		services->append(descriptor);
	}
	return true;
}

bool CollabStorage::saveService(const ServiceDescriptor& descriptor, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	QString validationError;
	if (!descriptor.validate(&validationError)) {
		assignError(error, validationError);
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}

	const bool wasInTransaction = db->inTransaction();
	if (!wasInTransaction && !db->beginTransaction()) {
		assignError(error, db->lastError());
		return false;
	}
	auto fail = [this, db, error, wasInTransaction](const QString& message) {
		assignError(error, message.isEmpty() ? db->lastError() : message);
		if (!wasInTransaction) {
			db->rollback();
		}
		return false;
	};

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	auto statement = db->prepare(serviceInsertSql());
	if (!statement) {
		return fail(db->lastError());
	}
	statement->bindValues({
		{ QStringLiteral(":id"), descriptor.id },
		{ QStringLiteral(":name"), descriptor.name },
		{ QStringLiteral(":kind"), descriptor.kind },
		{ QStringLiteral(":enabled"), descriptor.enabled ? 1 : 0 },
		{ QStringLiteral(":port_mode"), servicePortModeName(descriptor.portMode) },
		{ QStringLiteral(":port"), static_cast<int>(descriptor.port) },
		{ QStringLiteral(":visibility"), serviceVisibilityName(descriptor.visibility) },
		{ QStringLiteral(":visible_in_lobby"), descriptor.visibleInLobby ? 1 : 0 },
		{ QStringLiteral(":trust_mode"), serviceTrustModeName(descriptor.trustMode) },
		{ QStringLiteral(":max_participants"),
			static_cast<int>(descriptor.maxParticipants) },
		{ QStringLiteral(":owner"), descriptor.owner },
		{ QStringLiteral(":policy_revision"),
			QVariant::fromValue<qint64>(static_cast<qint64>(descriptor.policyRevision)) },
		{ QStringLiteral(":authority_epoch"),
			QVariant::fromValue<qint64>(static_cast<qint64>(descriptor.authority.epoch)) },
		{ QStringLiteral(":authority_owner"), descriptor.authority.owner },
		{ QStringLiteral(":authority_leader"), descriptor.authority.leader },
		{ QStringLiteral(":authority_endpoint"), descriptor.authority.endpoint },
		{ QStringLiteral(":revision"),
			QVariant::fromValue<qint64>(static_cast<qint64>(descriptor.revision)) },
		{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(now) },
	});
	if (!statement->exec()) {
		return fail(db->lastError());
	}

	auto deleteDocuments = db->prepare(QStringLiteral(
		"DELETE FROM collab_service_documents WHERE service_id = :service_id"));
	if (!deleteDocuments) {
		return fail(db->lastError());
	}
	deleteDocuments->bindValue(QStringLiteral(":service_id"), descriptor.id);
	if (!deleteDocuments->exec()) {
		return fail(db->lastError());
	}

	auto insertDocument = db->prepare(QStringLiteral(
		"INSERT INTO collab_service_documents"
		" (service_id, document_id, class, title, storage_kind, storage_ref)"
		" VALUES (:service_id, :document_id, :class, :title, :storage_kind, :storage_ref)"));
	if (!insertDocument) {
		return fail(db->lastError());
	}
	insertDocument->bindValues({
		{ QStringLiteral(":service_id"), descriptor.id },
		{ QStringLiteral(":document_id"), descriptor.document.id },
		{ QStringLiteral(":class"), descriptor.document.documentClass },
		{ QStringLiteral(":title"), descriptor.document.title },
		{ QStringLiteral(":storage_kind"), descriptor.document.storageKind },
		{ QStringLiteral(":storage_ref"), descriptor.document.storageRef },
	});
	if (!insertDocument->exec()) {
		return fail(db->lastError());
	}

	auto deleteDeputies = db->prepare(QStringLiteral(
		"DELETE FROM collab_deputies WHERE service_id = :service_id"));
	if (!deleteDeputies) {
		return fail(db->lastError());
	}
	deleteDeputies->bindValue(QStringLiteral(":service_id"), descriptor.id);
	if (!deleteDeputies->exec()) {
		return fail(db->lastError());
	}
	auto insertDeputy = db->prepare(QStringLiteral(
		"INSERT INTO collab_deputies"
		" (service_id, user_hash, priority, mode, accepted, updated_at)"
		" VALUES (:service_id, :user_hash, :priority, :mode, :accepted, :updated_at)"));
	if (!insertDeputy) {
		return fail(db->lastError());
	}
	QVector<ServiceSuccessor> orderedDeputies = descriptor.authority.deputies;
	if (orderedDeputies.isEmpty()) {
		ServiceAuthority tempAuthority = descriptor.authority;
		tempAuthority.syncDeputiesFromSuccessors();
		orderedDeputies = tempAuthority.deputies;
	}
	std::stable_sort(orderedDeputies.begin(), orderedDeputies.end(),
		[](const ServiceSuccessor& a, const ServiceSuccessor& b) {
			return a.priority < b.priority;
		});
	for (int index = 0; index < orderedDeputies.size(); index++) {
		const auto& deputy = orderedDeputies.at(index);
		insertDeputy->reset();
		insertDeputy->bindValues({
			{ QStringLiteral(":service_id"), descriptor.id },
			{ QStringLiteral(":user_hash"), deputy.subject },
			{ QStringLiteral(":priority"), index },
			{ QStringLiteral(":mode"), deputy.mode == QLatin1String("cold") ? QStringLiteral("cold") : QStringLiteral("hot") },
			{ QStringLiteral(":accepted"), deputy.accepted ? 1 : 0 },
			{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(now) },
		});
		if (!insertDeputy->exec()) {
			return fail(db->lastError());
		}
	}

	if (!wasInTransaction && !db->commit()) {
		return fail(db->lastError());
	}
	return true;
}

bool CollabStorage::removeService(const QString& id, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}

	const bool wasInTransaction = db->inTransaction();
	if (!wasInTransaction && !db->beginTransaction()) {
		assignError(error, db->lastError());
		return false;
	}
	const auto run = [db, &id](const char* sql) {
		auto statement = db->prepare(QString::fromLatin1(sql));
		if (!statement) {
			return false;
		}
		statement->bindValue(QStringLiteral(":id"), id);
		return statement->exec();
	};
	const bool ok = run("DELETE FROM collab_service_documents WHERE service_id = :id")
		&& run("DELETE FROM collab_deputies WHERE service_id = :id")
		&& run("DELETE FROM collab_access WHERE service_id = :id")
		&& run("DELETE FROM collab_services WHERE id = :id");
	if (!ok) {
		assignError(error, db->lastError());
		if (!wasInTransaction) {
			db->rollback();
		}
		return false;
	}
	if (!wasInTransaction && !db->commit()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadAccessPolicy(const QString& serviceId, AccessPolicy* policy,
	QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!policy) {
		assignError(error, QStringLiteral("Не задан приёмник политики доступа"));
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}

	quint64 revision = 0;
	auto revisionReader = db->prepare(QStringLiteral(
		"SELECT policy_revision FROM collab_services WHERE id = :id"));
	if (!revisionReader) {
		assignError(error, db->lastError());
		return false;
	}
	revisionReader->bindValue(QStringLiteral(":id"), serviceId);
	if (!revisionReader->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}
	if (revisionReader->next()) {
		revision = static_cast<quint64>(qMax<qint64>(0,
			revisionReader->value(0).toLongLong()));
	}

	auto reader = db->prepare(QStringLiteral(
		"SELECT subject, scope, key, value FROM collab_access"
		" WHERE service_id = :service_id ORDER BY subject, scope, key"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}
	reader->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!reader->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}

	QJsonArray rules;
	while (reader->next()) {
		QJsonObject rule;
		rule.insert(QStringLiteral("subject"),
			reader->value(QStringLiteral("subject")).toString());
		rule.insert(QStringLiteral("scope"),
			reader->value(QStringLiteral("scope")).toString());
		rule.insert(QStringLiteral("key"),
			reader->value(QStringLiteral("key")).toString());
		QJsonValue value;
		const QJsonDocument valueDocument = QJsonDocument::fromJson(
			reader->value(QStringLiteral("value")).toString().toUtf8());
		if (valueDocument.isArray() && !valueDocument.array().isEmpty()) {
			value = valueDocument.array().first();
		}
		else {
			value = QJsonValue(reader->value(QStringLiteral("value")).toString());
		}
		rule.insert(QStringLiteral("value"), value);
		rules.append(rule);
	}

	QJsonObject object;
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	object.insert(QStringLiteral("rules"), rules);
	const auto parsed = AccessPolicy::fromJson(object, error);
	if (!parsed) {
		assignError(error, error ? *error : QStringLiteral("Политика доступа повреждена."));
		return false;
	}
	*policy = *parsed;
	return true;
}

bool CollabStorage::saveAccessPolicy(const QString& serviceId,
	const AccessPolicy& policy, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}

	const bool wasInTransaction = db->inTransaction();
	if (!wasInTransaction && !db->beginTransaction()) {
		assignError(error, db->lastError());
		return false;
	}
	auto fail = [this, db, error, wasInTransaction](const QString& message) {
		assignError(error, message.isEmpty() ? db->lastError() : message);
		if (!wasInTransaction) {
			db->rollback();
		}
		return false;
	};

	auto remove = db->prepare(QStringLiteral(
		"DELETE FROM collab_access WHERE service_id = :service_id"));
	if (!remove) {
		return fail(db->lastError());
	}
	remove->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!remove->exec()) {
		return fail(db->lastError());
	}

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO collab_access"
		" (service_id, subject, scope, key, value, updated_at)"
		" VALUES (:service_id, :subject, :scope, :key, :value, :updated_at)"));
	if (!insert) {
		return fail(db->lastError());
	}
	for (const auto& rule : policy.rules()) {
		QJsonArray wrapper;
		wrapper.append(rule.value);
		const QString value = QString::fromUtf8(
			QJsonDocument(wrapper).toJson(QJsonDocument::Compact));
		insert->reset();
		insert->bindValues({
			{ QStringLiteral(":service_id"), serviceId },
			{ QStringLiteral(":subject"), rule.subject },
			{ QStringLiteral(":scope"), rule.scope },
			{ QStringLiteral(":key"), rule.key },
			{ QStringLiteral(":value"), value },
			{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(now) },
		});
		if (!insert->exec()) {
			return fail(db->lastError());
		}
	}

	auto update = db->prepare(QStringLiteral(
		"UPDATE collab_services SET policy_revision = :revision,"
		" updated_at = :updated_at WHERE id = :id"));
	if (!update) {
		return fail(db->lastError());
	}
	update->bindValues({
		{ QStringLiteral(":revision"),
			QVariant::fromValue<qint64>(static_cast<qint64>(policy.revision())) },
		{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(now) },
		{ QStringLiteral(":id"), serviceId },
	});
	if (!update->exec()) {
		return fail(db->lastError());
	}

	if (!wasInTransaction && !db->commit()) {
		return fail(db->lastError());
	}
	return true;
}

bool CollabStorage::loadAliases(QHash<QString, QString>* aliases,
	QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!aliases) {
		assignError(error, QStringLiteral("Не задан приёмник псевдонимов"));
		return false;
	}
	aliases->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT subject, alias FROM collab_aliases ORDER BY subject"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}
	while (reader->next()) {
		const QString subject = reader->value(QStringLiteral("subject")).toString();
		const QString alias = reader->value(QStringLiteral("alias")).toString();
		if (!subject.isEmpty() && !alias.isEmpty()) {
			aliases->insert(subject, alias);
		}
	}
	return true;
}

bool CollabStorage::loadAliasRecords(QVector<LocalAliasRecord>* records,
	QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!records) {
		assignError(error, QStringLiteral("Не задан приёмник псевдонимов"));
		return false;
	}
	records->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT subject, alias, updated_at FROM collab_aliases"
		" ORDER BY updated_at DESC, subject"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}
	while (reader->next()) {
		LocalAliasRecord record;
		record.subject = reader->value(QStringLiteral("subject")).toString();
		record.alias = reader->value(QStringLiteral("alias")).toString();
		record.updatedAt = reader->value(QStringLiteral("updated_at")).toLongLong();
		if (!record.subject.isEmpty() && !record.alias.isEmpty()) {
			records->append(record);
		}
	}
	return true;
}

bool CollabStorage::saveAlias(const QString& subject, const QString& alias,
	QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (subject.trimmed().isEmpty() || alias.trimmed().isEmpty()) {
		assignError(error, QStringLiteral("Нужны субъект и локальное имя."));
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_aliases (subject, alias, updated_at)"
		" VALUES (:subject, :alias, :updated_at)"
		" ON CONFLICT(subject) DO UPDATE SET alias = excluded.alias,"
		" updated_at = excluded.updated_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":subject"), subject },
		{ QStringLiteral(":alias"), alias },
		{ QStringLiteral(":updated_at"),
			QVariant::fromValue<qint64>(QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::removeAlias(const QString& subject, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_aliases WHERE subject = :subject"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":subject"), subject);
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadParticipantColors(QHash<QString, int>* colors,
	QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!colors) {
		assignError(error, QStringLiteral("Не задан приёмник цветов"));
		return false;
	}
	colors->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT subject, color FROM collab_participant_colors"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}
	while (reader->next()) {
		const QString subject = reader->value(QStringLiteral("subject")).toString();
		if (!subject.isEmpty()) {
			colors->insert(subject,
				reader->value(QStringLiteral("color")).toInt());
		}
	}
	return true;
}

bool CollabStorage::saveParticipantColor(const QString& subject, int color,
	QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (subject.trimmed().isEmpty() || color < 0) {
		assignError(error, QStringLiteral("Нужны субъект и номер цвета."));
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_participant_colors (subject, color, updated_at)"
		" VALUES (:subject, :color, :updated_at)"
		" ON CONFLICT(subject) DO UPDATE SET color = excluded.color,"
		" updated_at = excluded.updated_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":subject"), subject },
		{ QStringLiteral(":color"), color },
		{ QStringLiteral(":updated_at"),
			QVariant::fromValue<qint64>(QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadPeerAccess(QHash<QString, PeerAccessRecord>* records,
	QString* error) const {
	errorText.clear();
	if (!records) {
		assignError(error, QStringLiteral("Не задан приёмник доступа."));
		return false;
	}
	records->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT subject, display_name, decision, updated_at"
		" FROM collab_peer_access ORDER BY updated_at DESC"));
	if (!reader) {
		assignError(error, db->lastError());
		return false;
	}
	while (reader->next()) {
		PeerAccessRecord record;
		record.subject = reader->value(QStringLiteral("subject")).toString();
		record.displayName = reader->value(QStringLiteral("display_name")).toString();
		record.decision = reader->value(QStringLiteral("decision")).toString();
		record.updatedAt = reader->value(QStringLiteral("updated_at")).toLongLong();
		if (!record.subject.isEmpty()) {
			records->insert(record.subject, record);
		}
	}
	return true;
}

bool CollabStorage::savePeerAccess(const PeerAccessRecord& record,
	QString* error) {
	errorText.clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_peer_access"
		" (subject, display_name, decision, updated_at)"
		" VALUES (:subject, :display_name, :decision, :updated_at)"
		" ON CONFLICT(subject) DO UPDATE SET"
		" display_name = excluded.display_name,"
		" decision = excluded.decision, updated_at = excluded.updated_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":subject"), record.subject },
		{ QStringLiteral(":display_name"), record.displayName },
		{ QStringLiteral(":decision"), record.decision },
		{ QStringLiteral(":updated_at"),
			QVariant::fromValue<qint64>(record.updatedAt > 0
				? record.updatedAt : QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::removePeerAccess(const QString& subject, QString* error) {
	errorText.clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_peer_access WHERE subject = :subject"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":subject"), subject);
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadRoles(const QString& serviceId,
	QHash<QString, ServiceRole>* roles, QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!roles) {
		assignError(error, QStringLiteral("Не задан приёмник ролей."));
		return false;
	}
	roles->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT subject, role FROM collab_roles"
		" WHERE service_id = :service_id ORDER BY subject"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}
	while (statement->next()) {
		const QString subject = statement->value(QStringLiteral("subject")).toString();
		const auto role = serviceRoleFromName(
			statement->value(QStringLiteral("role")).toString());
		if (!subject.isEmpty() && role) {
			roles->insert(subject, *role);
		}
	}
	return true;
}

bool CollabStorage::saveRole(const QString& serviceId, const QString& subject,
	ServiceRole role, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (serviceId.trimmed().isEmpty() || subject.trimmed().isEmpty()) {
		assignError(error, QStringLiteral("Нужны сервис и субъект роли."));
		return false;
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_roles (service_id, subject, role, granted_at)"
		" VALUES (:service_id, :subject, :role, :granted_at)"
		" ON CONFLICT(service_id, subject) DO UPDATE SET"
		" role = excluded.role, granted_at = excluded.granted_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":service_id"), serviceId },
		{ QStringLiteral(":subject"), subject },
		{ QStringLiteral(":role"), serviceRoleName(role) },
		{ QStringLiteral(":granted_at"),
			QVariant::fromValue<qint64>(QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::removeRole(const QString& serviceId, const QString& subject,
	QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_roles"
		" WHERE service_id = :service_id AND subject = :subject"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":service_id"), serviceId },
		{ QStringLiteral(":subject"), subject },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::appendAudit(const AuditEntry& entry, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_audit"
		" (service_id, actor, action, target, details, created_at)"
		" VALUES (:service_id, :actor, :action, :target, :details, :created_at)"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":service_id"), entry.serviceId },
		{ QStringLiteral(":actor"), entry.actor },
		{ QStringLiteral(":action"), entry.action },
		{ QStringLiteral(":target"), entry.target },
		{ QStringLiteral(":details"), entry.details },
		{ QStringLiteral(":created_at"),
			QVariant::fromValue<qint64>(entry.timestampMs) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadAudit(const QString& serviceId, int limit,
	QVector<AuditEntry>* entries, QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!entries) {
		assignError(error, QStringLiteral("Не задан приёмник аудита."));
		return false;
	}
	entries->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT service_id, actor, action, target, details, created_at"
		" FROM collab_audit WHERE service_id = :service_id"
		" ORDER BY id DESC LIMIT :limit"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":service_id"), serviceId },
		{ QStringLiteral(":limit"), qMax(1, limit) },
	});
	if (!statement->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}
	while (statement->next()) {
		AuditEntry entry;
		entry.serviceId = statement->value(QStringLiteral("service_id")).toString();
		entry.actor = statement->value(QStringLiteral("actor")).toString();
		entry.action = statement->value(QStringLiteral("action")).toString();
		entry.target = statement->value(QStringLiteral("target")).toString();
		entry.details = statement->value(QStringLiteral("details")).toString();
		entry.timestampMs = statement->value(QStringLiteral("created_at")).toLongLong();
		entries->append(entry);
	}
	return true;
}

bool CollabStorage::saveInvite(const InviteRecord& invite, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_invites"
		" (jti, service_id, role, issuer, issued_at, expires_at,"
		" max_uses, uses, revoked, token)"
		" VALUES (:jti, :service_id, :role, :issuer, :issued_at, :expires_at,"
		" :max_uses, :uses, :revoked, :token)"
		" ON CONFLICT(jti) DO UPDATE SET revoked = excluded.revoked,"
		" uses = excluded.uses,"
		" token = CASE WHEN excluded.token <> '' THEN excluded.token"
		" ELSE collab_invites.token END"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":jti"), invite.jti },
		{ QStringLiteral(":service_id"), invite.serviceId },
		{ QStringLiteral(":role"), invite.role },
		{ QStringLiteral(":issuer"), invite.issuer },
		{ QStringLiteral(":issued_at"), invite.issuedAtMs },
		{ QStringLiteral(":expires_at"), invite.expiresAtMs },
		{ QStringLiteral(":max_uses"), invite.maxUses },
		{ QStringLiteral(":uses"), invite.uses },
		{ QStringLiteral(":revoked"), invite.revoked ? 1 : 0 },
		{ QStringLiteral(":token"), invite.token },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadInvites(const QString& serviceId,
	QVector<InviteRecord>* invites, QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!invites) {
		assignError(error, QStringLiteral("Не задан приёмник приглашений."));
		return false;
	}
	invites->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT jti, service_id, role, issuer, issued_at, expires_at,"
		" max_uses, uses, revoked, token FROM collab_invites"
		" WHERE (:service_id = '' OR service_id = :service_id)"
		" ORDER BY issued_at DESC"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}
	while (statement->next()) {
		InviteRecord invite;
		invite.jti = statement->value(QStringLiteral("jti")).toString();
		invite.serviceId = statement->value(QStringLiteral("service_id")).toString();
		invite.role = statement->value(QStringLiteral("role")).toString();
		invite.issuer = statement->value(QStringLiteral("issuer")).toString();
		invite.issuedAtMs = statement->value(QStringLiteral("issued_at")).toLongLong();
		invite.expiresAtMs = statement->value(QStringLiteral("expires_at")).toLongLong();
		invite.maxUses = statement->value(QStringLiteral("max_uses")).toInt();
		invite.uses = statement->value(QStringLiteral("uses")).toInt();
		invite.revoked = statement->value(QStringLiteral("revoked")).toInt() != 0;
		invite.token = statement->value(QStringLiteral("token")).toString();
		invites->append(invite);
	}
	return true;
}

bool CollabStorage::revokeInvite(const QString& jti, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"UPDATE collab_invites SET revoked = 1 WHERE jti = :jti"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":jti"), jti);
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::consumeInvite(const QString& jti, const QString& subject,
	qint64 nowMs, QString* error) {
	errorText.clear();
	if (error) {
		error->clear();
	}
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	const bool wasInTransaction = db->inTransaction();
	if (!wasInTransaction && !db->beginTransaction()) {
		assignError(error, db->lastError());
		return false;
	}
	auto fail = [this, db, error, wasInTransaction](const QString& message) {
		if (!wasInTransaction) {
			db->rollback();
		}
		assignError(error, message);
		return false;
	};

	// Одно условное UPDATE сериализуется блокировкой записи SQLite: параллельные
	// попытки погасить последний слот не превысят max_uses.
	auto update = db->prepare(QStringLiteral(
		"UPDATE collab_invites SET uses = uses + 1"
		" WHERE jti = :jti AND revoked = 0 AND expires_at >= :now AND uses < max_uses"));
	if (!update) {
		return fail(db->lastError());
	}
	update->bindValues({
		{ QStringLiteral(":jti"), jti },
		{ QStringLiteral(":now"), nowMs },
	});
	if (!update->exec()) {
		return fail(db->lastError());
	}

	int changed = 0;
	auto changedReader = db->prepare(QStringLiteral("SELECT changes()"));
	if (changedReader && changedReader->execQuesry() && changedReader->next()) {
		changed = changedReader->value(0).toInt();
	}

	if (changed != 1) {
		QString reason = QStringLiteral("Приглашение не найдено.");
		auto reader = db->prepare(QStringLiteral(
			"SELECT uses, max_uses, revoked, expires_at"
			" FROM collab_invites WHERE jti = :jti"));
		if (reader) {
			reader->bindValue(QStringLiteral(":jti"), jti);
			if (reader->execQuesry() && reader->next()) {
				if (reader->value(QStringLiteral("revoked")).toInt() != 0) {
					reason = QStringLiteral("Приглашение отозвано.");
				}
				else if (nowMs > reader->value(QStringLiteral("expires_at")).toLongLong()) {
					reason = QStringLiteral("Срок приглашения истёк.");
				}
				else if (reader->value(QStringLiteral("uses")).toInt()
					>= reader->value(QStringLiteral("max_uses")).toInt()) {
					reason = QStringLiteral("Приглашение исчерпано.");
				}
			}
		}
		return fail(reason);
	}

	auto insertUse = db->prepare(QStringLiteral(
		"INSERT INTO collab_invite_uses (jti, subject, used_at)"
		" VALUES (:jti, :subject, :used_at)"));
	if (!insertUse) {
		return fail(db->lastError());
	}
	insertUse->bindValues({
		{ QStringLiteral(":jti"), jti },
		{ QStringLiteral(":subject"), subject },
		{ QStringLiteral(":used_at"), nowMs },
	});
	if (!insertUse->exec()) {
		return fail(db->lastError());
	}

	if (!wasInTransaction && !db->commit()) {
		return fail(db->lastError());
	}
	return true;
}

bool CollabStorage::loadInviteUses(const QString& serviceId,
	QVector<InviteUse>* uses, QString* error) const {
	errorText.clear();
	if (error) {
		error->clear();
	}
	if (!uses) {
		assignError(error, QStringLiteral("Не задан приёмник использований приглашений."));
		return false;
	}
	uses->clear();
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT u.jti AS jti, u.subject AS subject, u.used_at AS used_at"
		" FROM collab_invite_uses u"
		" INNER JOIN collab_invites i ON i.jti = u.jti"
		" WHERE (:service_id = '' OR i.service_id = :service_id)"
		" ORDER BY u.used_at ASC, u.id ASC"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->execQuesry()) {
		assignError(error, db->lastError());
		return false;
	}
	while (statement->next()) {
		InviteUse use;
		use.jti = statement->value(QStringLiteral("jti")).toString();
		use.subject = statement->value(QStringLiteral("subject")).toString();
		use.usedAtMs = statement->value(QStringLiteral("used_at")).toLongLong();
		uses->append(use);
	}
	return true;
}


bool CollabStorage::saveAuthorityVote(const AuthorityVoteRecord& vote,
	QString* error) {
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_authority_votes"
		" (service_id, max_seen_epoch, last_voted_epoch, voted_candidate,"
		" voted_term_nonce, updated_at)"
		" VALUES (:service_id, :max_seen, :last_voted, :candidate, :nonce, :updated_at)"
		" ON CONFLICT(service_id) DO UPDATE SET"
		" max_seen_epoch = excluded.max_seen_epoch,"
		" last_voted_epoch = excluded.last_voted_epoch,"
		" voted_candidate = excluded.voted_candidate,"
		" voted_term_nonce = excluded.voted_term_nonce,"
		" updated_at = excluded.updated_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":service_id"), vote.serviceId },
		{ QStringLiteral(":max_seen"), QVariant::fromValue<qint64>(static_cast<qint64>(vote.maxSeenEpoch)) },
		{ QStringLiteral(":last_voted"), QVariant::fromValue<qint64>(static_cast<qint64>(vote.lastVotedEpoch)) },
		{ QStringLiteral(":candidate"), vote.votedCandidatePeerId },
		{ QStringLiteral(":nonce"), vote.votedTermNonce },
		{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(
			QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadAuthorityVote(const QString& serviceId,
	AuthorityVoteRecord* vote, QString* error) const {
	auto* db = connection(error);
	if (!db || !vote) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT max_seen_epoch, last_voted_epoch, voted_candidate, voted_term_nonce"
		" FROM collab_authority_votes WHERE service_id = :service_id"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->execQuesry() || !statement->next()) {
		return false;
	}
	AuthorityVoteRecord loaded;
	loaded.serviceId = serviceId;
	loaded.maxSeenEpoch = static_cast<quint64>(
		qMax<qint64>(0, statement->value(QStringLiteral("max_seen_epoch")).toLongLong()));
	loaded.lastVotedEpoch = static_cast<quint64>(
		qMax<qint64>(0, statement->value(QStringLiteral("last_voted_epoch")).toLongLong()));
	loaded.votedCandidatePeerId = statement->value(QStringLiteral("voted_candidate")).toString();
	loaded.votedTermNonce = statement->value(QStringLiteral("voted_term_nonce")).toString();
	*vote = loaded;
	return true;
}

bool CollabStorage::saveStandbySnapshot(const StandbySnapshotRecord& snapshot,
	QString* error) {
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO collab_standby_snapshots"
		" (service_id, mode, epoch, revision, state_json, updated_at)"
		" VALUES (:service_id, :mode, :epoch, :revision, :state_json, :updated_at)"
		" ON CONFLICT(service_id) DO UPDATE SET"
		" mode = excluded.mode, epoch = excluded.epoch,"
		" revision = excluded.revision, state_json = excluded.state_json,"
		" updated_at = excluded.updated_at"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	const QByteArray json = QJsonDocument(snapshot.state).toJson(QJsonDocument::Compact);
	statement->bindValues({
		{ QStringLiteral(":service_id"), snapshot.serviceId },
		{ QStringLiteral(":mode"), snapshot.mode },
		{ QStringLiteral(":epoch"), QVariant::fromValue<qint64>(static_cast<qint64>(snapshot.epoch)) },
		{ QStringLiteral(":revision"), QVariant::fromValue<qint64>(static_cast<qint64>(snapshot.revision)) },
		{ QStringLiteral(":state_json"), QString::fromUtf8(json) },
		{ QStringLiteral(":updated_at"), QVariant::fromValue<qint64>(
			QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}

bool CollabStorage::loadStandbySnapshot(const QString& serviceId,
	StandbySnapshotRecord* snapshot, QString* error) const {
	auto* db = connection(error);
	if (!db || !snapshot) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"SELECT mode, epoch, revision, state_json FROM collab_standby_snapshots"
		" WHERE service_id = :service_id"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->execQuesry() || !statement->next()) {
		return false;
	}
	StandbySnapshotRecord loaded;
	loaded.serviceId = serviceId;
	loaded.mode = statement->value(QStringLiteral("mode")).toString();
	loaded.epoch = static_cast<quint64>(
		qMax<qint64>(0, statement->value(QStringLiteral("epoch")).toLongLong()));
	loaded.revision = static_cast<quint64>(
		qMax<qint64>(0, statement->value(QStringLiteral("revision")).toLongLong()));
	loaded.state = QJsonDocument::fromJson(
		statement->value(QStringLiteral("state_json")).toString().toUtf8()).object();
	*snapshot = loaded;
	return true;
}

bool CollabStorage::removeStandbySnapshot(const QString& serviceId,
	QString* error) {
	auto* db = connection(error);
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM collab_standby_snapshots WHERE service_id = :service_id"));
	if (!statement) {
		assignError(error, db->lastError());
		return false;
	}
	statement->bindValue(QStringLiteral(":service_id"), serviceId);
	if (!statement->exec()) {
		assignError(error, db->lastError());
		return false;
	}
	return true;
}
