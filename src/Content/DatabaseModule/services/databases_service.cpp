#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Base/crypto/security_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/Resources/db/sqlite/migration_manager.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Resources/db/sqlite/sqlite_wal_manager.h"
#include "Libs/Resources/resources.h"

#include <yaml-cpp/yaml.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QVariantMap>

#include <algorithm>
#include <map>
#include <utility>

namespace {
constexpr int kDefaultWalInterval = 60000;
constexpr int kDefaultWalMaxSizeMb = 20;
const QString kRegistryFileName = QStringLiteral("databases.yaml");

/// Имя базы используется и как имя файла, и в namespace контекста, поэтому
/// допускаются только латиница, цифры, подчёркивание и дефис.
bool validName(const QString& name) {
	static const QRegularExpression expression(QStringLiteral("^[a-z0-9_-]+$"));
	return expression.match(name).hasMatch();
}

QString normalizedName(const QString& name) {
	return name.trimmed().toLower();
}

bool unsupportedPathCharacter(const QString& path) {
	return path.contains(';') || path.contains('=');
}

/// Убрать журналы SQLite: после замены/удаления файла старые WAL/SHM
/// недопустимы, а оставшийся `-wal` без основного файла ломает открытие.
void removeSidecars(const QString& databasePath) {
	for (const auto& suffix : { QStringLiteral("-wal"), QStringLiteral("-shm"),
		QStringLiteral("-journal") }) {
		QFile::remove(databasePath + suffix);
	}
}

QString connectionKey(const QString& type, const QString& path) {
	return type + QChar(0x1f) + path;
}

void assignError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

int positiveSetting(const std::shared_ptr<CommandContext>& context, const QString& name,
	int fallback) {
	if (!context) {
		return fallback;
	}
	bool ok = false;
	const int value = context->variable(name, fallback).toInt(&ok);
	if (!ok || value <= 0) {
		qWarning() << "Invalid database setting" << name << "; using default" << fallback;
		return fallback;
	}
	return value;
}

bool loadMigrations(MigrationManager& manager, const std::shared_ptr<CommandContext>& context) {
	if (!context || !context->hasVariable("migrations")) {
		return true;
	}
	const auto migrationsValue = context->variable("migrations");
	if (migrationsValue.metaType().id() != QMetaType::QVariantList) {
		qCritical() << "Invalid migrations list in" << context->nameSpace();
		return false;
	}
	QSet<qint64> versions;
	for (const auto& value : migrationsValue.toList()) {
		if (value.metaType().id() != QMetaType::QVariantMap) {
			qCritical() << "Invalid migration in" << context->nameSpace();
			return false;
		}
		const auto migration = value.toMap();
		bool ok = false;
		const qint64 version = migration.value("version").toLongLong(&ok);
		const auto up = migration.value("up").toString();
		const auto down = migration.value("down").toString();
		auto description = migration.value("description").toString();
		if (description.isEmpty()) {
			description = QString::number(version);
		}
		if (!ok || version <= 0 || versions.contains(version) || up.trimmed().isEmpty()) {
			qCritical() << "Invalid or duplicate database migration" << version << "in"
				<< context->nameSpace();
			return false;
		}
		versions.insert(version);
		manager.addMigration(version, description,
			[up](SQLiteConnection& db) { return db.execute(up); },
			[down](SQLiteConnection& db) {
				return !down.trimmed().isEmpty() && db.execute(down);
			});
	}
	return true;
}
} // namespace

class DatabasesService::Private {
public:
	struct DatabaseEntry {
		QString type;
		QString path;
		std::unique_ptr<SQLiteConnection> connection;
		std::unique_ptr<SQLiteWalManager> walManager;
		std::unique_ptr<MigrationManager> migrator;
	};

	DatabasesService* q = nullptr;
	Resources* resources = nullptr;
	std::shared_ptr<CommandContext> globalContext;
	std::unique_ptr<SecureBuffer> encryptionKey;

	std::map<QString, DatabaseEntry> entries;
	std::map<QString, DatabaseTypeInfo> types;
	std::map<QString, DatabaseInfo> aliases;
	std::vector<DatabaseInfo> userDatabases;
	bool loaded = false;

	QString sharedRegistryFilePath() const {
		if (!resources) {
			return {};
		}

		const auto profile = resources->Directories.get(QStringLiteral("path.profile"));
		return profile ? profile->filePath(kRegistryFileName) : QString();
	}

	QString personalRegistryFilePath() const {
		if (!resources) {
			return {};
		}

		// У вошедшего пользователя реестр личных баз свой: <users>/<hash>/databases.yaml.
		if (const auto registry = resources->Directories.get(
				QStringLiteral("path.databases.registry"))) {
			return registry->absolutePath();
		}

		return sharedRegistryFilePath();
	}

