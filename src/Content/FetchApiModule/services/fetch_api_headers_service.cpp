#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDebug>

namespace {

/// База-источник справочника: база по умолчанию для типа `fetch_api`.
const char* kDatabaseName = "fetch_api";

QString headersSelectSql() {
	return QStringLiteral(
		"SELECT name, value, description, builtin FROM headers ORDER BY name COLLATE NOCASE");
}

QString headerUpsertSql() {
	return QStringLiteral(
		"INSERT INTO headers (name, value, description, builtin) "
		"VALUES (:name, :value, :description, 0) "
		"ON CONFLICT(name) DO UPDATE SET "
		"value = excluded.value, description = excluded.description");
}

} // namespace

FetchApiHeadersService::FetchApiHeadersService(DatabasesService* databases, QObject* parent)
	: QObject(parent)
	, databases(databases) {
}

FetchApiHeadersService::~FetchApiHeadersService() = default;

SQLiteConnection* FetchApiHeadersService::connection() const {
	if (!databases) {
		return nullptr;
	}

	return databases->connection(QString::fromLatin1(kDatabaseName));
}

QList<FetchApiHeader> FetchApiHeadersService::headers() const {
	auto* db = connection();
	if (!db) {
		return FetchApiHeaders::standard();
	}

	auto reader = db->executeQuery(headersSelectSql());
	if (!reader) {
		qWarning() << "FetchApiHeadersService: cannot read headers:" << db->lastError();
		return FetchApiHeaders::standard();
	}

	QList<FetchApiHeader> result;
	while (reader->next()) {
		FetchApiHeader header;
		header.name = reader->value(QStringLiteral("name")).toString();
		header.value = reader->value(QStringLiteral("value")).toString();
		header.description = reader->value(QStringLiteral("description")).toString();
		header.builtin = reader->value(QStringLiteral("builtin")).toBool();
		if (!header.name.isEmpty()) {
			result.append(header);
		}
	}

	// Пустая таблица (например, миграция ещё не применялась) — стандартный
	// набор, чтобы диалог не остался пустым.
	return result.isEmpty() ? FetchApiHeaders::standard() : result;
}

bool FetchApiHeadersService::save(const FetchApiHeader& header, QString* error) {
	const auto name = header.name.trimmed();
	if (name.isEmpty()) {
		setError(QStringLiteral("Не задано имя заголовка"));
		if (error) {
			*error = errorText;
		}
		return false;
	}

	auto* db = connection();
	if (!db) {
		setError(QStringLiteral("База fetch_api недоступна"));
		if (error) {
			*error = errorText;
		}
		return false;
	}

	auto query = db->prepare(headerUpsertSql());
	if (!query) {
		setError(QStringLiteral("Не удалось подготовить запрос: %1").arg(db->lastError()));
		if (error) {
			*error = errorText;
		}
		return false;
	}

	query->bindValues({
		{ QStringLiteral(":name"), name },
		{ QStringLiteral(":value"), header.value },
		{ QStringLiteral(":description"), header.description },
	});

	if (!query->exec()) {
		setError(QStringLiteral("Не удалось сохранить заголовок «%1»").arg(name));
		if (error) {
			*error = errorText;
		}
		return false;
	}

	errorText.clear();
	return true;
}

QString FetchApiHeadersService::lastError() const {
	return errorText;
}

void FetchApiHeadersService::setError(const QString& message) {
	errorText = message;
	qWarning() << "FetchApiHeadersService:" << message;
}
