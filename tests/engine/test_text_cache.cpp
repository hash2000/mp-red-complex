#include "test_command.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/TextEditorModule/services/block_link_registry.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Libs/DataStream/paged_text/paged_document_buffer.h"
#include "Libs/DataStream/paged_text/paged_edit_history.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/DataStream/paged_text/paged_file_indexer.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/i_text_buffer_storage.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Resources/resources.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <memory>
#include <vector>

namespace {

QString configurationsDirectory() {
	return QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR);
}

bool writeTestFile(const QString& path, const QByteArray& data) {
	QFile file(path);
	return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

/// Реестр сервисов с одним хранилищем буферов: CommandContext берёт его
/// через commandController()->services().
class TextCacheTestServices : public ServicesRegistry {
public:
	void addStorage(std::unique_ptr<ITextBufferStorage> storage) {
		registerService<ITextBufferStorage>(std::move(storage));
	}

	/// Документ ищет конкретный сервис (сессии автовосстановления), а не
	/// только интерфейс движка.
	void addCacheFactory(DatabasesService* databases,
		std::shared_ptr<CommandContext> context) {
		registerFactory<TextCacheService>([databases, context] {
			return std::make_unique<TextCacheService>(databases, context);
		});
	}

	void addBlockLinks() {
		registerFactory<BlockLinkRegistry>([] {
			return std::make_unique<BlockLinkRegistry>();
		});
	}
};

/// Контроллер без команд: нужен глобальный контекст и реестр сервисов.
class TextCacheTestController : public CommandController {
public:
	explicit TextCacheTestController(Resources* resources)
		: CommandController(resources) {
	}

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return &registry;
	}

	TextCacheTestServices& serviceRegistry() {
		return registry;
	}

private:
	void initContext() override {
	}

	mutable TextCacheTestServices registry;
};

/// Объявляет тип базы `text_editor` с миграцией из эталонной конфигурации.
/// Контексты сохраняются в keepAlive: CommandController хранит слабые ссылки.
bool prepareTextEditorType(TextCacheTestController& controller,
	std::vector<std::shared_ptr<CommandContext>>& keepAlive, QString* error) {
	const QDir migrationsDir(QDir(configurationsDirectory())
		.filePath(QStringLiteral("database_types/migrations/text_editor")));

	const auto readSql = [&migrationsDir](const QString& fileName,
		QString* text) {
		QFile file(migrationsDir.filePath(fileName));
		if (!file.open(QIODevice::ReadOnly)) {
			return false;
		}
		*text = QString::fromUtf8(file.readAll());
		return !text->isEmpty();
	};

	QVariantList migrations;
	const auto addMigration = [&readSql, &migrations](qint64 version,
		const QString& description, const QString& upName,
		const QString& downName, QString* error) {
		QString up;
		QString down;
		if (!readSql(upName, &up) || !readSql(downName, &down)) {
			if (error) {
				*error = QStringLiteral(
					"Не найдены SQL-миграции text_editor в эталонной конфигурации");
			}
			return false;
		}

		QVariantMap migration;
		migration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(version));
		migration.insert(QStringLiteral("description"), description);
		migration.insert(QStringLiteral("up"), up);
		migration.insert(QStringLiteral("down"), down);
		migrations.append(migration);
		return true;
	};

	if (!addMigration(20261207120000LL, QStringLiteral("Initialize database"),
		QStringLiteral("20261207120000-up-Initialize-database.sql"),
		QStringLiteral("20261207120000-down.sql"), error)
		|| !addMigration(20261209120000LL, QStringLiteral("Add recent files"),
			QStringLiteral("20261209120000-up-Add-recent-files.sql"),
			QStringLiteral("20261209120000-down.sql"), error)
		|| !addMigration(20261210120000LL, QStringLiteral("Add block links"),
			QStringLiteral("20261210120000-up-Add-block-links.sql"),
			QStringLiteral("20261210120000-down.sql"), error)
		|| !addMigration(20261211120000LL, QStringLiteral("Add session order"),
			QStringLiteral("20261211120000-up-Add-session-order.sql"),
			QStringLiteral("20261211120000-down.sql"), error)
		|| !addMigration(20261212120000LL, QStringLiteral("Add editor settings"),
			QStringLiteral("20261212120000-up-Add-editor-settings.sql"),
			QStringLiteral("20261212120000-down.sql"), error)) {
		return false;
	}

	auto database = controller.globalContext()->createScopedContext(
		QStringLiteral("database"));
	auto types = database->createScopedContext(QStringLiteral("types"));
	auto context = types->createScopedContext(QStringLiteral("text_editor"));
	keepAlive.push_back(database);
	keepAlive.push_back(types);
	keepAlive.push_back(context);

	context->setVariable(QStringLiteral("description"),
		QStringLiteral("Кеш текстовых редакторов, история правок и буферы"));
	context->setVariable(QStringLiteral("encrypted"), false);
	context->setVariable(QStringLiteral("migrations"), migrations);
	context->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	context->setVariable(QStringLiteral("wal.maxSizeMb"), 20);
	return true;
}