	std::optional<QDir> databasesDirectory() const {
		if (!resources) {
			return std::nullopt;
		}

		return resources->Directories.get(QStringLiteral("path.databases"));
	}

	std::optional<QDir> sharedDatabasesDirectory() const {
		if (!resources) {
			return std::nullopt;
		}

		const auto shared = resources->Directories.get(QStringLiteral("path.databases.shared"));
		return shared ? shared : databasesDirectory();
	}

	std::shared_ptr<CommandContext> typeContext(const QString& type) const {
		if (!globalContext) {
			return nullptr;
		}

		auto context = globalContext->context(
			QStringLiteral(".database.types.%1").arg(type));
		if (!context) {
			// Совместимость с конфигурацией, собранной старым bootstrap:
			// контексты хранилищ назывались `.store.<имя>`.
			context = globalContext->context(QStringLiteral(".store.%1").arg(type));
		}

		return context;
	}

	/// Абсолютный путь к файлу базы. Пустой `path` — `data/<имя>.db`;
	/// относительный путь — от каталога `data` (общего для `shared`, иначе профиля).
	QString resolvePath(const QString& name, const QString& path, bool shared = false) const {
		const auto databases = shared ? sharedDatabasesDirectory() : databasesDirectory();
		if (!databases) {
			qCritical() << "Database directory is not configured";
			return {};
		}

		QString result;
		if (path.trimmed().isEmpty()) {
			if (name.isEmpty()) {
				return {};
			}

			// Явный путь из конфигурации (path.databases.<имя>.file) важнее
			// каталога: так accounts.db остаётся общим локальным реестром,
			// а приватные базы пользователя — в его каталоге.
			const auto explicitPath = resources
				? resources->Directories.get(
					QStringLiteral("path.databases.%1.file").arg(name))
				: std::nullopt;
			result = explicitPath
				? explicitPath->absolutePath()
				: databases->filePath(name + QStringLiteral(".db"));
		}
		else if (QDir::isRelativePath(path)) {
			result = databases->filePath(path);
			// Относительный путь не должен выходить за каталог данных.
			const auto relative = QDir::cleanPath(QDir(databases->absolutePath())
				.relativeFilePath(QFileInfo(result).absoluteFilePath()));
			if (relative == QStringLiteral("..")
				|| relative.startsWith(QStringLiteral("../"))
				|| QDir::isAbsolutePath(relative)) {
				qCritical() << "Database path escapes the data directory:" << path;
				return {};
			}
		}
		else {
			result = path;
		}

		result = QFileInfo(result).absoluteFilePath();
		if (unsupportedPathCharacter(result)) {
			qCritical() << "Unsupported character in database path:" << result;
			return {};
		}

		return result;
	}

	void updateFileInfo(DatabaseInfo& info) const {
		const QFileInfo file(info.resolvedPath);
		info.fileExists = file.exists() && file.isFile();
		info.fileSize = info.fileExists ? file.size() : 0;
	}

	DatabaseInfo makeInfo(const QString& name, const QString& type, const QString& path,
		bool system, bool isDefault, bool shared = false,
		std::optional<bool> encrypted = std::nullopt) const {
		DatabaseInfo info;
		info.name = name;
		info.type = type;
		info.path = path;
		info.system = system;
		info.isDefault = isDefault;
		info.shared = shared;
		const auto typeIt = types.find(type);
		const bool typeEncrypted = typeIt != types.end() && typeIt->second.encrypted;
		info.encrypted = shared ? false : encrypted.value_or(typeEncrypted);
		info.resolvedPath = resolvePath(name, path, shared);
		updateFileInfo(info);
		return info;
	}

	void loadTypes() {
		types.clear();

		if (!globalContext) {
			return;
		}

		auto typesContext = globalContext->context(QStringLiteral(".database.types"));
		if (!typesContext) {
			return;
		}

		for (const auto& context : typesContext->childContexts()) {
			if (!context) {
				continue;
			}

			DatabaseTypeInfo info;
			info.name = context->name();
			info.description = context->variable(QStringLiteral("description")).toString();
			info.encrypted = context->variable(QStringLiteral("encrypted"), false).toBool();
			info.walCheckInterval = positiveSetting(context, QStringLiteral("wal.checkInterval"),
				kDefaultWalInterval);
			info.walMaxSizeMb = positiveSetting(context, QStringLiteral("wal.maxSizeMb"),
				kDefaultWalMaxSizeMb);
			types[info.name] = std::move(info);
		}
	}

