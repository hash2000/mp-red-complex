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
/// умолчанию `data/<имя>.db`), относительный (от каталога `data` своей области)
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
	/// Шифрование этой базы: по умолчанию совпадает с типом, но дополнительная
	/// база может задать его отдельно (личные базы `system_router`).
	bool encrypted = false;
	/// База из общего реестра: лежит в общем каталоге `data` и доступна всем профилям.
	bool shared = false;
	bool fileExists = false;
	qint64 fileSize = 0;
};

/// Открытая в данный момент база — запись соединения `DatabasesService`.
///
/// В отличие от `DatabaseInfo` описывает не запись реестра, а фактически
/// открытое соединение. `name` — алиас зарегистрированной базы с тем же
/// типом и путём; у соединения, открытого напрямую по типу и пути, он пуст.
struct OpenDatabaseInfo {
	QString key;   ///< ключ соединения (тип и абсолютный путь)
	QString type;
	QString path;  ///< абсолютный путь к файлу базы
	QString name;  ///< алиас или пустая строка

	bool operator==(const OpenDatabaseInfo& other) const = default;
};
