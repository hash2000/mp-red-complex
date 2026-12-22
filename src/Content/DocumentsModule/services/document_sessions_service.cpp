#include "Content/DocumentsModule/services/document_sessions_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

const char* kDatabaseName = "documents";

QString variablesJson(const QVariantMap& values) {
	return QString::fromUtf8(QJsonDocument(
		QJsonObject::fromVariantMap(values)).toJson(QJsonDocument::Compact));
}

QVariantMap variablesFromJson(const QString& json) {
	const auto document = QJsonDocument::fromJson(json.toUtf8());
	return document.isObject() ? document.object().toVariantMap() : QVariantMap();
}

QString mimeTypesJson(const QMap<QString, QStringList>& values) {
	QJsonObject object;
	for (auto it = values.cbegin(); it != values.cend(); it++) {
		object.insert(it.key(), QJsonArray::fromStringList(it.value()));
	}

	return QString::fromUtf8(
		QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QMap<QString, QStringList> mimeTypesFromJson(const QString& json) {
	QMap<QString, QStringList> result;
	const auto document = QJsonDocument::fromJson(json.toUtf8());
	if (!document.isObject()) {
		return result;
	}

	const auto object = document.object();
	for (auto it = object.constBegin(); it != object.constEnd(); it++) {
		if (!it.value().isArray()) {
			continue;
		}

		QStringList mimeTypes;
		for (const auto& value : it.value().toArray()) {
			const auto mime = value.toString().trimmed();
			if (!mime.isEmpty()) {
				mimeTypes.append(mime);
			}
		}
		result.insert(it.key(), mimeTypes);
	}

	return result;
}

} // namespace

DocumentSessionsService::DocumentSessionsService(DatabasesService* databases,
	QObject* parent)
	: QObject(parent)
	, _databases(databases) {
}

DocumentSessionsService::~DocumentSessionsService() = default;

SQLiteConnection* DocumentSessionsService::connection() const {
	if (!_databases) {
		return nullptr;
	}

	return _databases->connection(QString::fromLatin1(kDatabaseName));
}

bool DocumentSessionsService::saveSessions(const QList<DocumentSession>& sessions,
	QString* error) {
	auto* db = connection();
	if (!db) {
		setError(QStringLiteral("База documents недоступна"));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		setError(QStringLiteral("Не удалось начать транзакцию: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	if (!db->execute(QStringLiteral("DELETE FROM document_sessions"))) {
		if (ownTransaction) {
			db->rollback();
		}
		setError(QStringLiteral("Не удалось очистить сессии: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO document_sessions (document_id, kind, class_name, xtype, "
		"title, glyph, sort_order, variables, variable_mime_types, updated_at) "
		"VALUES (:document_id, :kind, :class_name, :xtype, :title, :glyph, "
		":sort_order, :variables, :variable_mime_types, :updated_at)"));
	if (!insert) {
		if (ownTransaction) {
			db->rollback();
		}
		setError(QStringLiteral("Не удалось подготовить запись сессий: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	const qint64 now = QDateTime::currentSecsSinceEpoch();
	int order = 0;
	for (const auto& session : sessions) {
		// Предыдущий exec оставил запрос в SQLITE_DONE: перед новыми
		// значениями его нужно вернуть в исходное состояние.
		insert->reset();
		insert->clearBindings();
		insert->bindValues({
			{ QStringLiteral(":document_id"), session.documentId },
			{ QStringLiteral(":kind"), session.kind },
			{ QStringLiteral(":class_name"), session.className },
			{ QStringLiteral(":xtype"), session.xtype },
			{ QStringLiteral(":title"), session.title },
			{ QStringLiteral(":glyph"), session.glyph },
			{ QStringLiteral(":sort_order"),
				session.order >= 0 ? session.order : order },
			{ QStringLiteral(":variables"), variablesJson(session.variables) },
			{ QStringLiteral(":variable_mime_types"),
				mimeTypesJson(session.variableMimeTypes) },
			{ QStringLiteral(":updated_at"), now },
		});

		if (!insert->exec()) {
			if (ownTransaction) {
				db->rollback();
			}
			setError(QStringLiteral("Не удалось сохранить сессию «%1»: %2")
				.arg(session.documentId, db->lastError()));
			if (error) {
				*error = _errorText;
			}
			return false;
		}

		order++;
	}

	if (ownTransaction && !db->commit()) {
		setError(QStringLiteral("Не удалось зафиксировать сессии: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	_errorText.clear();
	return true;
}

QList<DocumentSession> DocumentSessionsService::loadSessions(QString* error) {
	QList<DocumentSession> result;
	_errorText.clear();
	if (error) {
		error->clear();
	}

	auto* db = connection();
	if (!db) {
		setError(QStringLiteral("База documents недоступна"));
		if (error) {
			*error = _errorText;
		}
		return result;
	}

	auto reader = db->executeQuery(QStringLiteral(
		"SELECT document_id, kind, class_name, xtype, title, glyph, sort_order, "
		"variables, variable_mime_types FROM document_sessions "
		"ORDER BY sort_order, id"));
	if (!reader) {
		setError(QStringLiteral("Не удалось прочитать сессии: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return result;
	}

	while (reader->next()) {
		DocumentSession session;
		session.documentId = reader->value(QStringLiteral("document_id")).toString();
		session.kind = reader->value(QStringLiteral("kind")).toString();
		session.className = reader->value(QStringLiteral("class_name")).toString();
		session.xtype = reader->value(QStringLiteral("xtype")).toString();
		session.title = reader->value(QStringLiteral("title")).toString();
		session.glyph = reader->value(QStringLiteral("glyph")).toString();
		session.order = reader->value(QStringLiteral("sort_order")).toInt();
		session.variables = variablesFromJson(
			reader->value(QStringLiteral("variables")).toString());
		session.variableMimeTypes = mimeTypesFromJson(
			reader->value(QStringLiteral("variable_mime_types")).toString());
		if (session.kind.isEmpty()) {
			session.kind = QStringLiteral("document");
		}

		if (!session.documentId.isEmpty() || !session.xtype.isEmpty()) {
			result.append(session);
		}
	}

	return result;
}

bool DocumentSessionsService::clearSessions(QString* error) {
	auto* db = connection();
	if (!db) {
		setError(QStringLiteral("База documents недоступна"));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	if (!db->execute(QStringLiteral("DELETE FROM document_sessions"))) {
		setError(QStringLiteral("Не удалось очистить сессии: %1")
			.arg(db->lastError()));
		if (error) {
			*error = _errorText;
		}
		return false;
	}

	_errorText.clear();
	return true;
}

QString DocumentSessionsService::lastError() const {
	return _errorText;
}

void DocumentSessionsService::setError(const QString& message) {
	_errorText = message;
	qWarning() << "DocumentSessionsService:" << message;
}