/// Окружение теста базы: временный профиль с типом `text_editor`.
struct TextCacheDatabase {
	QTemporaryDir directory;
	std::unique_ptr<Resources> resources;
	std::unique_ptr<TextCacheTestController> controller;
	std::vector<std::shared_ptr<CommandContext>> keepAlive;
	std::unique_ptr<DatabasesService> databases;
	std::unique_ptr<TextCacheService> cache;

	TextCacheDatabase() = default;
	TextCacheDatabase(const TextCacheDatabase&) = delete;
	TextCacheDatabase& operator=(const TextCacheDatabase&) = delete;

	bool open(QString* error) {
		if (!directory.isValid()) {
			if (error) {
				*error = QStringLiteral("Не создан временный каталог профиля");
			}
			return false;
		}

		resources = std::make_unique<Resources>();
		resources->Directories.set(QStringLiteral("path.profile"),
			QDir(directory.path()));
		resources->Directories.set(QStringLiteral("path.databases"),
			QDir(directory.path()).filePath(QStringLiteral("data")));
		resources->Directories.set(QStringLiteral("path.configurations"),
			QDir(configurationsDirectory()));

		controller = std::make_unique<TextCacheTestController>(resources.get());
		if (!prepareTextEditorType(*controller, keepAlive, error)) {
			return false;
		}

		databases = std::make_unique<DatabasesService>(resources.get(),
			controller->globalContext());
		cache = std::make_unique<TextCacheService>(databases.get(),
			controller->globalContext());

		// Хранилище буферов для CommandContext::setBuffer.
		controller->serviceRegistry().addStorage(
			std::make_unique<TextCacheService>(databases.get(),
				controller->globalContext()));
		// Тот же сервис по конкретному типу — для PagedTextDocument.
		controller->serviceRegistry().addCacheFactory(databases.get(),
			controller->globalContext());
		controller->serviceRegistry().addBlockLinks();
		return true;
	}
};

} // namespace

