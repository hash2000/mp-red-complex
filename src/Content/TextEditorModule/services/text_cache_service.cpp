#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/DataStream/paged_text/paged_state_io.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QIODevice>
#include <QVariantMap>

namespace {

/// База типа `text_editor`: одна на все открытые файлы.
const char* kDatabaseAlias = "text_editor";
/// Переменная глобального контекста с предпочтительным хранилищем кеша.
const char* kStorageVariable = "database.types.text_editor.buffer.storage";

QString spillInsertSql() {
	return QStringLiteral("INSERT INTO spill (session_id, data) VALUES (:session_id, :data)");
}

QString spillSelectSql() {
	return QStringLiteral("SELECT data FROM spill WHERE id = :id AND session_id = :session_id");
}

QString spillDeleteSql() {
	return QStringLiteral("DELETE FROM spill WHERE session_id = :session_id");
}

QString sessionSelectSql() {
	return QStringLiteral(
		"SELECT id, path, encoding, title, modified, buffer_state, history_state,"
		" cursor_line, cursor_column, anchor_line, anchor_column, scroll,"
		" extra_cursors, updated_at, block_parent, block_start, block_end,"
		" block_markers, block_hash, session_order, editor_settings"
		" FROM sessions WHERE id = :id");
}

QString sessionUpsertSql() {
	return QStringLiteral(
		"INSERT INTO sessions (id, path, encoding, title, modified, buffer_state,"
		" history_state, cursor_line, cursor_column, anchor_line, anchor_column,"
		" scroll, extra_cursors, updated_at, block_parent, block_start,"
		" block_end, block_markers, block_hash, session_order, editor_settings)"
		" VALUES (:id, :path, :encoding, :title, :modified, :buffer_state,"
		" :history_state, :cursor_line, :cursor_column, :anchor_line,"
		" :anchor_column, :scroll, :extra_cursors, :updated_at,"
		" :block_parent, :block_start, :block_end, :block_markers, :block_hash,"
		" :session_order, :editor_settings)"
		" ON CONFLICT(id) DO UPDATE SET path = excluded.path,"
		" encoding = excluded.encoding, title = excluded.title,"
		" modified = excluded.modified, buffer_state = excluded.buffer_state,"
		" history_state = excluded.history_state,"
		" cursor_line = excluded.cursor_line, cursor_column = excluded.cursor_column,"
		" anchor_line = excluded.anchor_line,"
		" anchor_column = excluded.anchor_column, scroll = excluded.scroll,"
		" extra_cursors = excluded.extra_cursors, updated_at = excluded.updated_at,"
		" block_parent = excluded.block_parent, block_start = excluded.block_start,"
		" block_end = excluded.block_end, block_markers = excluded.block_markers,"
		" block_hash = excluded.block_hash, session_order = excluded.session_order,"
		" editor_settings = excluded.editor_settings");
}

/// Сериализовать строки страницы в BLOB записи `spill`.
QByteArray packLines(const QStringList& lines) {
	QByteArray data;
	QDataStream out(&data, QIODevice::WriteOnly);
	out.setVersion(QDataStream::Qt_6_0);
	out << paged_state::kVersion;
	paged_state::writeLines(out, lines);
	if (out.status() != QDataStream::Ok) {
		return QByteArray();
	}
	return data;
}

bool unpackLines(const QByteArray& data, QStringList& lines) {
	lines.clear();
	if (data.isEmpty()) {
		return false;
	}

	QDataStream in(data);
	in.setVersion(QDataStream::Qt_6_0);
	qint32 version = 0;
	in >> version;
	if (in.status() != QDataStream::Ok || version != paged_state::kVersion) {
		return false;
	}
	return paged_state::readLines(in, lines, nullptr);
}

/// Хранилище выгруженных страниц в таблице `spill` базы `text_editor`.
///
/// Отдельный объект на сессию: `session_id` фиксирован, а `token` — `rowid`
/// строки таблицы. Запись только дописывается (в одну строку `spill`), поэтому
/// копия модели может читать те же записи, пока редактор пишет новые.
class DbSpillStore : public IPagedSpillStore {
public:
	DbSpillStore(DatabasesService* databases, const QString& sessionId)
		: databases(databases)
		, sessionId(sessionId) {
	}

	bool isValid() const override {
		return connection() != nullptr;
	}

	QString description() const override {
		return QStringLiteral("%1:%2").arg(QString::fromLatin1(kDatabaseAlias), sessionId);
	}

