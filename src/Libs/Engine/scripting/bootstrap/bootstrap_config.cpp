#include "Libs/Engine/scripting/bootstrap/bootstrap_config.h"
#include <yaml-cpp/yaml.h>
#include <QFile>
#include <QDir>
#include <QDebug>
#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace BootstrapConfig {

void loadTheme(const YAML::Node& root, Appearance& appearance) {
	if (root["theme"]) {
		appearance.themeName = QString::fromStdString(root["theme"].as<std::string>());
	}
	else {
		appearance.themeName = "dark";
	}
}

void loadApplication(const YAML::Node& root, Appearance& appearance) {
	if (!root["application"]) {
		throw std::runtime_error("Need Bootstrap parameter: appearance.application");
	}

	const auto& app = root["application"];
	if (!app["name"]) {
		throw std::runtime_error("Need Bootstrap parameter: appearance.application.name");
	}

	if (!app["viewport"] || !app["viewport"]["xtype"]) {
		throw std::runtime_error("Need Bootstrap parameter: appearance.application.viewport.xtype");
	}

	appearance.application.name = QString::fromStdString(app["name"].as<std::string>());
	appearance.application.viewport = QString::fromStdString(app["viewport"]["xtype"].as<std::string>());
}

QString readMigrationFile(const QDir& configDir, const QString& path) {
	QFile file(configDir.filePath(path));
	if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
		throw std::runtime_error("Cannot open migration file: " + file.fileName().toStdString());
	}
	const auto contents = file.readAll();
	if (file.error() != QFileDevice::NoError) {
		throw std::runtime_error("Cannot read migration file: " + file.fileName().toStdString());
	}
	return QString::fromUtf8(contents);
}

void loadMigrations(const YAML::Node& node, const QDir& configDir, DatabaseType& databaseType) {
	if (!node) {
		return;
	}
	if (!node.IsSequence()) {
		throw std::runtime_error("Bootstrap migrations must be a sequence");
	}

	QSet<qint64> versions;
	for (const auto& entry : node) {
		if (!entry.IsMap() || !entry["version"] || !entry["up"] || !entry["down"]) {
			throw std::runtime_error("Migration requires version, up and down");
		}
		const auto versionText = QString::fromStdString(entry["version"].as<std::string>());
		static const QRegularExpression versionPattern("^[0-9]{14}$");
		if (!versionPattern.match(versionText).hasMatch() ||
			!QDate::fromString(versionText.left(8), "yyyyMMdd").isValid() ||
			!QTime::fromString(versionText.mid(8), "HHmmss").isValid()) {
			throw std::runtime_error("Migration version must be a valid YYYYMMDDhhmmss timestamp");
		}
		Migration migration;
		migration.version = versionText.toLongLong();
		if (versions.contains(migration.version)) {
			throw std::runtime_error("Duplicate migration version: " + versionText.toStdString());
		}
		versions.insert(migration.version);
		migration.description = entry["description"]
			? QString::fromStdString(entry["description"].as<std::string>()) : QString();
		const auto upPath = QString::fromStdString(entry["up"].as<std::string>());
		const auto downPath = QString::fromStdString(entry["down"].as<std::string>());
		const QRegularExpression upPattern("^" + versionText + "-up(?:-.+)?\\.sql$");
		if (!upPattern.match(QFileInfo(upPath).fileName()).hasMatch() ||
			QFileInfo(downPath).fileName() != versionText + "-down.sql") {
			throw std::runtime_error("Migration filenames must match the version and direction: " + versionText.toStdString());
		}
		migration.up = readMigrationFile(configDir, upPath);
		migration.down = readMigrationFile(configDir, downPath);
		databaseType.migrations.push_back(std::move(migration));
	}
	databaseType.migrations.sort([](const Migration& a, const Migration& b) { return a.version < b.version; });
}

// Описание типа базы лежит в database_types/<name>.yaml. Старые рабочие
// копии конфигурации хранят тот же файл в stores/<name>.yaml: читаем его как
// запасной вариант, чтобы обновление приложения не требовало ручного переноса.
QString databaseTypeConfigPath(const QString& name, const QDir& configDir) {
	const auto newPath = configDir.filePath(QStringLiteral("database_types/%1.yaml").arg(name));
	if (QFile::exists(newPath)) {
		return newPath;
	}

	return configDir.filePath(QStringLiteral("stores/%1.yaml").arg(name));
}

