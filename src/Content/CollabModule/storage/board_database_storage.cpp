#include "Content/CollabModule/storage/board_database_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QDebug>
#include <QFileInfo>

namespace {

constexpr const char* kDatabaseType = "board";
const char* kStateSelectSql = "SELECT state FROM board_state WHERE id = 1";
const char* kStateUpsertSql =
	"INSERT INTO board_state (id, state, updated_at) VALUES (1, :state, :updated_at)"
	" ON CONFLICT(id) DO UPDATE SET state = excluded.state,"
	" updated_at = excluded.updated_at";

void assignError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

} // namespace

BoardDatabaseStorage::BoardDatabaseStorage(DatabasesService* databases,
	QString path)
	: _databases(databases)
	, _path(QFileInfo(path).absoluteFilePath()) {
}

QString BoardDatabaseStorage::kind() const {
	return QStringLiteral("database");
}

QString BoardDatabaseStorage::location() const {
	return _path;
}

bool BoardDatabaseStorage::isBoardFile(const QString& path, QString* error) {
	const QFileInfo info(path);
	if (!info.exists() || !info.isFile() || info.size() == 0) {
		assignError(error, QStringLiteral("Файл базы доски не найден или пуст: %1")
			.arg(path));
		return false;
	}

	SQLiteConnection probe;
	if (!probe.open(QStringLiteral("file=%1;").arg(info.absoluteFilePath()))) {
		assignError(error, QStringLiteral("Не удалось открыть файл как SQLite: %1")
			.arg(path));
		return false;
	}

	bool boardTable = false;
	{
		auto reader = probe.executeQuery(QStringLiteral(
			"SELECT name FROM sqlite_master WHERE type='table' AND name='board_state'"));
		if (reader && reader->next()) {
			boardTable = true;
		}
	}
	probe.close();

	if (!boardTable) {
		assignError(error, QStringLiteral(
			"Это не файл доски (нет таблицы board_state): %1").arg(path));
		return false;
	}
	return true;
}

bool BoardDatabaseStorage::save(const QByteArray& data, QString* error) {
	if (error) {
		error->clear();
	}
	if (!_databases || _path.isEmpty()) {
		assignError(error, QStringLiteral("Не задан путь к базе доски"));
		return false;
	}

	auto* db = _databases->connection(QString::fromLatin1(kDatabaseType), _path);
	if (!db) {
		assignError(error, QStringLiteral("Не удалось открыть базу доски: %1")
			.arg(_path));
		return false;
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		assignError(error, QStringLiteral("Не удалось начать запись базы доски"));
		return false;
	}

	bool saved = false;
	{
		auto statement = db->prepare(QString::fromLatin1(kStateUpsertSql));
		if (statement) {
			statement->bindValues({
				{ QStringLiteral(":state"), QString::fromUtf8(data) },
				{ QStringLiteral(":updated_at"),
					QVariant::fromValue<qint64>(QDateTime::currentSecsSinceEpoch()) },
			});
			saved = statement->exec();
		}
		if (!saved) {
			qWarning() << "BoardDatabaseStorage: cannot save board" << _path
				<< db->lastError();
		}
	}

	if (ownTransaction) {
		if (saved) {
			saved = db->commit();
		}
		if (!saved) {
			db->rollback();
		}
	}

	if (!saved && error) {
		*error = QStringLiteral("Не удалось сохранить доску в %1").arg(_path);
	}
	return saved;
}

std::optional<QByteArray> BoardDatabaseStorage::load(QString* error) {
	if (error) {
		error->clear();
	}
	if (!_databases || _path.isEmpty()) {
		assignError(error, QStringLiteral("Не задан путь к базе доски"));
		return std::nullopt;
	}

	const QFileInfo info(_path);
	if (!info.exists() || !info.isFile() || info.size() == 0) {
		assignError(error, QStringLiteral("Файл базы доски не найден или пуст: %1")
			.arg(_path));
		return std::nullopt;
	}

	auto* db = _databases->connection(QString::fromLatin1(kDatabaseType), _path);
	if (!db) {
		assignError(error, QStringLiteral("Не удалось открыть базу доски: %1")
			.arg(_path));
		return std::nullopt;
	}

	auto reader = db->executeQuery(QString::fromLatin1(kStateSelectSql));
	if (!reader) {
		assignError(error, QStringLiteral("Не удалось прочитать базу доски"));
		return std::nullopt;
	}
	if (!reader->next()) {
		// База создана и мигрирована, но состояния ещё нет: пустая доска.
		return QByteArray();
	}
	return reader->value(0).toString().toUtf8();
}
