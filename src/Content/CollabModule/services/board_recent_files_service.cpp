#include "Content/CollabModule/services/board_recent_files_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QDebug>
#include <QFileInfo>

namespace {

constexpr const char* kDatabaseAlias = "board";
const char* kUpsertSql =
	"INSERT INTO board_recent (path, title, opened_at) VALUES (:path, :title, :opened_at)"
	" ON CONFLICT(path) DO UPDATE SET title = excluded.title,"
	" opened_at = excluded.opened_at";

void assignError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

} // namespace

BoardRecentFilesService::BoardRecentFilesService(DatabasesService* databases)
	: _databases(databases) {
}

QString BoardRecentFilesService::lastError() const {
	return _lastError;
}

bool BoardRecentFilesService::record(const QString& path, const QString& title,
	QString* error) {
	_lastError.clear();
	if (error) {
		error->clear();
	}
	if (!_databases || path.trimmed().isEmpty()) {
		assignError(error, QStringLiteral("Не задан путь к доске"));
		return false;
	}

	auto* db = _databases->connection(QString::fromLatin1(kDatabaseAlias));
	if (!db) {
		_lastError = QStringLiteral("База списка досок недоступна");
		assignError(error, _lastError);
		return false;
	}

	const QFileInfo info(path);
	const QString effectiveTitle = title.trimmed().isEmpty()
		? info.completeBaseName() : title;
	auto statement = db->prepare(QString::fromLatin1(kUpsertSql));
	if (!statement) {
		_lastError = db->lastError();
		assignError(error, _lastError);
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":path"), info.absoluteFilePath() },
		{ QStringLiteral(":title"), effectiveTitle },
		{ QStringLiteral(":opened_at"),
			QVariant::fromValue<qint64>(QDateTime::currentMSecsSinceEpoch()) },
	});
	if (!statement->exec()) {
		_lastError = db->lastError();
		assignError(error, _lastError);
		return false;
	}
	return true;
}

QList<BoardRecentFile> BoardRecentFilesService::recent(int limit,
	QString* error) const {
	_lastError.clear();
	if (error) {
		error->clear();
	}

	QList<BoardRecentFile> result;
	if (!_databases) {
		assignError(error, QStringLiteral("База списка досок недоступна"));
		return result;
	}
	auto* db = _databases->connection(QString::fromLatin1(kDatabaseAlias));
	if (!db) {
		_lastError = QStringLiteral("База списка досок недоступна");
		assignError(error, _lastError);
		return result;
	}

	const int safeLimit = qMax(1, limit);
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT path, title, opened_at FROM board_recent"
		" ORDER BY opened_at DESC LIMIT %1").arg(safeLimit));
	if (!reader) {
		_lastError = db->lastError();
		assignError(error, _lastError);
		return result;
	}
	while (reader->next()) {
		BoardRecentFile file;
		file.path = reader->value(QStringLiteral("path")).toString();
		file.title = reader->value(QStringLiteral("title")).toString();
		file.openedAt = reader->value(QStringLiteral("opened_at")).toLongLong();
		if (!file.path.isEmpty()) {
			result.append(file);
		}
	}
	return result;
}

bool BoardRecentFilesService::remove(const QString& path) {
	_lastError.clear();
	if (!_databases || path.trimmed().isEmpty()) {
		return false;
	}
	auto* db = _databases->connection(QString::fromLatin1(kDatabaseAlias));
	if (!db) {
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"DELETE FROM board_recent WHERE path = :path"));
	if (!statement) {
		return false;
	}
	statement->bindValue(QStringLiteral(":path"),
		QFileInfo(path).absoluteFilePath());
	return statement->exec();
}

bool BoardRecentFilesService::clear() {
	_lastError.clear();
	if (!_databases) {
		return false;
	}
	auto* db = _databases->connection(QString::fromLatin1(kDatabaseAlias));
	return db && db->execute(QStringLiteral("DELETE FROM board_recent"));
}