DatabaseType loadDatabaseType(const QString& name, const QDir& configDir) {
	const auto storePath = databaseTypeConfigPath(name, configDir);
	QFile file(storePath);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		throw std::runtime_error("Cannot open database type config: " + storePath.toStdString());
	}
	const auto contents = file.readAll();
	if (file.error() != QFileDevice::NoError) {
		throw std::runtime_error("Cannot read database type config: " + storePath.toStdString());
	}

	YAML::Node body;
	try {
		body = YAML::Load(contents.toStdString());
	}
	catch (const YAML::Exception& error) {
		throw std::runtime_error("Invalid YAML in database type config " + storePath.toStdString()
			+ ": " + error.what());
	}

	DatabaseType databaseType;
	databaseType.name = name;
	// Пустой файл (или только комментарии) — тип со значениями по умолчанию.
	if (body.IsNull()) {
		return databaseType;
	}
	if (!body.IsMap()) {
		throw std::runtime_error("Database type config must be a map: " + storePath.toStdString());
	}

	if (body["name"]) {
		const auto declared = QString::fromStdString(body["name"].as<std::string>()).toLower();
		if (declared != name) {
			throw std::runtime_error("Database type name does not match its file name: "
				+ storePath.toStdString());
		}
	}
	if (body["description"]) {
		databaseType.description = QString::fromStdString(body["description"].as<std::string>());
	}
	// Путь к файлу больше не является частью типа: он задаётся у каждой базы
	// отдельно. Старое поле игнорируем, чтобы не привязать все базы типа к
	// одному файлу.
	if (body["path"]) {
		qWarning() << "Database type" << name
			<< "declares path; database paths are configured per database and ignored here:"
			<< storePath;
	}
	if (body["encrypted"]) {
		databaseType.encrypted = body["encrypted"].as<bool>();
	}
	loadMigrations(body["migrations"], configDir, databaseType);

	// Параметры хранения/кеширования: для модулей, которые пишут данные в
	// базу, тип описывает и способ хранения. Сейчас это `buffer.storage`
	// (database или temp); неизвестные ключи просто становятся переменными.
	const auto& buffer = body["buffer"];
	if (buffer && buffer.IsMap() && buffer["storage"]) {
		databaseType.settings.insert_or_assign(QStringLiteral("buffer.storage"),
			QString::fromStdString(buffer["storage"].as<std::string>()));
	}

	const auto& wal = body["wal"];
	if (!wal) {
		return databaseType;
	}
	if (!wal.IsMap()) {
		throw std::runtime_error("Database type parameter wal must be a map: "
			+ storePath.toStdString());
	}
	if (wal["checkInterval"]) {
		databaseType.wal.checkInterval = wal["checkInterval"].as<int>();
	}
	if (wal["maxSizeMb"]) {
		databaseType.wal.maxSizeMb = wal["maxSizeMb"].as<int>();
	}

	return databaseType;
}

/// Имена типов баз: новый блок `database-types`, старый `stores` читается как
/// запасной вариант.
const YAML::Node databaseTypesNode(const YAML::Node& root) {
	if (root["database-types"]) {
		return root["database-types"];
	}
	if (root["database_types"]) {
		return root["database_types"];
	}
	return root["stores"];
}

void loadDatabaseTypes(const YAML::Node& root, Config& cfg, const QDir& configDir) {
	const auto databaseTypes = databaseTypesNode(root);
	if (!databaseTypes || !databaseTypes["items"]) {
		return;
	}

	// В bootstrap.yaml остаётся только перечисление типов: их описание лежит
	// в database_types/<name>.yaml. Чтобы отключить тип, достаточно убрать имя
	// из списка — файл описания при этом сохраняется.
	const auto& items = databaseTypes["items"];
	if (!items.IsSequence()) {
		throw std::runtime_error("Bootstrap parameter database-types.items must be a "
			"sequence of database type names; type settings live in "
			"database_types/<name>.yaml");
	}

	QSet<QString> names;
	static const QRegularExpression validName("^[a-z0-9_-]+$");
	for (const auto& item : items) {
		if (!item.IsScalar()) {
			throw std::runtime_error("Bootstrap database type name must be a string");
		}
		const auto name = QString::fromStdString(item.as<std::string>()).toLower();
		if (!validName.match(name).hasMatch() || names.contains(name)) {
			throw std::runtime_error("Invalid or duplicate database type name: "
				+ name.toStdString());
		}
		names.insert(name);
		cfg.databaseTypes.push_back(loadDatabaseType(name, configDir));
	}
}

/// Системные алиасы баз: имя, тип и путь. Пока их нет в эталонной
/// конфигурации, но структура описана и разбирается.
void loadDatabaseAliases(const YAML::Node& root, Config& cfg) {
	const auto databases = root["databases"];
	if (!databases || !databases["items"]) {
		return;
	}

	const auto& items = databases["items"];
	if (!items.IsSequence()) {
		throw std::runtime_error("Bootstrap parameter databases.items must be a sequence "
			"of database aliases");
	}

	QSet<QString> names;
	static const QRegularExpression validName("^[a-z0-9_-]+$");
	for (const auto& item : items) {
		if (!item.IsMap()) {
			throw std::runtime_error("Database alias must be a map with name, type and path");
		}
		if (!item["name"] || !item["type"]) {
			throw std::runtime_error("Database alias requires name and type");
		}

		DatabaseAlias alias;
		alias.name = QString::fromStdString(item["name"].as<std::string>()).toLower();
		alias.type = QString::fromStdString(item["type"].as<std::string>()).toLower();
		if (item["path"]) {
			alias.path = QString::fromStdString(item["path"].as<std::string>());
		}
		if (!validName.match(alias.name).hasMatch() || names.contains(alias.name)) {
			throw std::runtime_error("Invalid or duplicate database alias name: "
				+ alias.name.toStdString());
		}
		if (!validName.match(alias.type).hasMatch()) {
			throw std::runtime_error("Invalid database alias type: " + alias.type.toStdString());
		}
		names.insert(alias.name);
		cfg.databases.push_back(std::move(alias));
	}
}

Config loadBootstrap(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		throw std::runtime_error("Cannot open bootstrap config: " + path.toStdString());
	}

	const YAML::Node root = YAML::Load(file.readAll().toStdString());

	if (!root["appearance"]) {
		throw std::runtime_error("Need Bootstrap parameter: appearance");
	}

	Config cfg;
	// appearance в bootstrap.yaml — значения по умолчанию для профиля:
	// первый запуск создаёт по ним profiles/default/appearance.yaml.
	const YAML::Node appearance = root["appearance"];

	loadTheme(appearance, cfg.appearance);
	loadApplication(appearance, cfg.appearance);
	const auto configDir = QFileInfo(path).absoluteDir();
	loadDatabaseTypes(root, cfg, configDir);
	loadDatabaseAliases(root, cfg);

	return cfg;
}
}