	bool saveRegistryFile(const QString& path, bool shared, bool singleFile) const {
		if (path.isEmpty()) {
			return false;
		}

		YAML::Emitter emitter;
		emitter.SetIndent(2);
		emitter << YAML::BeginMap;
		emitter << YAML::Key << "databases" << YAML::Value << YAML::BeginSeq;
		for (const auto& info : userDatabases) {
			if (!singleFile && info.shared != shared) {
				continue;
			}
			emitter << YAML::BeginMap;
			emitter << YAML::Key << "name" << YAML::Value << info.name.toStdString();
			emitter << YAML::Key << "type" << YAML::Value << info.type.toStdString();
			if (!info.path.trimmed().isEmpty()) {
				emitter << YAML::Key << "path" << YAML::Value << info.path.toStdString();
			}
			emitter << YAML::Key << "encrypted" << YAML::Value << info.encrypted;
			emitter << YAML::EndMap;
		}
		emitter << YAML::EndSeq;
		emitter << YAML::EndMap;

		if (!emitter.good()) {
			qCritical() << "Cannot serialize database registry:" << emitter.GetLastError().c_str();
			return false;
		}

		if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
			qCritical() << "Cannot create profile directory for database registry:"
				<< QFileInfo(path).absolutePath();
			return false;
		}

		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
			qCritical() << "Cannot write database registry:" << path;
			return false;
		}

		const auto header = QStringLiteral(
			"# Базы данных, созданные пользователем.\n"
			"# Типы баз описаны в database_types/<тип>.yaml; путь может быть\n"
			"# абсолютным или относительным (от каталога data общего или личного реестра).\n");
		file.write(header.toUtf8());
		file.write(QByteArray(emitter.c_str(), static_cast<int>(emitter.size())));
		file.write("\n");
		if (!file.commit()) {
			qCritical() << "Cannot save database registry:" << path;
			return false;
		}

		return true;
	}

	bool saveRegistry() const {
		const auto sharedPath = sharedRegistryFilePath();
		const auto personalPath = personalRegistryFilePath();
		if (sharedPath.isEmpty() && personalPath.isEmpty()) {
			qCritical() << "Profile directory is not configured; database registry is not saved";
			return false;
		}

		if (!personalPath.isEmpty() && personalPath != sharedPath) {
			const bool sharedOk = sharedPath.isEmpty() || saveRegistryFile(sharedPath, true, false);
			const bool personalOk = saveRegistryFile(personalPath, false, false);
			return sharedOk && personalOk;
		}

		// Отдельного личного реестра нет: все записи лежат в одном файле.
		return saveRegistryFile(personalPath, false, true);
	}

	void loadRegistry(const QString& path, bool shared) {
		if (path.isEmpty() || !QFile::exists(path)) {
			return;
		}

		QFile file(path);
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
			qWarning() << "Cannot open database registry:" << path;
			return;
		}

		const auto contents = file.readAll();
		file.close();
		if (file.error() != QFileDevice::NoError) {
			qWarning() << "Cannot read database registry:" << path;
			return;
		}

		if (contents.trimmed().isEmpty()) {
			return;
		}

		YAML::Node root;
		try {
			root = YAML::Load(contents.toStdString());
		}
		catch (const YAML::Exception& error) {
			qWarning() << "Invalid YAML in database registry" << path << ":" << error.what();
			return;
		}

		if (!root.IsMap() || !root["databases"]) {
			return;
		}

		const auto items = root["databases"];
		if (!items.IsSequence()) {
			qWarning() << "Database registry must contain a databases sequence:" << path;
			return;
		}

		for (const auto& item : items) {
			if (!item.IsMap() || !item["name"] || !item["type"]) {
				qWarning() << "Database registry entry requires name and type:" << path;
				continue;
			}

			const auto name = normalizedName(
				QString::fromStdString(item["name"].as<std::string>()));
			const auto type = normalizedName(
				QString::fromStdString(item["type"].as<std::string>()));
			const auto databasePath = item["path"]
				? QString::fromStdString(item["path"].as<std::string>())
				: QString();
			if (!validName(name) || !validName(type)) {
				qWarning() << "Invalid database registry entry:" << name << type;
				continue;
			}
			const auto typeIt = types.find(type);
			if (typeIt == types.end()) {
				qWarning() << "Database registry entry refers to unknown type:" << name << type;
				continue;
			}
			if (aliases.find(name) != aliases.end()) {
				qWarning() << "Duplicate database registry entry:" << name;
				continue;
			}

			bool encrypted = shared ? false : typeIt->second.encrypted;
			if (!shared && item["encrypted"]) {
				try {
					encrypted = item["encrypted"].as<bool>();
				}
				catch (const YAML::Exception&) {
					qWarning() << "Invalid encrypted flag in database registry:" << name;
					continue;
				}
			}

			auto info = makeInfo(name, type, databasePath, false, false, shared, encrypted);
			if (info.resolvedPath.isEmpty()) {
				continue;
			}
			userDatabases.push_back(info);
			aliases[name] = std::move(info);
		}
	}

	void ensureLoaded() {
		if (loaded) {
			return;
		}
		loaded = true;

		loadTypes();

		// База по умолчанию для каждого объявленного типа: имя совпадает с
		// типом, файл — data/<тип>.db (или явный путь из Directories).
		// Она есть всегда и не удаляется.
		for (const auto& [type, typeInfo] : types) {
			Q_UNUSED(typeInfo);
			const bool sharedDefault = type == QLatin1String("system_router")
				|| type == QLatin1String("stickers");
			auto info = makeInfo(type, type, QString(), true, true, sharedDefault);
			aliases[type] = std::move(info);
		}

		userDatabases.clear();
		const auto sharedPath = sharedRegistryFilePath();
		const auto personalPath = personalRegistryFilePath();
		if (!personalPath.isEmpty() && personalPath != sharedPath) {
			loadRegistry(sharedPath, true);
			loadRegistry(personalPath, false);
		}
		else {
			loadRegistry(personalPath, false);
		}
	}

	SQLiteConnection* openConnection(const QString& type, const QString& absolutePath,
		bool encrypted) {
		if (types.find(type) == types.end()) {
			qCritical() << "Unknown database type:" << type;
			return nullptr;
		}

		const auto context = typeContext(type);
		// Проверка профиля стоит до поиска открытого соединения: смена
		// профиля не должна оставлять доступ к ранее открытой зашифрованной
		// базе.
		if (encrypted && resources && !resources->allowsEncryptedStores()) {
			qCritical() << "Encrypted database is not available for the current profile:" << type;
			return nullptr;
		}

		const auto key = connectionKey(type, absolutePath);
		if (const auto existing = entries.find(key); existing != entries.end()) {
			return existing->second.connection.get();
		}

		if (!QDir().mkpath(QFileInfo(absolutePath).absolutePath())) {
			qCritical() << "Failed to create database directory:" << absolutePath;
			return nullptr;
		}

		if (encrypted && (!encryptionKey || encryptionKey->isEmpty())) {
			qCritical() << "Encryption key is required for database type:" << type;
			return nullptr;
		}

		DatabaseEntry entry;
		entry.type = type;
		entry.path = absolutePath;
		entry.migrator = std::make_unique<MigrationManager>();
		if (!loadMigrations(*entry.migrator, context)) {
			return nullptr;
		}
		entry.connection = std::make_unique<SQLiteConnection>();
		QString connectionString = QStringLiteral("file=%1;").arg(absolutePath);
		if (encrypted) {
			connectionString += QStringLiteral("token=%1;")
				.arg(QString::fromLatin1(encryptionKey->toHex()));
		}
		if (!entry.connection->open(connectionString)) {
			qCritical() << "Failed to open database:" << absolutePath;
			return nullptr;
		}
		if (!entry.migrator->migrate(*entry.connection)) {
			qCritical() << "Database migration error:" << absolutePath;
			return nullptr;
		}

		entry.walManager = std::make_unique<SQLiteWalManager>(entry.connection.get());
		entry.walManager->startAutoCheckpoint(
			positiveSetting(context, QStringLiteral("wal.checkInterval"), kDefaultWalInterval),
			positiveSetting(context, QStringLiteral("wal.maxSizeMb"), kDefaultWalMaxSizeMb));
		auto inserted = entries.emplace(key, std::move(entry));
		auto* connection = inserted.first->second.connection.get();
		emit q->openDatabasesChanged();
		return connection;
	}

	bool closeConnection(const QString& type, const QString& absolutePath) {
		const auto entry = entries.find(connectionKey(type, absolutePath));
		if (entry == entries.end()) {
			return false;
		}

		if (entry->second.walManager) {
			entry->second.walManager->stopAutoCheckpoint();
			entry->second.walManager->checkpoint(SQLiteWalManager::TRUNCATE);
		}
		if (entry->second.connection) {
			entry->second.connection->execute("PRAGMA optimize");
		}
		// WAL-менеджер уничтожается раньше соединения (порядок полей).
		entries.erase(entry);
		emit q->openDatabasesChanged();
		return true;
	}

	std::optional<DatabaseInfo> alias(const QString& name) const {
		const auto normalized = normalizedName(name);
		const auto it = aliases.find(normalized);
		if (it == aliases.end()) {
			return std::nullopt;
		}

		return it->second;
	}

	bool ensurePathFree(const QString& name, const QString& resolvedPath,
		QString* error) const {
		for (const auto& [aliasName, info] : aliases) {
			if (aliasName == name) {
				continue;
			}
			const auto otherPath = resolvePath(info.name, info.path, info.shared);
			if (otherPath.isEmpty()) {
				continue;
			}
			if (otherPath.compare(resolvedPath, Qt::CaseInsensitive) == 0) {
				assignError(error, DatabasesService::tr(
					"Путь уже используется базой «%1»").arg(info.name));
				return false;
			}
		}
		return true;
	}
};

