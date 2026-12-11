#include "Content/DocumentsModule/services/document_tags_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDebug>

namespace {

/// База по умолчанию для типа `documents`.
const char* kDatabaseName = "documents";

QString normalizeTag(const QString& tag) {
	return tag.trimmed().toLower();
}

} // namespace

DocumentTagsService::DocumentTagsService(DatabasesService* databases, QObject* parent)
	: QObject(parent)
	, _databases(databases) {
}

DocumentTagsService::~DocumentTagsService() = default;

SQLiteConnection* DocumentTagsService::connection() const {
	if (!_databases) {
		return nullptr;
	}

	return _databases->connection(QString::fromLatin1(kDatabaseName));
}

QStringList DocumentTagsService::availableTags() const {
	QStringList result;
	auto* db = connection();
	if (!db) {
		return result;
	}

	auto reader = db->executeQuery(QStringLiteral(
		"SELECT DISTINCT tag FROM document_tags ORDER BY tag COLLATE NOCASE"));
	if (!reader) {
		qWarning() << "DocumentTagsService: cannot read tags:" << db->lastError();
		return result;
	}

	while (reader->next()) {
		const auto tag = reader->value(QStringLiteral("tag")).toString();
		if (!tag.isEmpty() && !result.contains(tag, Qt::CaseInsensitive)) {
			result.append(tag);
		}
	}

	return result;
}

QStringList DocumentTagsService::tagsForClass(const QString& className) const {
	QStringList result;
	const auto name = className.trimmed();
	if (name.isEmpty()) {
		return result;
	}

	auto* db = connection();
	if (!db) {
		return result;
	}

	auto reader = db->prepare(QStringLiteral(
		"SELECT tag FROM document_tags WHERE class_name = :class_name "
		"ORDER BY tag COLLATE NOCASE"));
	if (!reader) {
		qWarning() << "DocumentTagsService: cannot read class tags:" << db->lastError();
		return result;
	}

	reader->bindValue(QStringLiteral(":class_name"), name);
	// SELECT не выполняет первый шаг заранее: next() должен вернуть и
	// первую строку. exec() здесь съел бы её.
	if (!reader->execQuesry()) {
		qWarning() << "DocumentTagsService: tags query failed:" << db->lastError();
		return result;
	}

	while (reader->next()) {
		const auto tag = reader->value(QStringLiteral("tag")).toString();
		if (!tag.isEmpty()) {
			result.append(tag);
		}
	}

	return result;
}

bool DocumentTagsService::setTagsForClass(const QString& className,
	const QStringList& tags, QString* error) {
	const auto name = className.trimmed();
	if (name.isEmpty()) {
		setError(QStringLiteral("Не задан класс документа"));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	auto* db = connection();
	if (!db) {
		setError(QStringLiteral("База documents недоступна"));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	QStringList normalized;
	for (const auto& raw : tags) {
		const auto tag = normalizeTag(raw);
		if (!tag.isEmpty() && !normalized.contains(tag)) {
			normalized.append(tag);
		}
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		setError(QStringLiteral("Не удалось начать транзакцию: %1").arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	auto remove = db->prepare(QStringLiteral(
		"DELETE FROM document_tags WHERE class_name = :class_name"));
	if (!remove) {
		if (ownTransaction) {
			db->rollback();
		}
		setError(QStringLiteral("Не удалось подготовить удаление тегов: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}
	remove->bindValue(QStringLiteral(":class_name"), name);
	if (!remove->exec()) {
		if (ownTransaction) {
			db->rollback();
		}
		setError(QStringLiteral("Не удалось удалить старые теги: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO document_tags (class_name, tag) VALUES (:class_name, :tag)"));
	if (!insert) {
		if (ownTransaction) {
			db->rollback();
		}
		setError(QStringLiteral("Не удалось подготовить добавление тегов: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	for (const auto& tag : normalized) {
		// После предыдущего шага запрос стоит в SQLITE_DONE: биндинг без
		// reset вернул бы SQLITE_MISUSE.
		insert->reset();
		insert->clearBindings();
		insert->bindValues({
			{ QStringLiteral(":class_name"), name },
			{ QStringLiteral(":tag"), tag },
		});
		if (!insert->exec()) {
			if (ownTransaction) {
				db->rollback();
			}
			setError(QStringLiteral("Не удалось сохранить тег «%1»: %2")
				.arg(tag, db->lastError()));
			if (error) {
				*error = _errorText;
			}
			return false;
		}
	}

	if (ownTransaction && !db->commit()) {
		setError(QStringLiteral("Не удалось зафиксировать теги: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	_errorText.clear();
	return true;
}

QStringList DocumentTagsService::classesWithTag(const QString& tag) const {
	QStringList result;
	const auto normalized = normalizeTag(tag);
	if (normalized.isEmpty()) {
		return result;
	}

	auto* db = connection();
	if (!db) {
		return result;
	}

	auto reader = db->prepare(QStringLiteral(
		"SELECT class_name FROM document_tags WHERE tag = :tag "
		"ORDER BY class_name COLLATE NOCASE"));
	if (!reader) {
		return result;
	}

	reader->bindValue(QStringLiteral(":tag"), normalized);
	if (!reader->execQuesry()) {
		return result;
	}

	while (reader->next()) {
		const auto className = reader->value(QStringLiteral("class_name")).toString();
		if (!className.isEmpty()) {
			result.append(className);
		}
	}

	return result;
}

QString DocumentTagsService::lastError() const {
	return _errorText;
}

void DocumentTagsService::setError(const QString& message) {
	_errorText = message;
	qWarning() << "DocumentTagsService:" << message;
}
