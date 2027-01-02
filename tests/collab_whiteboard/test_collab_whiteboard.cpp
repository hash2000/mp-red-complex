#include <QtTest/QtTest>

#include "Libs/ChatWidgets/chat_widget.h"
#include "Content/CollabModule/documents/collab_chat_document.h"
#include "Content/CollabModule/documents/collab_whiteboard_document.h"
#include "Content/CollabModule/services/board_recent_files_service.h"
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "basewidgets/test_language_database.h"
#include "Content/CollabModule/storage/board_buffer_storage.h"
#include "Content/CollabModule/storage/board_database_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/view/board_view.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/resources.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPushButton>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

namespace {

/// Минимальный контроллер для теста: нужен только globalContext().
class TestCommandController final : public CommandController {
public:
	using CommandController::CommandController;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

} // namespace

class TestCollabWhiteboard : public QObject {
	Q_OBJECT

private slots:
	void bufferStorageRoundTrip();
	void documentBufferLifecycle();
	void documentModifiedTracksRevision();
	void databaseFileIdentity();
	void databaseStorageRoundTrip();
	void documentStoresTitleAndView();
	void propertiesEditorReflectsSelection();
	void chatMessageExternalEditorUsesDataBufferAndMarkdown();
};

void TestCollabWhiteboard::databaseStorageRoundTrip() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"),
		QDir(directory.path()));
	TestCommandController controller(&resources);
	auto global = controller.globalContext();
	auto database = global->createScopedContext(QStringLiteral("database"));
	auto types = database->createScopedContext(QStringLiteral("types"));
	auto boardType = types->createScopedContext(QStringLiteral("board"));
	boardType->setVariable(QStringLiteral("description"), QStringLiteral("test"));
	boardType->setVariable(QStringLiteral("encrypted"), false);
	boardType->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	boardType->setVariable(QStringLiteral("wal.maxSizeMb"), 20);

	QVariantMap migration;
	migration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(
		20261214120000LL));
	migration.insert(QStringLiteral("description"), QStringLiteral("test schema"));
	migration.insert(QStringLiteral("up"), QStringLiteral(
		"CREATE TABLE IF NOT EXISTS board_state ("
		"id INTEGER PRIMARY KEY CHECK (id = 1), state TEXT NOT NULL DEFAULT '{}',"
		"updated_at INTEGER NOT NULL DEFAULT 0);"
		"CREATE TABLE IF NOT EXISTS board_recent ("
		"path TEXT PRIMARY KEY, title TEXT NOT NULL DEFAULT '',"
		"opened_at INTEGER NOT NULL DEFAULT 0);"));
	migration.insert(QStringLiteral("down"), QStringLiteral(
		"DROP TABLE IF EXISTS board_recent; DROP TABLE IF EXISTS board_state;"));
	boardType->setVariable(QStringLiteral("migrations"),
		QVariantList{ migration });

	DatabasesService service(&resources, global);
	const QString path = directory.filePath(QStringLiteral("board.db"));
	Board board;
	auto* card = board.addTextCard(QRectF(0.0, 0.0, 140.0, 70.0),
		QStringLiteral("база"));
	QVERIFY(card != nullptr);
	const QByteArray data = QJsonDocument(board.toJson()).toJson(
		QJsonDocument::Compact);

	BoardDatabaseStorage storage(&service, path);
	QString error;
	QVERIFY2(storage.save(data, &error), qPrintable(error));
	QVERIFY(BoardDatabaseStorage::isBoardFile(path, &error));
	const auto loaded = storage.load(&error);
	QVERIFY2(loaded.has_value(), qPrintable(error));
	QCOMPARE(*loaded, data);

	BoardRecentFilesService recent(&service);
	QVERIFY2(recent.record(path, QStringLiteral("Доска"), &error),
		qPrintable(error));
	const auto items = recent.recent(5, &error);
	QVERIFY2(error.isEmpty(), qPrintable(error));
	QCOMPARE(items.size(), 1);
	QCOMPARE(items.first().path, QFileInfo(path).absoluteFilePath());
	QCOMPARE(items.first().title, QStringLiteral("Доска"));

	service.closeDatabase(QStringLiteral("board"), path);
}

void TestCollabWhiteboard::bufferStorageRoundTrip() {
	auto context = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("board-storage-test"));
	Board board;
	auto* card = board.addTextCard(QRectF(0.0, 0.0, 100.0, 60.0),
		QStringLiteral("буфер"));
	QVERIFY(card != nullptr);

	const QByteArray data = QJsonDocument(board.toJson()).toJson(
		QJsonDocument::Compact);
	BoardBufferStorage storage(context, QStringLiteral("board"));
	QString error;
	QVERIFY2(storage.save(data, &error), qPrintable(error));
	QCOMPARE(storage.kind(), QStringLiteral("buffer"));
	QCOMPARE(storage.location(), QStringLiteral("board"));

	const auto loaded = storage.load(&error);
	QVERIFY2(loaded.has_value(), qPrintable(error));
	QCOMPARE(*loaded, data);
}