void TestEngine::testTextCache_BufferStateRoundTrip() {
	// Given: файл на три страницы модели
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QString path = directory.filePath(QStringLiteral("big.txt"));

	QByteArray data;
	for (int line = 0; line < 5000; line++) {
		data += QByteArray("line ") + QByteArray::number(line) + "\r\n";
	}
	QVERIFY(writeTestFile(path, data));

	const PagedIndexResult indexed = indexPagedFile(path, nullptr);
	QVERIFY2(indexed.ok, qPrintable(indexed.error));

	PagedDocumentBuffer source;
	source.reset(path, QByteArray("UTF-8"), indexed.lineStarts,
		indexed.fileSize, indexed.maxLineLength);
	QCOMPARE(source.pageCount(), 3);

	// When: правится одна строка и состояние собирается/восстанавливается
	QVERIFY(source.replace(1, 0, 1, 5, QStringLiteral("edited")));
	const QByteArray state = source.exportState();
	QVERIFY(!state.isEmpty());

	PagedDocumentBuffer restored;
	QString error;
	QVERIFY2(restored.importState(state, &error), qPrintable(error));

	// Then: структура, правка и факты файла восстановлены
	QCOMPARE(restored.path(), path);
	QCOMPARE(restored.encodingName(), QByteArray("UTF-8"));
	QCOMPARE(restored.sourceFileSize(), indexed.fileSize);
	QCOMPARE(restored.pageCount(), source.pageCount());
	QCOMPARE(restored.lineCount(), source.lineCount());
	QCOMPARE(restored.dirtyPageCount(), 1);
	QVERIFY(restored.hasChanges());
	QCOMPARE(restored.lineAt(1), QStringLiteral("edited1"));
	QCOMPARE(restored.lineAt(0), source.lineAt(0));
	QCOMPARE(restored.lineAt(2200), source.lineAt(2200));
	QCOMPARE(restored.spillFilePath(), QString());
}

void TestEngine::testTextCache_BufferStateKeepsDirtyPages() {
	// Given: документ без файла, изменённая страница выгружена в подкачку
	PagedDocumentBuffer source;
	source.resetEmpty(QByteArray("UTF-8"));
	QVERIFY(source.replace(0, 0, 0, 0, QStringLiteral("one\ntwo\nthree")));

	// Нулевой предел памяти заставляет выгрузить страницу в хранилище.
	source.setMemoryBudget(1);
	QCOMPARE(source.bufferedBytes(), 0);
	QVERIFY(source.spilledPageCount() >= 1);
	QVERIFY(!source.spillFilePath().isEmpty());

	// When
	const QByteArray state = source.exportState();
	QVERIFY(!state.isEmpty());

	PagedDocumentBuffer restored;
	QString error;
	QVERIFY2(restored.importState(state, &error), qPrintable(error));

	// Then: текст изменённой страницы восстановлен из состояния
	QVERIFY(!restored.hasFile());
	QCOMPARE(restored.lineCount(), 3);
	QCOMPARE(restored.lineAt(0), QStringLiteral("one"));
	QCOMPARE(restored.lineAt(1), QStringLiteral("two"));
	QCOMPARE(restored.lineAt(2), QStringLiteral("three"));
	QVERIFY(restored.hasChanges());
}

void TestEngine::testTextCache_BufferStateRejectsCorruption() {
	PagedDocumentBuffer buffer;
	buffer.resetEmpty(QByteArray("UTF-8"));

	QString error;
	QVERIFY(!buffer.importState(QByteArray(), &error));
	QVERIFY(!error.isEmpty());

	QVERIFY(!buffer.importState(QByteArray("definitely not a buffer state"), &error));

	// Правильная сигнатура, но несовместимая версия формата.
	QByteArray wrongVersion;
	{
		QDataStream out(&wrongVersion, QIODevice::WriteOnly);
		out << QByteArray("PTBS") << static_cast<qint32>(99);
	}
	QVERIFY(!buffer.importState(wrongVersion, &error));

	// Обрезанное состояние.
	const QByteArray state = buffer.exportState();
	QVERIFY(!state.isEmpty());
	QVERIFY(!buffer.importState(state.left(state.size() / 3), &error));

	// После отказов модель остаётся рабочей.
	QCOMPARE(buffer.lineCount(), 1);
	QCOMPARE(buffer.lineAt(0), QString());
}