	bool write(const QStringList& lines, qint64& token) override {
		auto* db = connection();
		if (!db) {
			return false;
		}

		const QByteArray data = packLines(lines);
		if (data.isEmpty()) {
			return false;
		}

		auto query = db->prepare(spillInsertSql());
		if (!query) {
			qWarning() << "TextCacheService: cannot prepare spill insert:"
				<< db->lastError();
			return false;
		}
		query->bindValues({
			{ QStringLiteral(":session_id"), sessionId },
			{ QStringLiteral(":data"), data },
		});
		if (!query->exec()) {
			qWarning() << "TextCacheService: cannot write spill page:"
				<< db->lastError();
			return false;
		}

		token = static_cast<qint64>(query->lastInsert());
		if (token > 0) {
			return true;
		}

		// `SQLiteReader::lastInsert()` отдаёт `long`, а на Windows он
		// 32-битный: за большим rowid идём отдельным запросом, чтобы не
		// терять страницу из-за переполнения.
		auto idReader = db->executeQuery(
			QStringLiteral("SELECT last_insert_rowid() AS id"));
		if (idReader && idReader->next()) {
			token = idReader->value(QStringLiteral("id")).toLongLong();
		}
		return token > 0;
	}

	bool read(qint64 token, QStringList& lines) const override {
		lines.clear();
		auto* db = connection();
		if (!db || token <= 0) {
			return false;
		}

		auto query = db->prepare(spillSelectSql());
		if (!query) {
			qWarning() << "TextCacheService: cannot prepare spill select:"
				<< db->lastError();
			return false;
		}
		query->bindValues({
			{ QStringLiteral(":id"), QVariant::fromValue<qint64>(token) },
			{ QStringLiteral(":session_id"), sessionId },
		});
		if (!query->next()) {
			return false;
		}

		return unpackLines(query->value(QStringLiteral("data")).toByteArray(), lines);
	}

	void clear() override {
		auto* db = connection();
		if (!db) {
			return;
		}

		auto query = db->prepare(spillDeleteSql());
		if (!query) {
			qWarning() << "TextCacheService: cannot prepare spill delete:"
				<< db->lastError();
			return;
		}
		query->bindValue(QStringLiteral(":session_id"), sessionId);
		if (!query->exec()) {
			qWarning() << "TextCacheService: cannot clear spill pages:"
				<< db->lastError();
		}
	}

private:
	SQLiteConnection* connection() const {
		if (!databases || sessionId.isEmpty()) {
			return nullptr;
		}
		return databases->connection(QString::fromLatin1(kDatabaseAlias));
	}

	DatabasesService* databases = nullptr;
	QString sessionId;
};

} // namespace

class TextCacheService::Private {
public:
	explicit Private(TextCacheService* parent)
		: q(parent) {
	}

	TextCacheService* q;
	DatabasesService* databases = nullptr;
	std::shared_ptr<CommandContext> globalContext;
	mutable QString errorText;

	SQLiteConnection* connection() const {
		if (!databases) {
			return nullptr;
		}
		return databases->connection(QString::fromLatin1(kDatabaseAlias));
	}

	bool fail(QString* error, const QString& message) const {
		errorText = message;
		qWarning() << "TextCacheService:" << message;
		if (error) {
			*error = message;
		}
		return false;
	}
};

TextCacheService::TextCacheService(DatabasesService* databases,
	std::shared_ptr<CommandContext> globalContext, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
	d->databases = databases;
	d->globalContext = std::move(globalContext);
}

TextCacheService::~TextCacheService() = default;

QString TextCacheService::defaultBufferStorage() const {
	// Настройка лежит в описании типа базы и публикуется в контексте
	// `.database.types.text_editor` (переменная `buffer.storage`), а не в
	// глобальном контексте.
	QString value;
	if (d->globalContext) {
		// Явная переменная глобального контекста важнее описания типа: она
		// позволяет переопределить хранилище на время (команды, тесты).
		const QVariant explicitValue = d->globalContext->variable(
			QString::fromLatin1(kStorageVariable), QVariant());
		if (explicitValue.isValid()) {
			value = explicitValue.toString();
		}

		if (value.isEmpty()) {
			const auto typeContext = d->globalContext->context(
				QStringLiteral(".database.types.text_editor"));
			if (typeContext) {
				value = typeContext->variable(QStringLiteral("buffer.storage"),
					QStringLiteral("database")).toString();
			}
		}
	}
	if (value.isEmpty()) {
		value = QStringLiteral("database");
	}
	value = value.trimmed().toLower();

	// Недопустимое значение не должно ломать создание буфера: по умолчанию
	// кеш живёт в базе.
	if (value != QLatin1String("temp")) {
		value = QStringLiteral("database");
	}
	if (value == QLatin1String("database") && !isDatabaseAvailable()) {
		return QStringLiteral("temp");
	}
	return value;
}