void TestCollabWhiteboard::documentBufferLifecycle() {
	CollabWhiteboardDocument document(nullptr, nullptr, nullptr);
	auto context = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("board-document-test"));
	document.setContext(context);

	QCOMPARE(document.board()->itemCount(), 0);
	QCOMPARE(document.title(), QStringLiteral("Без имени"));
	auto* card = document.board()->addTextCard(QRectF(0.0, 0.0, 120.0, 60.0),
		QStringLiteral("доска"));
	QVERIFY(card != nullptr);
	QVERIFY(document.isModified());

	QString error;
	QVERIFY2(document.saveToBuffer(QStringLiteral("board"), &error),
		qPrintable(error));
	QVERIFY(!document.isModified());
	QCOMPARE(document.title(), QStringLiteral("Буфер: board"));
	QVERIFY(context->hasBuffer(QStringLiteral("board")));

	document.newBoard();
	QCOMPARE(document.board()->itemCount(), 0);
	QVERIFY(!document.isModified());

	QVERIFY2(document.openBuffer(QStringLiteral("board")), "openBuffer failed");
	QCOMPARE(document.board()->itemCount(), 1);
	auto* restored = dynamic_cast<BoardTextCard*>(
		document.board()->items().front().get());
	QVERIFY(restored != nullptr);
	QCOMPARE(restored->text(), QStringLiteral("доска"));
	QVERIFY(!document.isModified());
}

void TestCollabWhiteboard::documentModifiedTracksRevision() {
	CollabWhiteboardDocument document(nullptr, nullptr, nullptr);
	auto context = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("board-revision-test"));
	document.setContext(context);
	document.newBoard();

	auto* card = document.board()->addTextCard(QRectF(0.0, 0.0, 120.0, 60.0));
	QVERIFY(card != nullptr);
	QVERIFY(document.isModified());

	QString error;
	QVERIFY2(document.saveToBuffer(QStringLiteral("board"), &error),
		qPrintable(error));
	QVERIFY(!document.isModified());

	// Выделение меняет сигнал changed, но не ревизию содержимого.
	document.board()->selectOnly(QList<BoardItem*>{ card });
	QVERIFY(!document.isModified());

	document.board()->moveSelection(QPointF(10.0, 10.0));
	QVERIFY(document.isModified());
}

void TestCollabWhiteboard::databaseFileIdentity() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const QString boardPath = directory.filePath(QStringLiteral("board.db"));
	{
		SQLiteConnection connection;
		QVERIFY(connection.open(QStringLiteral("file=%1;").arg(boardPath)));
		QVERIFY(connection.execute(QStringLiteral(
			"CREATE TABLE board_state (id INTEGER PRIMARY KEY, state TEXT)")));
		connection.close();
	}
	QString error;
	QVERIFY2(BoardDatabaseStorage::isBoardFile(boardPath, &error),
		qPrintable(error));

	const QString foreignPath = directory.filePath(QStringLiteral("foreign.db"));
	{
		SQLiteConnection connection;
		QVERIFY(connection.open(QStringLiteral("file=%1;").arg(foreignPath)));
		QVERIFY(connection.execute(QStringLiteral("CREATE TABLE other (id INTEGER)")));
		connection.close();
	}
	QVERIFY(!BoardDatabaseStorage::isBoardFile(foreignPath, &error));
	QVERIFY(!error.isEmpty());

	QVERIFY(!BoardDatabaseStorage::isBoardFile(
		directory.filePath(QStringLiteral("missing.db")), &error));
}

void TestCollabWhiteboard::documentStoresTitleAndView() {
	CollabWhiteboardDocument document(nullptr, nullptr, nullptr);
	auto context = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("board-view-test"));
	document.setContext(context);
	document.newBoard();
	document.setTitle(QStringLiteral("Моя доска"));
	QVERIFY(document.boardView() != nullptr);
	document.boardView()->setViewState(1.7, QPointF(12.0, 34.0));

	QString error;
	QVERIFY2(document.saveToBuffer(QStringLiteral("view"), &error),
		qPrintable(error));
	document.newBoard();
	QCOMPARE(document.boardView()->zoom(), 1.0);
	QCOMPARE(document.boardView()->viewOrigin(), QPointF());

	QVERIFY2(document.openBuffer(QStringLiteral("view")), "openBuffer failed");
	QCOMPARE(document.title(), QStringLiteral("Моя доска"));
	QVERIFY(qFuzzyCompare(document.boardView()->zoom(), 1.7));
	QCOMPARE(document.boardView()->viewOrigin(), QPointF(12.0, 34.0));
}

