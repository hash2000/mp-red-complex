#pragma once
#include <QString>
#include <QtGlobal>
#include <list>
#include <map>

namespace BootstrapConfig {

struct Application {
	QString name;
	QString viewport;
};

/// Блок appearance: оформление и описываемое приложение. В bootstrap.yaml
/// это значения по умолчанию, из которых создаётся пустой профиль
/// пользователя (profiles/<имя>/appearance.yaml).
struct Appearance {
	QString themeName;
	Application application;
};

struct Migration {
	qint64 version = 0;
	QString description;
	QString up;
	QString down;
};

/// Тип базы данных: строгое описание того, что и как хранится.
/// Файл типа лежит в database_types/<имя>.yaml; путь к файлу базы сюда не
/// входит — он задаётся у каждой базы отдельно.
struct DatabaseType {
	QString name;
	QString description;
	bool encrypted = false;
	std::list<Migration> migrations;

	struct {
		int checkInterval = 60000;
		int maxSizeMb = 20;
	} wal;

	/// Дополнительные параметры хранения из описания типа (например,
	/// `buffer.storage`: `database` или `temp`). Становятся переменными
	/// контекста `.database.types.<тип>` с тем же именем.
	std::map<QString, QString> settings;
};

/// Системный алиас базы: имя, путь и тип. Пока системных алиасов нет,
/// структура и разбор готовы для будущего блока `databases` в bootstrap.yaml.
struct DatabaseAlias {
	QString name;
	QString type;
	QString path;
};

struct Config {
	Appearance appearance;
	std::list<DatabaseType> databaseTypes;
	std::list<DatabaseAlias> databases;
};

Config loadBootstrap(const QString& path);
}
