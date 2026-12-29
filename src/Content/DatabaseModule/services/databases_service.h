#pragma once
#include "Content/DatabaseModule/models/database_info.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

class CommandContext;
class SQLiteConnection;
class Resources;

/// Доступ к базам данных по типу и пути.
///
/// Тип базы — строгое описание того, что и как хранится: схема (миграции),
/// шифрование и настройки WAL. База (алиас) — это имя, тип и путь к файлу.
/// Базы по умолчанию создаются для каждого объявленного типа: имя совпадает с
/// именем типа, файл лежит в `data/<имя>.db` (для общих типов, таких как
/// `accounts`, `stickers` и `system_router`, — в общем каталоге `data` через
/// `path.databases.<имя>.file`). Общие дополнительные базы хранятся в
/// `<path.profile>/databases.yaml` и лежат в общем каталоге `data`, личные — в
/// реестре `path.databases.registry` и в каталоге `data` пользователя.
///
/// Путь к файлу может быть абсолютным или относительным. Относительный путь
/// разрешается от каталога `data` области базы (общего `path.databases.shared`
/// для общих баз, иначе `path.databases`) с проверкой выхода за его пределы.
class DatabasesService : public QObject {
	Q_OBJECT
public:
	DatabasesService(Resources* resources, std::shared_ptr<CommandContext> globalContext,
		QObject* parent = nullptr);
	~DatabasesService() override;

	void setEncryptionKey(const QByteArray& data);
	void cleadEncryptionKey();
	/// Ключ в hex для служебной миграции существующей plaintext-базы.
	QByteArray encryptionKeyHex() const;

	/// Закрывает открытые соединения и перечитывает типы и реестр баз.
	/// Следующие вызовы открывают базы заново.
	void reloadAliases();
	void reloadDatabases();

	/// Объявленные типы баз (из контекстов `.database.types`).
	QStringList databaseTypes() const;
	std::optional<DatabaseTypeInfo> databaseType(const QString& type) const;

	/// Все базы: сначала базы по умолчанию, затем созданные пользователем.
	QList<DatabaseInfo> databases() const;
	/// Базы указанного типа (например, все базы `system_router`).
	QList<DatabaseInfo> databases(const QString& type) const;
	/// База по имени; nullopt — имя не зарегистрировано.
	std::optional<DatabaseInfo> database(const QString& name) const;
	/// Открытые в данный момент соединения (`Private::entries`): именно их
	/// перечисляет документ `database-query`. Порядок — порядок записей
	/// соединений (тип и путь).
	QList<OpenDatabaseInfo> openDatabases() const;
	/// Соединение открытой базы по ключу из `openDatabases()`; nullptr — база
	/// уже закрыта.
	SQLiteConnection* openedConnection(const QString& key) const;

	/// Открыть базу по имени (алиасу). Соединение кэшируется по типу и пути.
	SQLiteConnection* connection(const QString& name);
	/// Открыть базу по типу и пути — без предварительной регистрации имени.
	/// Тип должен быть объявлен; относительный путь разрешается от `data`.
	SQLiteConnection* connection(const QString& type, const QString& path);

	/// Путь к файлу базы по её имени — без открытия соединения.
	QString databasePath(const QString& name) const;

	/// Закрыть соединение с базой: WAL сворачивается в основной файл.
	bool closeDatabase(const QString& name);
	bool closeDatabase(const QString& type, const QString& path);

	/// Проверить файл базы: открывается ли он (с учётом шифрования типа)
	/// и проходит ли PRAGMA integrity_check.
	bool verifyDatabaseFile(const QString& name, const QString& path,
		QString* error = nullptr) const;
	bool verifyDatabaseFileOfType(const QString& type, const QString& path,
		QString* error = nullptr, std::optional<bool> encrypted = std::nullopt) const;

	/// Ресурсы, по которым вычисляются каталоги баз (может быть nullptr).
	Resources* resources() const;
	/// Зарегистрировать новую базу и создать файл со схемой типа. `encrypted`
	/// переопределяет шифрование типа (общие базы `shared` всегда открыты).
	bool createDatabase(const QString& name, const QString& type, const QString& path,
		QString* error = nullptr, std::optional<bool> encrypted = std::nullopt,
		bool shared = false);
	/// Создать копию базы (одинаковый режим шифрования копируется файлом, разный —
	/// экспортом содержимого; затем регистрируется новая база того же типа).
	bool copyDatabase(const QString& source, const QString& name, const QString& path,
		QString* error = nullptr, std::optional<bool> encrypted = std::nullopt,
		bool shared = false);
	/// Удалить базу из реестра; removeFile — удалить и файл базы.
	bool removeDatabase(const QString& name, bool removeFile, QString* error = nullptr);

signals:
	/// Изменился список баз (создание, копирование, удаление, перечитывание).
	void databasesChanged();
	/// Открыта или закрыта база (изменился список `openDatabases()`).
	void openDatabasesChanged();

private:
	void shutdown(bool notify = true);

private slots:
	void onApplicationShutdown();

private:
	class Private;
	std::unique_ptr<Private> d;
};