DatabasesService::DatabasesService(Resources* resources,
	std::shared_ptr<CommandContext> globalContext, QObject* parent)
	: QObject(parent), d(std::make_unique<Private>()) {
	d->q = this;
	d->resources = resources;
	d->globalContext = std::move(globalContext);
	if (QCoreApplication::instance()) {
		connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
			this, &DatabasesService::onApplicationShutdown);
	}
}

DatabasesService::~DatabasesService() {
	shutdown(false);
}

void DatabasesService::onApplicationShutdown() {
	shutdown(false);
}

void DatabasesService::reloadAliases() {
	reloadDatabases();
}

void DatabasesService::reloadDatabases() {
	shutdown();
	d->types.clear();
	d->aliases.clear();
	d->userDatabases.clear();
	d->loaded = false;
	d->ensureLoaded();
	emit databasesChanged();
}

QStringList DatabasesService::databaseTypes() const {
	d->ensureLoaded();

	QStringList result;
	result.reserve(static_cast<qsizetype>(d->types.size()));
	for (const auto& [name, type] : d->types) {
		Q_UNUSED(type);
		result.append(name);
	}
	return result;
}

std::optional<DatabaseTypeInfo> DatabasesService::databaseType(const QString& type) const {
	d->ensureLoaded();

	const auto it = d->types.find(normalizedName(type));
	if (it == d->types.end()) {
		return std::nullopt;
	}
	return it->second;
}