void TestEngine::testTextCache_HistoryStateRoundTrip() {
	// Given: две правки одного документа
	PagedDocumentBuffer buffer;
	buffer.resetEmpty(QByteArray("UTF-8"));

	PagedEditHistory history;

	PagedEditRecord first;
	first.before.append({ 0, buffer.pageSnapshot(0) });
	QVERIFY(buffer.replace(0, 0, 0, 0, QStringLiteral("hello")));
	first.after.append({ 0, buffer.pageSnapshot(0) });
	first.cursorBefore = PagedCursorState{ 0, 0, 0, 0 };
	first.cursorAfter = PagedCursorState{ 0, 5, 0, 5 };
	first.mergeKind = 1;
	first.stamp = 1000;
	QVERIFY(history.push(first, false));

	PagedEditRecord second;
	second.before.append({ 0, buffer.pageSnapshot(0) });
	QVERIFY(buffer.replace(0, 5, 0, 5, QStringLiteral("\nworld")));
	second.after.append({ 0, buffer.pageSnapshot(0) });
	second.cursorBefore = PagedCursorState{ 0, 5, 0, 5 };
	second.cursorAfter = PagedCursorState{ 1, 5, 1, 5 };
	second.mergeKind = 1;
	second.stamp = 2000;
	QVERIFY(history.push(second, false));

	// When
	const QByteArray state = history.exportState();
	QVERIFY(!state.isEmpty());

	PagedEditHistory restored;
	QString error;
	QVERIFY2(restored.importState(state, &error), qPrintable(error));

	// Then: стеки и снимки восстановлены
	QCOMPARE(restored.undoCount(), 2);
	QVERIFY(restored.canUndo());
	QVERIFY(!restored.canRedo());

	// Порченое состояние не меняет историю.
	QVERIFY(!restored.importState(QByteArray("broken"), &error));
	QCOMPARE(restored.undoCount(), 2);

	PagedEditRecord taken;
	QVERIFY(restored.takeUndo(taken));
	QVERIFY(restored.canRedo());
	QCOMPARE(taken.mergeKind, 1);
	QCOMPARE(taken.stamp, qint64(2000));
	QCOMPARE(taken.cursorAfter.line, 1);
	QCOMPARE(taken.cursorAfter.column, 5);
	QCOMPARE(taken.after.size(), 1);
	QCOMPARE(taken.after.first().first, 0);
	QVERIFY(taken.after.first().second.dirty);
	QCOMPARE(taken.after.first().second.lines,
		QStringList({ QStringLiteral("hello"), QStringLiteral("world") }));

	QVERIFY(restored.takeUndo(taken));
	QCOMPARE(taken.after.first().second.lines,
		QStringList({ QStringLiteral("hello") }));

	// Повтор возвращает записи обратно.
	QVERIFY(restored.takeRedo(taken));
	QCOMPARE(taken.after.first().second.lines,
		QStringList({ QStringLiteral("hello") }));
	QVERIFY(restored.canUndo());
	QCOMPARE(restored.undoCount(), 1);
}

