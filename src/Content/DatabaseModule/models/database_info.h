#pragma once
#include <QString>
#include <QtGlobal>

/// Тип базы данных: строгое описание того, что и как хранится.
///
/// Тип задаёт схему (миграции), политику шифрования и настройки WAL. От типа
/// не зависит путь к файлу: одну и ту же схему можно создать в нескольких
/// файлах — это отдельные базы (алиасы).
struct DatabaseTypeInfo {
	QString name;
	QString description;
	bool encrypted = false;
	int walCheckInterval = 60000;
	int walMaxSizeMb = 20;
};

/// База данных (алиас): имя, тип и путь к файлу.
///
/// `path` — путь в том виде, в каком он задан пользователем: пустой (по
/// умолчанию `data/<имя>.db`), относительный (от каталога `data` профиля)
/// или абсолютный. `resolvedPath` — уже вычисленный абсолютный путь.
struct DatabaseInfo {
	QString name;
	QString type;
	QString path;
	QString resolvedPath;
	/// База описана системной конфигурацией: её нельзя удалить и переименовать.
	bool system = false;
	/// База по умолчанию для своего типа (`name == type`), создаётся всегда.
	bool isDefault = false;
	bool fileExists = false;
	qint64 fileSize = 0;
};