QList<DatabaseInfo> DatabasesService::databases() const {
	d->ensureLoaded();

	QList<DatabaseInfo> result;
	result.reserve(static_cast<qsizetype>(d->aliases.size()));
	for (const auto& [name, cached] : d->aliases) {
		Q_UNUSED(name);
		auto info = cached;
		// Каталоги профиля могут смениться (вход/выход пользователя):
		// путь пересчитывается от текущих каталогов данных.
		info.resolvedPath = d->resolvePath(info.name, info.path, info.shared);
		d->updateFileInfo(info);
		result.append(info);
	}

	std::sort(result.begin(), result.end(), [](const DatabaseInfo& left,
		const DatabaseInfo& right) {
		if (left.isDefault != right.isDefault) {
			return left.isDefault;
		}
		return left.name < right.name;
	});
	return result;
}

QList<DatabaseInfo> DatabasesService::databases(const QString& type) const {
	const auto normalized = normalizedName(type);
	QList<DatabaseInfo> result;
	for (const auto& info : databases()) {
		if (info.type == normalized) {
			result.append(info);
		}
	}
	return result;
}

std::optional<DatabaseInfo> DatabasesService::database(const QString& name) const {
	d->ensureLoaded();

	auto info = d->alias(name);
	if (info) {
		info->resolvedPath = d->resolvePath(info->name, info->path, info->shared);
		d->updateFileInfo(*info);
	}
	return info;
}

QList<OpenDatabaseInfo> DatabasesService::openDatabases() const {
	d->ensureLoaded();

	QList<OpenDatabaseInfo> result;
	result.reserve(static_cast<qsizetype>(d->entries.size()));
	for (const auto& [key, entry] : d->entries) {
		OpenDatabaseInfo info;
		info.key = key;
		info.type = entry.type;
		info.path = entry.path;
		for (const auto& [aliasName, cached] : d->aliases) {
			Q_UNUSED(aliasName);
			if (cached.type != entry.type) {
				continue;
			}
			const auto resolved = d->resolvePath(cached.name, cached.path, cached.shared);
			if (resolved.compare(entry.path, Qt::CaseInsensitive) == 0) {
				info.name = cached.name;
				break;
			}
		}
		result.append(info);
	}
	return result;
}

SQLiteConnection* DatabasesService::openedConnection(const QString& key) const {
	const auto it = d->entries.find(key);
	if (it == d->entries.end()) {
		return nullptr;
	}

	return it->second.connection.get();
}

SQLiteConnection* DatabasesService::connection(const QString& name) {
	d->ensureLoaded();

	const auto info = database(name);
	if (!info) {
		qCritical() << "Invalid database alias:" << name;
		return nullptr;
	}
	if (info->resolvedPath.isEmpty()) {
		qCritical() << "Database path is not configured:" << name;
		return nullptr;
	}

	return d->openConnection(info->type, info->resolvedPath, info->encrypted);
}

SQLiteConnection* DatabasesService::connection(const QString& type, const QString& path) {
	d->ensureLoaded();

	const auto normalizedType = normalizedName(type);
	const auto typeIt = d->types.find(normalizedType);
	if (typeIt == d->types.end()) {
		qCritical() << "Unknown database type:" << type;
		return nullptr;
	}

	const auto resolved = d->resolvePath(QString(), path, false);
	if (resolved.isEmpty()) {
		qCritical() << "Database path is not configured:" << path;
		return nullptr;
	}

	return d->openConnection(normalizedType, resolved, typeIt->second.encrypted);
}