void TestEngine::testTextCache_DatabaseSpillAndSessions() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));
	QVERIFY2(database.cache->isDatabaseAvailable(),
		qPrintable(database.cache->lastError()));
	QCOMPARE(database.cache->defaultBufferStorage(), QStringLiteral("database"));

	// When: страница выгружается в базу
	auto store = database.cache->createSpillStore(QStringLiteral("session-1"));
	QVERIFY(store);
	QVERIFY(store->isValid());
	QCOMPARE(store->description(), QStringLiteral("text_editor:session-1"));

	qint64 token = -1;
	QVERIFY(store->write({ QStringLiteral("first"), QStringLiteral("second") },
		token));
	QVERIFY(token > 0);

	QStringList lines;
	QVERIFY(store->read(token, lines));
	QCOMPARE(lines, QStringList({ QStringLiteral("first"),
		QStringLiteral("second") }));

	// Чужая сессия тех же записей не видит: кеш разделён по session_id.
	auto otherStore = database.cache->createSpillStore(QStringLiteral("session-2"));
	QVERIFY(otherStore);
	QVERIFY(!otherStore->read(token, lines));

	// When: состояние сессии сохраняется
	TextCacheSession session;
	session.id = QStringLiteral("session-1");
	session.path = QStringLiteral("C:/docs/a.txt");
	session.encoding = QStringLiteral("UTF-8");
	session.title = QStringLiteral("a.txt");
	session.modified = true;
	session.bufferState = QByteArray("buffer-state");
	session.historyState = QByteArray("history-state");
	session.extraCursors = QByteArray("cursors");
	session.cursorLine = 3;
	session.cursorColumn = 7;
	session.anchorLine = 3;
	session.anchorColumn = 1;
	session.scroll = 42;
	session.blockParent = QStringLiteral(".documents.parent");
	session.blockStart = 5;
	session.blockEnd = 9;
	session.blockMarkers = true;
	session.blockHash = QStringLiteral("abc123");
	session.order = 7;
	session.editorSettings = QByteArray("{\"language\":\"css\"}");
	QVERIFY2(database.cache->saveSession(session, &error), qPrintable(error));

	TextCacheSession second;
	second.id = QStringLiteral("session-2");
	second.path = QStringLiteral("C:/docs/b.txt");
	QVERIFY2(database.cache->saveSession(second, &error), qPrintable(error));

	// Then: сессия читается обратно целиком
	const auto loaded = database.cache->loadSession(QStringLiteral("session-1"),
		&error);
	QVERIFY(loaded);
	QCOMPARE(loaded->id, QStringLiteral("session-1"));
	QCOMPARE(loaded->path, QStringLiteral("C:/docs/a.txt"));
	QCOMPARE(loaded->title, QStringLiteral("a.txt"));
	QVERIFY(loaded->modified);
	QCOMPARE(loaded->bufferState, QByteArray("buffer-state"));
	QCOMPARE(loaded->historyState, QByteArray("history-state"));
	QCOMPARE(loaded->extraCursors, QByteArray("cursors"));
	QCOMPARE(loaded->cursorLine, 3);
	QCOMPARE(loaded->cursorColumn, 7);
	QCOMPARE(loaded->anchorLine, 3);
	QCOMPARE(loaded->anchorColumn, 1);
	QCOMPARE(loaded->scroll, 42);
	QCOMPARE(loaded->blockParent, QStringLiteral(".documents.parent"));
	QCOMPARE(loaded->blockStart, 5);
	QCOMPARE(loaded->blockEnd, 9);
	QVERIFY(loaded->blockMarkers);
	QCOMPARE(loaded->blockHash, QStringLiteral("abc123"));
	QCOMPARE(loaded->order, 7);
	QCOMPARE(loaded->editorSettings, QByteArray("{\"language\":\"css\"}"));

	QCOMPARE(static_cast<int>(database.cache->sessionIds().size()), 2);
	QVERIFY(!database.cache->loadSession(QStringLiteral("missing")));

	// Удаление одной сессии не трогает записи другой.
	QVERIFY(database.cache->removeSession(QStringLiteral("session-2")));
	QVERIFY(!database.cache->loadSession(QStringLiteral("session-2")));
	QVERIFY(database.cache->loadSession(QStringLiteral("session-1")));
	QVERIFY(store->read(token, lines));

	// Освобождение хранилища удаляет только выгруженные страницы сессии.
	database.cache->releaseSpillStore(QStringLiteral("session-1"));
	QVERIFY(!store->read(token, lines));
	QVERIFY(database.cache->loadSession(QStringLiteral("session-1")));

	// Сброс кеша удаляет всё.
	database.cache->clearSessions();
	QVERIFY(database.cache->sessionIds().isEmpty());

	// Переменная конфигурации переключает хранилище на временный файл.
	database.controller->globalContext()->setVariable(
		QStringLiteral("database.types.text_editor.buffer.storage"),
		QStringLiteral("temp"));
	QCOMPARE(database.cache->defaultBufferStorage(), QStringLiteral("temp"));
	QVERIFY(database.cache->isDatabaseAvailable());
}