bool TextCacheService::isDatabaseAvailable() const {
	return d->connection() != nullptr;
}

std::shared_ptr<IPagedSpillStore> TextCacheService::createSpillStore(
	const QString& sessionId) {
	if (sessionId.isEmpty() || !isDatabaseAvailable()) {
		return nullptr;
	}
	return std::make_shared<DbSpillStore>(d->databases, sessionId);
}

void TextCacheService::releaseSpillStore(const QString& sessionId) {
	if (sessionId.isEmpty()) {
		return;
	}

	auto* db = d->connection();
	if (!db) {
		return;
	}

	auto query = db->prepare(spillDeleteSql());
	if (!query) {
		qWarning() << "TextCacheService: cannot prepare spill delete:"
			<< db->lastError();
		return;
	}
	query->bindValue(QStringLiteral(":session_id"), sessionId);
	if (!query->exec()) {
		qWarning() << "TextCacheService: cannot release spill pages:"
			<< db->lastError();
	}
}

bool TextCacheService::saveSession(const TextCacheSession& session, QString* error) {
	if (error) {
		error->clear();
	}
	if (session.id.isEmpty()) {
		return d->fail(error, QStringLiteral("Не задан идентификатор сессии"));
	}

	auto* db = d->connection();
	if (!db) {
		return d->fail(error, QStringLiteral("База text_editor недоступна"));
	}

	auto query = db->prepare(sessionUpsertSql());
	if (!query) {
		return d->fail(error, QStringLiteral("Не удалось подготовить запрос: %1")
			.arg(db->lastError()));
	}

	const QVariantMap values {
		{ QStringLiteral(":id"), session.id },
		{ QStringLiteral(":path"), session.path },
		{ QStringLiteral(":encoding"), session.encoding.isEmpty()
			? QStringLiteral("UTF-8") : session.encoding },
		{ QStringLiteral(":title"), session.title },
		{ QStringLiteral(":modified"), session.modified },
		{ QStringLiteral(":buffer_state"), session.bufferState },
		{ QStringLiteral(":history_state"), session.historyState },
		{ QStringLiteral(":cursor_line"), session.cursorLine },
		{ QStringLiteral(":cursor_column"), session.cursorColumn },
		{ QStringLiteral(":anchor_line"), session.anchorLine },
		{ QStringLiteral(":anchor_column"), session.anchorColumn },
		{ QStringLiteral(":scroll"), session.scroll },
		{ QStringLiteral(":extra_cursors"), session.extraCursors },
		{ QStringLiteral(":block_parent"), session.blockParent },
		{ QStringLiteral(":block_start"), session.blockStart },
		{ QStringLiteral(":block_end"), session.blockEnd },
		{ QStringLiteral(":block_markers"), session.blockMarkers },
		{ QStringLiteral(":block_hash"), session.blockHash },
		{ QStringLiteral(":session_order"), session.order },
		{ QStringLiteral(":editor_settings"), session.editorSettings },
		{ QStringLiteral(":updated_at"),
			QVariant::fromValue<qint64>(QDateTime::currentMSecsSinceEpoch()) },
	};
	query->bindValues(values);

	if (!query->exec()) {
		return d->fail(error, QStringLiteral("Не удалось сохранить сессию «%1»: %2")
			.arg(session.id, db->lastError()));
	}

	d->errorText.clear();
	return true;
}