QString DatabasesService::databasePath(const QString& name) const {
	const auto info = database(name);
	return info ? info->resolvedPath : QString();
}

bool DatabasesService::closeDatabase(const QString& name) {
	const auto info = database(name);
	if (!info) {
		return false;
	}

	return d->closeConnection(info->type, info->resolvedPath);
}

bool DatabasesService::closeDatabase(const QString& type, const QString& path) {
	const auto resolved = d->resolvePath(QString(), path, false);
	if (resolved.isEmpty()) {
		return false;
	}

	return d->closeConnection(normalizedName(type), resolved);
}

bool DatabasesService::verifyDatabaseFileOfType(const QString& type, const QString& path,
	QString* error, std::optional<bool> encrypted) const {
	const auto fail = [error](const QString& message) {
		assignError(error, message);
		return false;
	};
	assignError(error, QString());

	d->ensureLoaded();

	const auto normalizedType = normalizedName(type);
	const auto typeIt = d->types.find(normalizedType);
	if (typeIt == d->types.end()) {
		return fail(tr("Неизвестный тип базы данных «%1»").arg(type));
	}

	const QFileInfo file(path);
	if (!file.exists() || !file.isFile() || file.size() <= 0) {
		return fail(tr("Файл не найден или пуст"));
	}

	const bool useEncryption = encrypted.value_or(typeIt->second.encrypted);
	if (useEncryption && d->resources && !d->resources->allowsEncryptedStores()) {
		return fail(tr("Зашифрованная база недоступна для текущего профиля"));
	}
	QString connectionString = QStringLiteral("file=%1;").arg(file.absoluteFilePath());
	if (useEncryption) {
		if (!d->encryptionKey || d->encryptionKey->isEmpty()) {
			return fail(tr("Ключ шифрования не установлен"));
		}
		connectionString += QStringLiteral("token=%1;")
			.arg(QString::fromLatin1(d->encryptionKey->toHex()));
	}

	// Проверка идёт на отдельном соединении: рабочее не открывается и не меняется.
	SQLiteConnection probe;
	if (!probe.open(connectionString)) {
		return fail(tr("Файл не открывается как база данных"));
	}

	// Неверный ключ SQLCipher обнаруживается только при чтении страниц,
	// поэтому недостаточно успешного open().
	const auto reader = probe.executeQuery(QStringLiteral("PRAGMA integrity_check"));
	if (!reader || !reader->next()) {
		return fail(tr("Не удалось выполнить проверку целостности"));
	}

	const auto result = reader->value(0).toString();
	if (result.compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0) {
		return fail(tr("Проверка целостности: %1").arg(result));
	}

	return true;
}

bool DatabasesService::verifyDatabaseFile(const QString& name, const QString& path,
	QString* error) const {
	d->ensureLoaded();

	const auto info = database(name);
	if (!info) {
		assignError(error, tr("База «%1» не зарегистрирована").arg(name));
		return false;
	}

	return verifyDatabaseFileOfType(info->type, path, error, info->encrypted);
}

Resources* DatabasesService::resources() const {
	return d->resources;
}

bool DatabasesService::createDatabase(const QString& name, const QString& type,
	const QString& path, QString* error, std::optional<bool> encrypted, bool shared) {
	assignError(error, QString());
	d->ensureLoaded();

	const auto normalized = normalizedName(name);
	const auto normalizedType = normalizedName(type);
	if (!validName(normalized)) {
		assignError(error, tr("Недопустимое имя базы данных «%1»").arg(name));
		return false;
	}
	const auto typeIt = d->types.find(normalizedType);
	if (typeIt == d->types.end()) {
		assignError(error, tr("Неизвестный тип базы данных «%1»").arg(type));
		return false;
	}
	if (d->aliases.find(normalized) != d->aliases.end()) {
		assignError(error, tr("База «%1» уже существует").arg(normalized));
		return false;
	}

	const bool useEncryption = shared ? false : encrypted.value_or(typeIt->second.encrypted);
	if (useEncryption && (!d->resources || !d->resources->allowsEncryptedStores())) {
		assignError(error, tr("Личная зашифрованная база доступна только после входа пользователя"));
		return false;
	}

	auto info = d->makeInfo(normalized, normalizedType, path.trimmed(), false, false,
		shared, useEncryption);
	if (info.resolvedPath.isEmpty()) {
		assignError(error, tr("Не удалось определить путь к файлу базы"));
		return false;
	}
	if (!d->ensurePathFree(normalized, info.resolvedPath, error)) {
		return false;
	}

	const bool fileExisted = QFileInfo(info.resolvedPath).exists();
	if (!fileExisted) {
		removeSidecars(info.resolvedPath);
	}

	// Создание файла и применение миграций: база сразу пригодна к работе.
	if (!d->openConnection(info.type, info.resolvedPath, info.encrypted)) {
		if (!fileExisted) {
			QFile::remove(info.resolvedPath);
			removeSidecars(info.resolvedPath);
		}
		assignError(error, tr("Не удалось создать базу «%1»: проверьте тип, ключ "
			"шифрования и миграции").arg(normalized));
		return false;
	}
	d->closeConnection(info.type, info.resolvedPath);

	const auto previousUserDatabases = d->userDatabases;
	const auto previousAliases = d->aliases;
	d->userDatabases.push_back(info);
	d->aliases[normalized] = info;
	if (!d->saveRegistry()) {
		d->userDatabases = previousUserDatabases;
		d->aliases = previousAliases;
		if (!fileExisted) {
			QFile::remove(info.resolvedPath);
			removeSidecars(info.resolvedPath);
		}
		assignError(error, tr("Не удалось сохранить реестр баз данных"));
		return false;
	}

	emit databasesChanged();
	return true;
}