void TestCollabWhiteboard::propertiesEditorReflectsSelection() {
	CollabWhiteboardDocument document(nullptr, nullptr, nullptr);
	auto context = std::make_shared<CommandContext>(nullptr, nullptr,
		QStringLiteral("board-properties-test"));
	document.setContext(context);
	document.newBoard();

	BoardHeaderCard* header = document.board()->addHeaderCard(
		QRectF(0.0, 0.0, 200.0, 56.0), QStringLiteral("Раздел"));
	BoardTextCard* text = document.board()->addTextCard(
		QRectF(300.0, 0.0, 200.0, 100.0), QStringLiteral("Текст"));
	document.board()->selectOnly(QList<BoardItem*>{ header });

	std::unique_ptr<QWidget> cardEditor(document.createPropertiesEditor(nullptr));
	QVERIFY(cardEditor != nullptr);
	QVERIFY(cardEditor->findChild<QCheckBox*>(
		QStringLiteral("BoardPropertiesGrid")) != nullptr);
	QVERIFY(cardEditor->findChild<QCheckBox*>(
		QStringLiteral("BoardPropertiesGrid"))->text().isEmpty());
	QVERIFY(cardEditor->findChild<QPushButton*>(
		QStringLiteral("BoardPropertiesOpen")) == nullptr);
	QVERIFY(cardEditor->findChild<QPushButton*>(
		QStringLiteral("BoardPropertiesSaveAs")) == nullptr);

	const auto cardGroups = document.createPropertyGroups(nullptr);
	QCOMPARE(cardGroups.size(), 1);
	QCOMPARE(cardGroups.first().id, QStringLiteral("active-object"));
	QVERIFY(cardGroups.first().editor != nullptr);
	std::unique_ptr<QWidget> cardObjectEditor(cardGroups.first().editor);
	QVERIFY(cardObjectEditor->findChild<QPushButton*>(
		QStringLiteral("BoardPropertiesContent")) != nullptr);
	QVERIFY(cardObjectEditor->findChildren<QDoubleSpinBox*>().size() >= 4);

	document.board()->connectCards(header, BoardCardHandle::RightConnection,
		text, BoardCardHandle::LeftConnection,
		BoardConnectionRouting::Curved);
	QVERIFY(!document.board()->connections().isEmpty());
	document.board()->selectConnection(
		document.board()->connections().first().id);

	const auto connectionGroups = document.createPropertyGroups(nullptr);
	QCOMPARE(connectionGroups.size(), 1);
	std::unique_ptr<QWidget> connectionObjectEditor(
		connectionGroups.first().editor);
	auto* routing = connectionObjectEditor->findChild<QComboBox*>(
		QStringLiteral("BoardPropertiesConnectionRouting"));
	QVERIFY(routing != nullptr);
	QCOMPARE(routing->count(), 3);
	QCOMPARE(routing->currentData().toInt(),
		static_cast<int>(BoardConnectionRouting::Curved));

	BoardLine* line = document.board()->addLine(QPointF(0.0, 200.0),
		QPointF(100.0, 200.0));
	document.board()->selectOnly(QList<BoardItem*>{ line });
	const auto lineGroups = document.createPropertyGroups(nullptr);
	QCOMPARE(lineGroups.size(), 1);
	std::unique_ptr<QWidget> lineObjectEditor(lineGroups.first().editor);
	auto* lineStyle = lineObjectEditor->findChild<QComboBox*>(
		QStringLiteral("BoardPropertiesLineStyle"));
	auto* startStyle = lineObjectEditor->findChild<QComboBox*>(
		QStringLiteral("BoardPropertiesLineStartPointStyle"));
	auto* endStyle = lineObjectEditor->findChild<QComboBox*>(
		QStringLiteral("BoardPropertiesLineEndPointStyle"));
	QVERIFY(lineStyle != nullptr);
	QVERIFY(startStyle != nullptr);
	QVERIFY(endStyle != nullptr);
	QCOMPARE(lineStyle->count(), 2);
	QCOMPARE(startStyle->count(), 4);
	QCOMPARE(endStyle->count(), 4);
}