std::optional<TextCacheSession> TextCacheService::loadSession(const QString& id,
	QString* error) {
	if (error) {
		error->clear();
	}
	if (id.isEmpty()) {
		return std::nullopt;
	}

	auto* db = d->connection();
	if (!db) {
		d->fail(error, QStringLiteral("База text_editor недоступна"));
		return std::nullopt;
	}

	auto query = db->prepare(sessionSelectSql());
	if (!query) {
		d->fail(error, QStringLiteral("Не удалось подготовить запрос: %1")
			.arg(db->lastError()));
		return std::nullopt;
	}
	query->bindValue(QStringLiteral(":id"), id);
	if (!query->next()) {
		// Сессии нет — это не ошибка: документ открывается впервые.
		return std::nullopt;
	}

	TextCacheSession session;
	session.id = query->value(QStringLiteral("id")).toString();
	session.path = query->value(QStringLiteral("path")).toString();
	session.encoding = query->value(QStringLiteral("encoding")).toString();
	if (session.encoding.isEmpty()) {
		session.encoding = QStringLiteral("UTF-8");
	}
	session.title = query->value(QStringLiteral("title")).toString();
	session.modified = query->value(QStringLiteral("modified")).toInt() != 0;
	session.bufferState = query->value(QStringLiteral("buffer_state")).toByteArray();
	session.historyState = query->value(QStringLiteral("history_state")).toByteArray();
	session.cursorLine = query->value(QStringLiteral("cursor_line")).toInt();
	session.cursorColumn = query->value(QStringLiteral("cursor_column")).toInt();
	session.anchorLine = query->value(QStringLiteral("anchor_line")).toInt();
	session.anchorColumn = query->value(QStringLiteral("anchor_column")).toInt();
	session.scroll = query->value(QStringLiteral("scroll")).toInt();
	session.extraCursors = query->value(QStringLiteral("extra_cursors")).toByteArray();
	session.blockParent = query->value(QStringLiteral("block_parent")).toString();
	session.blockStart = query->value(QStringLiteral("block_start")).toInt();
	session.blockEnd = query->value(QStringLiteral("block_end")).toInt();
	session.blockMarkers = query->value(QStringLiteral("block_markers")).toInt() != 0;
	session.blockHash = query->value(QStringLiteral("block_hash")).toString();
	session.order = query->value(QStringLiteral("session_order")).toInt();
	session.editorSettings = query->value(QStringLiteral("editor_settings")).toByteArray();
	return session;
}

QStringList TextCacheService::sessionIds() const {
	QStringList result;

	auto* db = d->connection();
	if (!db) {
		return result;
	}

	auto reader = db->executeQuery(QStringLiteral(
		"SELECT id FROM sessions ORDER BY updated_at DESC, id ASC"));
	if (!reader) {
		qWarning() << "TextCacheService: cannot read sessions:" << db->lastError();
		return result;
	}

	while (reader->next()) {
		const QString id = reader->value(QStringLiteral("id")).toString();
		if (!id.isEmpty()) {
			result.append(id);
		}
	}
	return result;
}

bool TextCacheService::removeSession(const QString& id) {
	if (id.isEmpty()) {
		return false;
	}

	auto* db = d->connection();
	if (!db) {
		return false;
	}

	// Сессия и её страницы удаляются вместе: иначе записи подкачки остались
	// бы без владельца.
	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		qWarning() << "TextCacheService: cannot begin transaction:"
			<< db->lastError();
		return false;
	}

	const auto failTransaction = [db, ownTransaction]() {
		if (ownTransaction) {
			db->rollback();
		}
		return false;
	};

	auto deleteSpill = db->prepare(spillDeleteSql());
	if (!deleteSpill) {
		return failTransaction();
	}
	deleteSpill->bindValue(QStringLiteral(":session_id"), id);
	if (!deleteSpill->exec()) {
		qWarning() << "TextCacheService: cannot remove session pages:"
			<< db->lastError();
		return failTransaction();
	}

	auto deleteSession = db->prepare(
		QStringLiteral("DELETE FROM sessions WHERE id = :id"));
	if (!deleteSession) {
		return failTransaction();
	}
	deleteSession->bindValue(QStringLiteral(":id"), id);
	if (!deleteSession->exec()) {
		qWarning() << "TextCacheService: cannot remove session:"
			<< db->lastError();
		return failTransaction();
	}

	if (ownTransaction && !db->commit()) {
		qWarning() << "TextCacheService: cannot commit transaction:"
			<< db->lastError();
		return false;
	}
	return true;
}

bool TextCacheService::recordRecentFile(const QString& path,
	const QString& title, QString* error) {
	if (path.trimmed().isEmpty()) {
		d->errorText = QStringLiteral("Пустой путь файла");
		if (error) {
			*error = d->errorText;
		}
		return false;
	}

	auto* db = d->connection();
	if (!db) {
		return d->fail(error, QStringLiteral("База text_editor недоступна"));
	}

	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO recent_files (path, title, opened_at) "
		"VALUES (:path, :title, :opened_at) "
		"ON CONFLICT(path) DO UPDATE SET title = excluded.title, "
		"opened_at = excluded.opened_at"));
	if (!statement) {
		return d->fail(error, QStringLiteral("Не удалось подготовить запись недавнего файла: %1")
			.arg(db->lastError()));
	}

	statement->bindValue(QStringLiteral(":path"), path);
	statement->bindValue(QStringLiteral(":title"),
		title.isEmpty() ? QFileInfo(path).fileName() : title);
	statement->bindValue(QStringLiteral(":opened_at"),
		QDateTime::currentMSecsSinceEpoch());
	if (!statement->exec()) {
		return d->fail(error, QStringLiteral("Не удалось записать недавний файл: %1")
			.arg(db->lastError()));
	}
	return true;
}