void TestEngine::testTextCache_CommandContextBufferStorage() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	auto context = database.controller->globalContext();
	auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("one\ntwo"));

	// When: буфер создаётся с хранилищем в базе
	QVERIFY(context->setBuffer(QStringLiteral("doc"), buffer,
		CommandContext::BufferStorage::Database));

	// Then: модель получила хранилище базы, а не временный файл
	QCOMPARE(buffer->spillFilePath(), QStringLiteral("text_editor:doc"));
	QVERIFY(buffer->document()->hasExternalSpillStore());

	// Перечитывание файла не сбрасывает внешнее хранилище: кеш не теряется.
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QString path = directory.filePath(QStringLiteral("doc.txt"));
	QVERIFY(writeTestFile(path, QByteArray("alpha\nbeta\n")));
	QVERIFY2(buffer->loadFile(path, QStringLiteral("UTF-8"), &error),
		qPrintable(error));
	QVERIFY(buffer->document()->hasExternalSpillStore());
	QCOMPARE(buffer->spillFilePath(), QStringLiteral("text_editor:doc"));

	// Temporary оставляет временный файл и не обращается к базе.
	auto temporary = std::make_shared<ContextBuffer>(QStringLiteral("x"));
	QVERIFY(context->setBuffer(QStringLiteral("temp-doc"), temporary,
		CommandContext::BufferStorage::Temporary));
	QVERIFY(temporary->spillFilePath().isEmpty());
	QVERIFY(!temporary->document()->hasExternalSpillStore());

	// Default берёт режим из конфигурации модуля.
	database.controller->globalContext()->setVariable(
		QStringLiteral("database.types.text_editor.buffer.storage"),
		QStringLiteral("temp"));
	auto defaultBuffer = std::make_shared<ContextBuffer>(QStringLiteral("y"));
	QVERIFY(context->setBuffer(QStringLiteral("default-doc"), defaultBuffer));
	QVERIFY(defaultBuffer->spillFilePath().isEmpty());

	database.controller->globalContext()->setVariable(
		QStringLiteral("database.types.text_editor.buffer.storage"),
		QStringLiteral("database"));
	auto databaseBuffer = std::make_shared<ContextBuffer>(QStringLiteral("z"));
	QVERIFY(context->setBuffer(QStringLiteral("db-doc"), databaseBuffer));
	QCOMPARE(databaseBuffer->spillFilePath(), QStringLiteral("text_editor:db-doc"));
}

void TestEngine::testTextCache_EditorStateRoundTrip() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	// Состояние реального редактора (страницы + история undo) переживает
	// запись в базу и восстанавливается в новом редакторе.
	PagedTextEditor source;
	source.setText(QStringLiteral("one\ntwo"));
	source.setCursorPosition(0, 0);
	QVERIFY(source.insertText(QStringLiteral("zero\n")));

	TextCacheSession session;
	session.id = QStringLiteral("editor-session");
	session.bufferState = source.exportBufferState();
	session.historyState = source.exportHistoryState();
	QVERIFY2(database.cache->saveSession(session, &error), qPrintable(error));

	const auto loaded = database.cache->loadSession(session.id, &error);
	QVERIFY2(loaded.has_value(), qPrintable(error));

	PagedTextEditor restored;
	QVERIFY2(restored.restoreCachedState(loaded->bufferState,
		loaded->historyState, &error), qPrintable(error));
	QCOMPARE(restored.text(), source.text());
	QVERIFY(restored.canUndo());
	QVERIFY(restored.undo());
	QCOMPARE(restored.text(), QStringLiteral("one\ntwo"));
}