bool DatabasesService::copyDatabase(const QString& source, const QString& name,
	const QString& path, QString* error, std::optional<bool> encrypted, bool shared) {
	assignError(error, QString());
	d->ensureLoaded();

	const auto sourceInfo = database(source);
	if (!sourceInfo) {
		assignError(error, tr("База «%1» не зарегистрирована").arg(source));
		return false;
	}
	const auto typeIt = d->types.find(sourceInfo->type);
	if (typeIt == d->types.end()) {
		assignError(error, tr("Неизвестный тип базы данных «%1»").arg(sourceInfo->type));
		return false;
	}

	const auto normalized = normalizedName(name);
	if (!validName(normalized)) {
		assignError(error, tr("Недопустимое имя базы данных «%1»").arg(name));
		return false;
	}
	if (d->aliases.find(normalized) != d->aliases.end()) {
		assignError(error, tr("База «%1» уже существует").arg(normalized));
		return false;
	}

	const bool useEncryption = shared ? false
		: encrypted.value_or(typeIt->second.encrypted);
	if (useEncryption && (!d->resources || !d->resources->allowsEncryptedStores())) {
		assignError(error, tr("Личная зашифрованная база доступна только после входа пользователя"));
		return false;
	}

	auto info = d->makeInfo(normalized, sourceInfo->type, path.trimmed(), false, false,
		shared, useEncryption);
	if (info.resolvedPath.isEmpty()) {
		assignError(error, tr("Не удалось определить путь к файлу базы"));
		return false;
	}
	if (info.resolvedPath.compare(sourceInfo->resolvedPath, Qt::CaseInsensitive) == 0) {
		assignError(error, tr("Путь копии совпадает с путём исходной базы"));
		return false;
	}
	if (!d->ensurePathFree(normalized, info.resolvedPath, error)) {
		return false;
	}
	if (QFileInfo::exists(info.resolvedPath)) {
		assignError(error, tr("Файл уже существует: %1").arg(info.resolvedPath));
		return false;
	}

	// Исходная база открывается: миграции применены, WAL свёрнут — копия
	// файла соответствует последнему коммиту.
	auto* sourceConnection = connection(sourceInfo->name);
	if (!sourceConnection) {
		assignError(error, tr("Не удалось открыть исходную базу «%1»").arg(sourceInfo->name));
		return false;
	}
	auto reader = sourceConnection->executeQuery(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
	const bool checkpointed = reader && reader->next() && reader->value(0).toInt() == 0;
	reader.reset();
	if (!checkpointed) {
		assignError(error, tr("Не удалось завершить WAL-сессию базы «%1»")
			.arg(sourceInfo->name));
		return false;
	}

	if (!QDir().mkpath(QFileInfo(info.resolvedPath).absolutePath())) {
		assignError(error, tr("Не удалось создать каталог для базы «%1»").arg(normalized));
		return false;
	}
	removeSidecars(info.resolvedPath);
	bool copied = false;
	if (sourceInfo->encrypted == info.encrypted) {
		copied = QFile::copy(sourceInfo->resolvedPath, info.resolvedPath);
	}
	else {
		// Разный формат шифрования: переносим схему и данные через SQLCipher,
		// а не побайтовой копией файла.
		const QString escapedPath = QString(info.resolvedPath)
			.replace(QStringLiteral("'"), QStringLiteral("''"));
		const QString keyClause = info.encrypted
			? QStringLiteral(" KEY \"x'%1'\"")
				.arg(QString::fromLatin1(d->encryptionKey ? d->encryptionKey->toHex() : QByteArray()))
			: QStringLiteral(" KEY ''");
		const bool attached = sourceConnection->execute(QStringLiteral(
			"ATTACH DATABASE '%1' AS copy_target%2").arg(escapedPath, keyClause));
		const bool exported = attached && sourceConnection->execute(
			QStringLiteral("SELECT sqlcipher_export('copy_target')"));
		if (attached) {
			sourceConnection->execute(QStringLiteral("DETACH DATABASE copy_target"));
		}
		copied = exported;
	}
	if (!copied) {
		QFile::remove(info.resolvedPath);
		removeSidecars(info.resolvedPath);
		assignError(error, tr("Не удалось скопировать файл базы «%1»")
			.arg(sourceInfo->name));
		return false;
	}

	// Проверяем копию до записи в реестр: повреждённая копия не должна
	// появиться в списке баз.
	if (!d->openConnection(info.type, info.resolvedPath, info.encrypted)) {
		QFile::remove(info.resolvedPath);
		removeSidecars(info.resolvedPath);
		assignError(error, tr("Скопированная база не открывается: проверьте ключ "
			"шифрования и миграции"));
		return false;
	}
	d->closeConnection(info.type, info.resolvedPath);

	const auto previousUserDatabases = d->userDatabases;
	const auto previousAliases = d->aliases;
	d->userDatabases.push_back(info);
	d->aliases[normalized] = info;
	if (!d->saveRegistry()) {
		d->userDatabases = previousUserDatabases;
		d->aliases = previousAliases;
		QFile::remove(info.resolvedPath);
		removeSidecars(info.resolvedPath);
		assignError(error, tr("Не удалось сохранить реестр баз данных"));
		return false;
	}

	emit databasesChanged();
	return true;
}

bool DatabasesService::removeDatabase(const QString& name, bool removeFile, QString* error) {
	assignError(error, QString());
	d->ensureLoaded();

	const auto normalized = normalizedName(name);
	const auto it = d->aliases.find(normalized);
	if (it == d->aliases.end()) {
		assignError(error, tr("База «%1» не найдена").arg(name));
		return false;
	}
	if (it->second.system || it->second.isDefault) {
		assignError(error, tr("База по умолчанию «%1» не может быть удалена").arg(normalized));
		return false;
	}

	auto info = it->second;
	info.resolvedPath = d->resolvePath(info.name, info.path, info.shared);
	d->closeConnection(info.type, info.resolvedPath);
	d->aliases.erase(it);
	for (auto userIt = d->userDatabases.begin(); userIt != d->userDatabases.end(); ++userIt) {
		if (userIt->name == normalized) {
			d->userDatabases.erase(userIt);
			break;
		}
	}

	if (!d->saveRegistry()) {
		d->aliases[normalized] = info;
		d->userDatabases.push_back(info);
		assignError(error, tr("Не удалось сохранить реестр баз данных"));
		return false;
	}

	emit databasesChanged();

	if (!removeFile) {
		return true;
	}

	bool usedByOtherAlias = false;
	for (const auto& [aliasName, other] : d->aliases) {
		Q_UNUSED(aliasName);
		if (d->resolvePath(other.name, other.path, other.shared)
			.compare(info.resolvedPath, Qt::CaseInsensitive) == 0) {
			usedByOtherAlias = true;
			break;
		}
	}
	if (usedByOtherAlias) {
		return true;
	}

	if (QFile::exists(info.resolvedPath)) {
		if (!QFile::remove(info.resolvedPath)) {
			assignError(error, tr("База удалена из списка, но файл не удалось удалить: %1")
				.arg(info.resolvedPath));
			return false;
		}
	}
	removeSidecars(info.resolvedPath);

	return true;
}
void DatabasesService::shutdown(bool notify) {
	const bool hadEntries = !d->entries.empty();
	for (auto& [key, entry] : d->entries) {
		Q_UNUSED(key);
		if (entry.walManager) {
			entry.walManager->stopAutoCheckpoint();
			entry.walManager->checkpoint(SQLiteWalManager::TRUNCATE);
		}
		if (entry.connection) {
			entry.connection->execute("PRAGMA optimize");
		}
	}
	// WAL-менеджер должен уничтожаться раньше соединения.
	d->entries.clear();
	if (hadEntries && notify) {
		emit openDatabasesChanged();
	}
}

void DatabasesService::setEncryptionKey(const QByteArray& data) {
	if (data.isEmpty()) {
		return;
	}
	// Открытые соединения не должны продолжать работать со старым ключом.
	shutdown();
	if (!d->encryptionKey || d->encryptionKey->size() != static_cast<size_t>(data.size())) {
		d->encryptionKey = std::make_unique<SecureBuffer>(data.size());
	}
	d->encryptionKey->setData(data);
}

void DatabasesService::cleadEncryptionKey() {
	shutdown();
	if (d->encryptionKey) {
		d->encryptionKey->clear();
	}
}

QByteArray DatabasesService::encryptionKeyHex() const {
	return d->encryptionKey ? QByteArray(d->encryptionKey->toHex()) : QByteArray();
}