QList<TextRecentFile> TextCacheService::recentFiles(int limit,
	QString* error) const {
	QList<TextRecentFile> result;
	auto* db = d->connection();
	if (!db) {
		if (error) {
			*error = QStringLiteral("База text_editor недоступна");
		}
		return result;
	}

	const int bounded = qBound(1, limit, 200);
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT path, title, opened_at FROM recent_files "
		"ORDER BY opened_at DESC, path ASC LIMIT %1").arg(bounded));
	if (!reader) {
		if (error) {
			*error = QStringLiteral("Не удалось прочитать недавние файлы: %1")
				.arg(db->lastError());
		}
		return result;
	}

	while (reader->next()) {
		TextRecentFile file;
		file.path = reader->value(QStringLiteral("path")).toString();
		file.title = reader->value(QStringLiteral("title")).toString();
		file.openedAt = reader->value(QStringLiteral("opened_at")).toLongLong();
		if (!file.path.isEmpty()) {
			result.append(file);
		}
	}
	return result;
}

bool TextCacheService::replaceRecentFiles(const QList<TextRecentFile>& files,
	QString* error) {
	auto* db = d->connection();
	if (!db) {
		return d->fail(error, QStringLiteral("База text_editor недоступна"));
	}

	const bool ownTransaction = !db->inTransaction();
	if (ownTransaction && !db->beginTransaction()) {
		return d->fail(error, QStringLiteral("Не удалось начать транзакцию: %1")
			.arg(db->lastError()));
	}
	const auto failTransaction = [this, db, ownTransaction, error](
		const QString& message) {
		if (ownTransaction) {
			db->rollback();
		}
		return d->fail(error, message);
	};

	if (!db->execute(QStringLiteral("DELETE FROM recent_files"))) {
		return failTransaction(QStringLiteral(
			"Не удалось очистить недавние файлы: %1").arg(db->lastError()));
	}

	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO recent_files (path, title, opened_at) "
		"VALUES (:path, :title, :opened_at) "
		"ON CONFLICT(path) DO UPDATE SET title = excluded.title, "
		"opened_at = excluded.opened_at"));
	if (!insert) {
		return failTransaction(QStringLiteral(
			"Не удалось подготовить запись недавних файлов: %1")
			.arg(db->lastError()));
	}

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	for (int index = 0; index < files.size(); index++) {
		const QString path = files.at(index).path.trimmed();
		if (path.isEmpty()) {
			continue;
		}
		insert->reset();
		insert->clearBindings();
		insert->bindValue(QStringLiteral(":path"), path);
		insert->bindValue(QStringLiteral(":title"),
			files.at(index).title.isEmpty()
				? QFileInfo(path).fileName() : files.at(index).title);
		insert->bindValue(QStringLiteral(":opened_at"), now - index);
		if (!insert->exec()) {
			return failTransaction(QStringLiteral(
				"Не удалось записать недавний файл «%1»: %2")
				.arg(path, db->lastError()));
		}
	}

	if (ownTransaction && !db->commit()) {
		return d->fail(error, QStringLiteral("Не удалось сохранить список: %1")
			.arg(db->lastError()));
	}
	return true;
}

bool TextCacheService::clearRecentFiles(QString* error) {
	auto* db = d->connection();
	if (!db) {
		return d->fail(error, QStringLiteral("База text_editor недоступна"));
	}
	if (!db->execute(QStringLiteral("DELETE FROM recent_files"))) {
		return d->fail(error, QStringLiteral(
			"Не удалось очистить недавние файлы: %1").arg(db->lastError()));
	}
	return true;
}

void TextCacheService::clearSessions() {
	auto* db = d->connection();
	if (!db) {
		return;
	}

	if (!db->execute(QStringLiteral("DELETE FROM spill"))) {
		qWarning() << "TextCacheService: cannot clear spill:" << db->lastError();
	}
	if (!db->execute(QStringLiteral("DELETE FROM sessions"))) {
		qWarning() << "TextCacheService: cannot clear sessions:" << db->lastError();
	}
}

QString TextCacheService::lastError() const {
	return d->errorText;
}