void TestEngine::testTextCache_RecentFiles() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	QVERIFY2(database.cache->recordRecentFile(QStringLiteral("/tmp/a.txt"),
		QStringLiteral("a.txt"), &error), qPrintable(error));
	QVERIFY2(database.cache->recordRecentFile(QStringLiteral("/tmp/b.txt"),
		QStringLiteral("b.txt"), &error), qPrintable(error));
	QTest::qWait(2);
	QVERIFY2(database.cache->recordRecentFile(QStringLiteral("/tmp/a.txt"),
		QStringLiteral("a.txt"), &error), qPrintable(error));

	const auto files = database.cache->recentFiles(10, &error);
	QVERIFY2(files.size() >= 2, qPrintable(error));
	QCOMPARE(files.first().path, QStringLiteral("/tmp/a.txt"));
	QCOMPARE(files.at(1).path, QStringLiteral("/tmp/b.txt"));

	// Редактор списка сохраняет его целиком, сохраняя порядок строк.
	const QList<TextRecentFile> replacement = {
		{ QStringLiteral("/tmp/c.txt"), QStringLiteral("c.txt"), 0 },
		{ QStringLiteral("/tmp/d.txt"), QStringLiteral("d.txt"), 0 },
	};
	QVERIFY2(database.cache->replaceRecentFiles(replacement, &error),
		qPrintable(error));
	const auto replaced = database.cache->recentFiles(10, &error);
	QCOMPARE(replaced.size(), 2);
	QCOMPARE(replaced.first().path, QStringLiteral("/tmp/c.txt"));
	QCOMPARE(replaced.at(1).path, QStringLiteral("/tmp/d.txt"));
	QVERIFY2(database.cache->clearRecentFiles(&error), qPrintable(error));
	QVERIFY(database.cache->recentFiles(10, &error).isEmpty());
}

void TestEngine::testTextCache_CleanDocumentDoesNotRestore() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	const QString sessionId = QStringLiteral("clean-block-session");
	database.cache->removeSession(sessionId);

	auto context = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("clean-block"));
	QVERIFY(context->setVariable(QStringLiteral("text.session"), sessionId));
	QVERIFY(context->setVariable(QStringLiteral("data"),
		QStringLiteral("block contents")));

	auto document = std::make_unique<PagedTextDocument>();
	document->setContext(context);
	QVERIFY(!document->isModified());
	QCOMPARE(document->editor()->text(), QStringLiteral("block contents"));

	// Вручную закрытый чистый редактор не должен оставлять сессию.
	document.reset();
	QVERIFY(!database.cache->loadSession(sessionId, &error).has_value());
}

void TestEngine::testTextCache_LinkedBlockSavesIntoParent() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	auto parentContext = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("linked-parent"));
	auto parent = std::make_unique<PagedTextDocument>();
	parent->setContext(parentContext);
	parent->editor()->setText(QStringLiteral("a\n{\nold\n}\nb"));

	const QString blockText = QStringLiteral("{\nold\n}");
	const auto hashOf = [](const QString& text) {
		return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),
			QCryptographicHash::Sha256).toHex());
	};

	auto blockContext = parentContext->createScopedContext(
		QStringLiteral("linked-block"));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.parent"),
		parentContext->nameSpace()));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.start"),
		QStringLiteral("1")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.end"),
		QStringLiteral("3")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.markers"),
		QStringLiteral("1")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.hash"),
		hashOf(blockText)));
	QVERIFY(blockContext->setVariable(QStringLiteral("data"), blockText));

	auto block = std::make_unique<PagedTextDocument>();
	block->setContext(blockContext);
	block->editor()->selectAll();
	QVERIFY(block->editor()->insertText(QStringLiteral("{\nnew\n}")));
	QVERIFY(block->save());
	QCOMPARE(parent->editor()->text(), QStringLiteral("a\n{\nnew\n}\nb"));
	QVERIFY(parent->isModified());
	QVERIFY(!block->isModified());

	// Родитель изменился выше блока: прежний диапазон больше не совпадает,
	// сохранять блок в него нельзя.
	parent->editor()->setCursorPosition(0, 0);
	QVERIFY(parent->editor()->insertText(QStringLiteral("X\n")));
	const QString before = parent->editor()->text();
	QVERIFY(!block->save());
	QCOMPARE(parent->editor()->text(), before);
}