namespace {

class ChatEditorServices : public ServicesRegistry {
public:
	template<typename T>
	void put(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

class ChatEditorController : public DocumentsUiController {
public:
	ChatEditorController(Resources* resources, ServicesRegistry* services)
		: DocumentsUiController(resources), _services(services) {
	}

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}

	ServicesRegistry* services() const override {
		return _services;
	}

private:
	void initContext() override {
	}

	ServicesRegistry* _services;
};

} // namespace

void TestCollabWhiteboard::chatMessageExternalEditorUsesDataBufferAndMarkdown() {
	TestLanguageDatabase database;
	QVERIFY2(database.isValid(), qPrintable(database.error()));

	Resources resources;
	resources.Directories.set(QStringLiteral("path.theme"),
		QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR "/assets/themes/dark")));

	auto languages = std::make_unique<LanguageService>(&resources);
	languages->setDefinitionProvider(std::make_unique<LanguageDbProvider>(
		database.databasesService()));
	auto* languagesPtr = languages.get();

	auto services = std::make_unique<ChatEditorServices>();
	services->put<LanguageService>(std::move(languages));
	services->put<FormatterPluginManager>(
		std::make_unique<FormatterPluginManager>(&resources));

	ChatEditorController controller(&resources, services.get());
	MainWindow window(controller.globalContext(), nullptr, false);
	auto* registry = controller.widgets();
	registry->registerFactory({ "Content.TextEditor.PagedText", "text-editor", false,
		QStringLiteral("Текстовый редактор") },
		[&](const QString&, const WidgetBuildHandler& h) -> QWidget* {
			return new PagedTextDocument(languagesPtr,
				services->get<FormatterPluginManager>(), h.parent);
		});
	registry->registerFactory({ "Content.Collab.Chat", "collab-chat", false,
		QStringLiteral("Чат") },
		[languagesPtr](const QString&, const WidgetBuildHandler& h) -> QWidget* {
			return new CollabChatDocument(nullptr, QStringLiteral("room-1"),
				QString(), languagesPtr, h.parent);
		});

	auto* chatDoc = qobject_cast<CollabChatDocument*>(window.createWidget(
		QStringLiteral("chat-doc"), MainWindow::WidgetKind::Document,
		QStringLiteral("Чат"), QString(), [registry] {
			WidgetBuildHandler h;
			return registry->build(QStringLiteral("collab-chat"), h);
		}, QString(), QStringLiteral("collab-chat")));
	QVERIFY(chatDoc != nullptr);
	auto* innerChat = chatDoc->findChild<ChatWidget*>();
	QVERIFY(innerChat != nullptr);

	const QString message = QStringLiteral("# Заголовок\nтекст сообщения");
	QVERIFY(QMetaObject::invokeMethod(innerChat, "editRequested",
		Qt::DirectConnection, Q_ARG(QString, message)));

	PagedTextDocument* editorDoc = nullptr;
	for (const auto& id : window.widgetIds(MainWindow::WidgetKind::Document)) {
		if (auto* doc = qobject_cast<PagedTextDocument*>(window.document(id))) {
			editorDoc = doc;
		}
	}
	QVERIFY2(editorDoc != nullptr, "внешний text-editor чата не создан");

	const auto editorContext = editorDoc->context();
	QVERIFY(editorContext != nullptr);
	QCOMPARE(editorContext->variable(QStringLiteral("language")).toString(),
		QStringLiteral("markdown"));
	QVERIFY(editorDoc->editor()->highlightingLanguage() != nullptr);
	QCOMPARE(editorDoc->editor()->highlightingLanguage()->info.id,
		QStringLiteral("markdown"));
	QVERIFY(editorDoc->editor()->wordWrap());
	QVERIFY(editorDoc->editor()->lineNumbersVisible());

	const auto sharedBuffer = chatDoc->context()->buffer(QStringLiteral("data"));
	QVERIFY(sharedBuffer != nullptr);
	QCOMPARE(editorContext->buffer(QStringLiteral("data")), sharedBuffer);
	QVERIFY(editorDoc->editor()->hasAttachedBuffer());
	QVERIFY(editorDoc->editor()->hasBufferWriteAccess());
	QCOMPARE(editorDoc->editor()->text(), message);

	editorDoc->editor()->setCursorPosition(0, 0);
	QVERIFY(editorDoc->editor()->insertText(QStringLiteral("> ")));
	const QString edited = editorDoc->editor()->text();
	QVERIFY(edited != message);
	QVERIFY(editorDoc->save());

	// В строку ввода чата текст возвращается ровно один раз из общего буфера.
	QCOMPARE(innerChat->inputText(), edited);
	QCOMPARE(innerChat->inputText(), QStringLiteral("> ") + message);
	QVERIFY(!chatDoc->context()->hasBuffer(QStringLiteral("data")));
}

QTEST_MAIN(TestCollabWhiteboard)
#include "test_collab_whiteboard.moc"