void TestEngine::testTextCache_LinkedBlockInnerOnly() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	auto parentContext = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("linked-inner-parent"));
	auto parent = std::make_unique<PagedTextDocument>();
	parent->setContext(parentContext);
	parent->editor()->setText(QStringLiteral("a\n{\nold\n}\nb"));

	auto blockContext = parentContext->createScopedContext(
		QStringLiteral("linked-inner-block"));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.parent"),
		parentContext->nameSpace()));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.start"),
		QStringLiteral("1")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.end"),
		QStringLiteral("3")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.markers"),
		QStringLiteral("0")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.hash"),
		QString::fromLatin1(QCryptographicHash::hash(QByteArray("old"),
			QCryptographicHash::Sha256).toHex())));
	QVERIFY(blockContext->setVariable(QStringLiteral("data"),
		QStringLiteral("old")));

	auto block = std::make_unique<PagedTextDocument>();
	block->setContext(blockContext);
	block->editor()->selectAll();
	QVERIFY(block->editor()->insertText(QStringLiteral("new\nmore")));
	QVERIFY(block->save());
	QCOMPARE(parent->editor()->text(), QStringLiteral("a\n{\nnew\nmore\n}\nb"));
}

void TestEngine::testTextCache_LinkedBlockWaitsForParent() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	const QString parentSession = QStringLiteral(".documents.late-parent");
	auto blockContext = database.controller->globalContext()->createScopedContext(
		QStringLiteral("late-block"));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.parent"),
		parentSession));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.start"),
		QStringLiteral("1")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.end"),
		QStringLiteral("3")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.markers"),
		QStringLiteral("1")));
	QVERIFY(blockContext->setVariable(QStringLiteral("block.hash"),
		QString::fromLatin1(QCryptographicHash::hash(
			QByteArray("{\nold\n}"), QCryptographicHash::Sha256).toHex())));
	QVERIFY(blockContext->setVariable(QStringLiteral("data"),
		QStringLiteral("{\nold\n}")));

	auto block = std::make_unique<PagedTextDocument>();
	block->setContext(blockContext);
	block->editor()->selectAll();
	QVERIFY(block->editor()->insertText(QStringLiteral("{\nnew\n}")));

	// Родитель восстанавливается позже блока: связь появляется по сигналу.
	auto parentContext = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("late-parent"));
	auto parent = std::make_unique<PagedTextDocument>();
	parent->setContext(parentContext);
	parent->editor()->setText(QStringLiteral("a\n{\nold\n}\nb"));
	QCOMPARE(parentContext->nameSpace(), parentSession);

	QVERIFY(block->save());
	QCOMPARE(parent->editor()->text(), QStringLiteral("a\n{\nnew\n}\nb"));
}

void TestEngine::testTextCache_DocumentAutosaveRestore() {
	TextCacheDatabase database;
	QString error;
	QVERIFY2(database.open(&error), qPrintable(error));

	const QString sessionId = QStringLiteral(".documents.cache-doc");
	auto firstContext = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("cache-doc"));

	auto first = std::make_unique<PagedTextDocument>();
	first->setContext(firstContext);
	first->editor()->setText(QStringLiteral("one\ntwo"));
	first->editor()->setCursorPosition(0, 0);
	QVERIFY(first->editor()->insertText(QStringLiteral("zero\n")));
	QVERIFY(first->editor()->isModified());

	// Закрытие документа сохраняет сессию (таймер автосохранения может ещё
	// не сработать); затем её читает другой документ с тем же id сессии.
	first.reset();

	const auto loaded = database.cache->loadSession(sessionId, &error);
	QVERIFY2(loaded.has_value(), qPrintable(error));
	QVERIFY(!loaded->bufferState.isEmpty());
	QVERIFY(!loaded->historyState.isEmpty());

	auto secondContext = database.controller->globalContext()->createDocumentContext(
		QStringLiteral("restored-cache-doc"));
	QVERIFY(secondContext->setVariable(QStringLiteral("text.session"), sessionId));
	auto second = std::make_unique<PagedTextDocument>();
	second->setContext(secondContext);

	QCOMPARE(second->editor()->text(), QStringLiteral("zero\none\ntwo"));
	QVERIFY(second->editor()->canUndo());
	QVERIFY(second->editor()->undo());
	QCOMPARE(second->editor()->text(), QStringLiteral("one\ntwo"));
}
