#include "Content/DatabaseModule/documents/database_query_document.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/DatabaseModule/widgets/database_query_widget.h"
#include "Content/DatabaseModule/widgets/database_query_widget/database_query_copy_dialog.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/i_language_definition_provider.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Resources/db/sqlite/sqlite_schema_reader.h"
#include "Libs/Resources/resources.h"

#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QTimer>
#include <QShortcut>
#include <QSignalSpy>
#include <QSplitter>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest/QtTest>

#include <memory>
#include <vector>

namespace {

class TestController : public CommandController {
public:
	explicit TestController(Resources* resources)
		: CommandController(resources) {
	}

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

/// Минимальный провайдер языков: тесту нужен только язык с идентификатором
/// `sql`, чтобы проверить, что редактор запроса подсвечивается как SQL.
class TestLanguageProvider final : public ILanguageDefinitionProvider {
public:
	bool isAvailable() const override {
		return true;
	}

	bool loadLanguages(QList<HighlightLanguageSpec>& languages,
		QString* error) override {
		Q_UNUSED(error);
		HighlightLanguageSpec sql;
		sql.id = QStringLiteral("sql");
		sql.name = QStringLiteral("SQL");
		sql.mimeType = QStringLiteral("application/sql");
		sql.extensions = { QStringLiteral(".sql") };
		sql.handler = QStringLiteral("simple");
		HighlightRuleSpec keyword;
		keyword.kind = QStringLiteral("pattern");
		keyword.pattern = QStringLiteral("(?i)\\bSELECT\\b");
		keyword.style = QStringLiteral("keyword");
		keyword.priority = 10;
		sql.rules.append(keyword);
		languages.append(sql);
		return true;
	}

	bool saveLanguage(const HighlightLanguageSpec&, QString*) override {
		return false;
	}

	bool removeLanguage(const QString&, QString*) override {
		return false;
	}
};

struct TestEnvironment {
	QTemporaryDir dir;
	Resources resources;
	std::unique_ptr<TestController> controller;
	std::unique_ptr<DatabasesService> databases;
	std::unique_ptr<LanguageService> languages;
	std::shared_ptr<CommandContext> databaseContext;
	std::shared_ptr<CommandContext> typesContext;
	std::vector<std::shared_ptr<CommandContext>> typeContexts;

	TestEnvironment() {
		resources.Directories.set(QStringLiteral("path.profile"), dir.path());
		resources.Directories.set(QStringLiteral("path.databases"),
			QDir(dir.path()).filePath(QStringLiteral("data")));
		resources.Directories.set(QStringLiteral("path.theme"),
			QDir(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR))
				.filePath(QStringLiteral("assets/themes/dark")));
		controller = std::make_unique<TestController>(&resources);
		databases = std::make_unique<DatabasesService>(&resources,
			controller->globalContext());
		languages = std::make_unique<LanguageService>(&resources);
		languages->setDefinitionProvider(std::make_unique<TestLanguageProvider>());
	}

	std::shared_ptr<CommandContext> addType(const QString& name,
		bool encrypted = false) {
		if (!databaseContext) {
			databaseContext = controller->globalContext()->context(
				QStringLiteral(".database"));
		}
		if (!databaseContext) {
			databaseContext = controller->globalContext()->createScopedContext(
				QStringLiteral("database"));
		}
		if (!typesContext) {
			typesContext = controller->globalContext()->context(
				QStringLiteral(".database.types"));
		}
		if (!typesContext) {
			typesContext = databaseContext->createScopedContext(
				QStringLiteral("types"));
		}

		auto context = typesContext->createScopedContext(name);
		context->setVariable(QStringLiteral("encrypted"), encrypted);
		context->setVariable(QStringLiteral("migrations"), QVariantList{});
		typeContexts.push_back(context);
		databases->reloadDatabases();
		return context;
	}

	SQLiteConnection* openWithSampleTable(const QString& alias) {
		SQLiteConnection* connection = databases->connection(alias);
		if (!connection) {
			return nullptr;
		}
		if (!connection->execute(QStringLiteral(
		"CREATE TABLE IF NOT EXISTS sample (id INTEGER PRIMARY KEY, "
		"name TEXT, ratio REAL);"
		"DELETE FROM sample;"
		"INSERT INTO sample (id, name, ratio) VALUES "
		"(1, 'one', 1.5), (2, 'two', 2.5);"))) {
			return nullptr;
		}
		return connection;
	}
};

QStringList ribbonLabels(const QWidget& widget) {
	QStringList result;
	for (const RibbonButton* button : widget.findChildren<RibbonButton*>()) {
		result.append(button->label());
	}
	return result;
}

void executeIntoTable(DatabaseQueryDocument& document, const QString& sql) {
	document.editor()->setText(sql);
	QVERIFY(document.executeQuery());
}

QList<int> visualOrder(const QHeaderView* header) {
	QList<int> result;
	for (int logical = 0; logical < header->count(); logical++) {
		result.append(header->visualIndex(logical));
	}
	return result;
}

QPoint sectionCenter(const QHeaderView* header, int logical) {
	const int start = header->sectionViewportPosition(logical);
	const int size = header->sectionSize(logical);
	if (header->orientation() == Qt::Horizontal) {
		return QPoint(start + size / 2, header->height() / 2);
	}
	return QPoint(header->width() / 2, start + size / 2);
}

void clickHeader(QHeaderView* header, int logical,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	QTest::mouseClick(header->viewport(), Qt::LeftButton, modifiers,
		sectionCenter(header, logical));
	QCoreApplication::processEvents();
}

struct ContextMenuResult {
	QStringList actions;
	bool opened = false;
};

/// Показать контекстное меню, собрать подписи действий и, если задано,
/// нажать действие. Меню закрывается из таймера внутри его exec().
ContextMenuResult showContextMenu(QWidget* target, const QPoint& position,
	const QString& triggerText = QString()) {
	ContextMenuResult result;
	QTimer::singleShot(0, [&result, triggerText] {
		auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
		if (!menu) {
			return;
		}
		result.opened = true;
		for (QAction* action : menu->actions()) {
			if (!action->isSeparator()) {
				result.actions.append(action->text());
			}
		}
		if (!triggerText.isEmpty()) {
			for (QAction* action : menu->actions()) {
				if (action->text() == triggerText) {
					action->trigger();
					break;
				}
			}
		}
		menu->close();
	});

	QWidget* receiver = target;
	if (auto* header = qobject_cast<QHeaderView*>(target)) {
		// События мыши заголовок QAbstractScrollArea получает через viewport.
		receiver = header->viewport();
	}
	QContextMenuEvent event(QContextMenuEvent::Mouse, position,
		receiver->mapToGlobal(position));
	QApplication::sendEvent(receiver, &event);
	QCoreApplication::processEvents();
	return result;
}

} // namespace

class TestDatabaseQuery : public QObject {
	Q_OBJECT
private slots:
	void schemaReaderDescribesResultColumns();
	void ribbonHasAllTextEditorButtonsAndQueryGroup();
	void splitterHasSqlEditorAndResultTable();
	void comboListensToOpenConnections();
	void executesQueryAndFillsTableFromSchema();
	void executesSelectedSqlAndGlobalFontSizeApplies();
	void showsExpressionTypesAndErrors();
	void keepsColumnOrderAndWidthsForSameSchema();
	void selectsColumnsAndRowsWithHeaderClicks();
	void copiesSelectionWithDelimitersAndHeaders();
	void copyDialogOffersEditableDelimiters();
	void contextMenuKeepsSelectionAndOpensEditor();
	void shortcutsExecuteQuery();
	void documentRestoresStateFromContext();
	void applicationCloseKeepsStateWithoutPrompt();
};

void TestDatabaseQuery::schemaReaderDescribesResultColumns() {
	QTemporaryDir dir;
	SQLiteConnection connection;
	QVERIFY(connection.open(QStringLiteral("file=%1;")
		.arg(QDir(dir.path()).filePath(QStringLiteral("schema.db")))));
	QVERIFY(connection.execute(QStringLiteral(
		"CREATE TABLE items (id INTEGER PRIMARY KEY, title TEXT, price REAL, "
		"payload BLOB);"
		"INSERT INTO items (title, price, payload) VALUES "
		"('one', 1.5, x'0102'), ('two', 2.5, x'03');")));

	const auto reader = connection.prepare(QStringLiteral(
		"SELECT id, title, price, payload, id + 1 AS next_id, NULL AS empty_value, "
		"title || '!' AS loud FROM items ORDER BY id"));
	QVERIFY(reader);

	// Схема доступна сразу после prepare, до первого next().
	const auto initial = reader->schema();
	QVERIFY(initial);
	QCOMPARE(initial->columnCount(), 7);
	QCOMPARE(initial->columnName(0), QStringLiteral("id"));
	QCOMPARE(initial->columnName(4), QStringLiteral("next_id"));
	QCOMPARE(initial->columnDeclaredType(0), QStringLiteral("INTEGER"));
	QCOMPARE(initial->columnDeclaredType(1), QStringLiteral("TEXT"));
	QCOMPARE(initial->columnDeclaredType(2), QStringLiteral("REAL"));
	QCOMPARE(initial->columnDeclaredType(3), QStringLiteral("BLOB"));
	QVERIFY(initial->columnDeclaredType(4).isEmpty());
	QVERIFY(initial->columnType(0) == SQLiteColumnType::Integer);
	QVERIFY(initial->columnType(1) == SQLiteColumnType::Text);
	QVERIFY(initial->columnType(2) == SQLiteColumnType::Real);
	QVERIFY(initial->columnType(3) == SQLiteColumnType::Blob);
	QCOMPARE(initial->columnTypeName(1), QStringLiteral("TEXT"));

	QVERIFY(reader->next());
	QCOMPARE(reader->value(0).toLongLong(), 1LL);
	QCOMPARE(reader->value(1).toString(), QStringLiteral("one"));
	QCOMPARE(reader->value(2).toDouble(), 1.5);
	QCOMPARE(reader->value(3).toByteArray(), QByteArray("\x01\x02", 2));

	// Фактические типы выражений уточняются по прочитанным значениям.
	const auto afterRow = reader->schema();
	QVERIFY(afterRow);
	QVERIFY(afterRow->columnType(4) == SQLiteColumnType::Integer);
	QVERIFY(afterRow->columnType(5) == SQLiteColumnType::Null);
	QVERIFY(afterRow->columnType(6) == SQLiteColumnType::Text);
	QCOMPARE(afterRow->columnName(5), QStringLiteral("empty_value"));
	QVERIFY(afterRow->columnTypeName(4) == QStringLiteral("INTEGER"));

	// Снимок схемы не зависит от читателя и последующих строк.
	QVERIFY(initial->columnType(4) == SQLiteColumnType::Unknown);
	while (reader->next()) {
	}
	QVERIFY(afterRow->columnType(4) == SQLiteColumnType::Integer);
	QCOMPARE(afterRow->columnCount(), 7);
}

void TestDatabaseQuery::ribbonHasAllTextEditorButtonsAndQueryGroup() {
	TestEnvironment environment;
	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	PagedTextDocument textDocument;

	const QStringList expected = ribbonLabels(textDocument);
	const QStringList actual = ribbonLabels(document);
	QVERIFY(!expected.isEmpty());
	for (const QString& label : expected) {
		QVERIFY2(actual.contains(label), qPrintable(label));
	}
	// Единственная дополнительная кнопка ленты — выполнение запроса; комбо
	// в ленте не является RibbonButton.
	QCOMPARE(actual.size(), expected.size() + 1);
	QVERIFY(actual.contains(QStringLiteral("▶")));

	// Меню и кнопки с особым поведением — те же, что у text-editor.
	for (const char* name : { "PagedOpenButton", "PagedSaveButton",
		"PagedUndoButton", "PagedRedoButton", "PagedCutButton", "PagedCopyButton",
		"PagedPasteButton", "PagedRequestWriteAccessButton",
		"PagedReleaseWriteAccessButton", "PagedFormatButton",
		"PagedHighlightButton", "PagedUnfoldAllButton", "PagedReplaceButton" }) {
		QVERIFY2(document.findChild<RibbonButton*>(QString::fromLatin1(name)),
			name);
	}
	for (const char* name : { "PagedOpenMenu", "PagedSaveMenu" }) {
		QVERIFY2(document.findChild<QMenu*>(QString::fromLatin1(name)), name);
	}

	auto* ribbon = document.findChild<DocumentRibbon*>();
	QVERIFY(ribbon);
	auto* combo = document.findChild<QComboBox*>(
		QStringLiteral("DatabaseQueryCombo"));
	QVERIFY(combo);
	auto* execute = document.findChild<RibbonButton*>(
		QStringLiteral("DatabaseQueryExecuteButton"));
	QVERIFY(execute);
	QCOMPARE(execute->label(), QStringLiteral("▶"));
	QVERIFY(execute->toolTip().contains(QStringLiteral("F5")));
	QVERIFY(execute->toolTip().contains(QStringLiteral("Alt+X")));

	// Кнопки правки действительно управляют верхним PagedTextEditor.
	document.editor()->setText(QStringLiteral("SELECT 1"));
	document.editor()->setCursorPosition(0, 8);
	QVERIFY(document.editor()->insertText(QStringLiteral(";")));
	QVERIFY(document.editor()->canUndo());
	auto* undo = document.findChild<RibbonButton*>(QStringLiteral("PagedUndoButton"));
	QVERIFY(undo);
	QVERIFY(undo->isEnabled());
	undo->mainButton()->click();
	QCOMPARE(document.editor()->text(), QStringLiteral("SELECT 1"));
}

void TestDatabaseQuery::splitterHasSqlEditorAndResultTable() {
	TestEnvironment environment;
	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);

	auto* splitter = document.findChild<QSplitter*>(
		QStringLiteral("DatabaseQuerySplitter"));
	QVERIFY(splitter);
	QCOMPARE(splitter->orientation(), Qt::Vertical);
	QCOMPARE(splitter->count(), 2);
	QCOMPARE(splitter->widget(0), static_cast<QWidget*>(document.editor()));
	auto* table = qobject_cast<QTableWidget*>(splitter->widget(1));
	QVERIFY(table);
	QCOMPARE(table, document.widget()->resultTable());
	QCOMPARE(document.widget()->editor(), document.editor());

	QVERIFY(document.editor()->highlightingLanguage());
	QCOMPARE(document.editor()->highlightingLanguage()->info.id,
		QStringLiteral("sql"));
	QVERIFY(document.editor()->isHighlightingEnabled());

	auto* header = table->horizontalHeader();
	QVERIFY(header->sectionsMovable());
	QVERIFY(!header->stretchLastSection());

	// Левая кнопка ленты «Запрос» — комбо открытых баз, затем выполнение.
	auto* combo = document.findChild<QComboBox*>(
		QStringLiteral("DatabaseQueryCombo"));
	QVERIFY(combo);
	QVERIFY(combo->parentWidget());
	auto* ribbon = document.findChild<DocumentRibbon*>();
	QVERIFY(ribbon);
	QVERIFY(combo->parentWidget()->parentWidget()->parentWidget() == ribbon);
}

void TestDatabaseQuery::comboListensToOpenConnections() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	environment.addType(QStringLiteral("beta"));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	auto* combo = document.databaseCombo();
	QVERIFY(combo);
	QVERIFY(combo->count() == 0);
	QVERIFY(!combo->isEnabled());
	QVERIFY(document.widget()->selectedDatabaseKey().isEmpty());

	QSignalSpy openChanged(environment.databases.get(),
		&DatabasesService::openDatabasesChanged);
	auto* alpha = environment.databases->connection(QStringLiteral("alpha"));
	QVERIFY(alpha);
	QCOMPARE(openChanged.count(), 1);
	QCOMPARE(combo->count(), 1);
	QCOMPARE(combo->itemText(0), QStringLiteral("alpha"));
	QVERIFY(combo->isEnabled());
	QCOMPARE(combo->currentIndex(), 0);
	QCOMPARE(document.widget()->selectedDatabaseKey(),
		combo->itemData(0).toString());
	QCOMPARE(environment.databases->openedConnection(
		document.widget()->selectedDatabaseKey()), alpha);

	// Список — именно открытые соединения (`entries`), а не реестр баз.
	auto* beta = environment.databases->connection(QStringLiteral("beta"));
	QVERIFY(beta);
	QCOMPARE(combo->count(), 2);
	QCOMPARE(combo->itemText(0), QStringLiteral("alpha"));
	QCOMPARE(combo->itemText(1), QStringLiteral("beta"));
	QCOMPARE(document.widget()->selectedDatabaseKey(),
		combo->itemData(0).toString());

	// Закрытая база исчезает, выбор переходит к оставшейся открытой.
	QVERIFY(environment.databases->closeDatabase(QStringLiteral("alpha")));
	QCOMPARE(combo->count(), 1);
	QCOMPARE(combo->itemText(0), QStringLiteral("beta"));
	QCOMPARE(document.widget()->selectedDatabaseKey(),
		combo->itemData(0).toString());

	// Повторное открытие снова обновляет список, не требуя пересоздания
	// документа; выбор остаётся на всё ещё открытой beta.
	QVERIFY(environment.databases->connection(QStringLiteral("alpha")));
	QCOMPARE(combo->count(), 2);
	const int betaIndex = combo->findText(QStringLiteral("beta"));
	QVERIFY(betaIndex >= 0);
	QCOMPARE(document.widget()->selectedDatabaseKey(),
		combo->itemData(betaIndex).toString());
}

void TestDatabaseQuery::executesQueryAndFillsTableFromSchema() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	QCOMPARE(document.databaseCombo()->count(), 1);
	QCOMPARE(document.databaseCombo()->currentText(), QStringLiteral("alpha"));

	document.editor()->setText(QStringLiteral(
		"SELECT id, name, ratio FROM sample ORDER BY id"));
	auto* execute = document.findChild<RibbonButton*>(
		QStringLiteral("DatabaseQueryExecuteButton"));
	QVERIFY(execute);
	execute->mainButton()->click();

	auto* table = document.widget()->resultTable();
	QVERIFY(table);
	QCOMPARE(table->rowCount(), 2);
	QCOMPARE(table->columnCount(), 3);
	QCOMPARE(table->item(0, 0)->text(), QStringLiteral("1"));
	QCOMPARE(table->item(0, 1)->text(), QStringLiteral("one"));
	QCOMPARE(table->item(1, 1)->text(), QStringLiteral("two"));
	QCOMPARE(table->item(1, 2)->text(), QStringLiteral("2.5"));

	// Заголовки и их глифы типов приходят из схемы SQLite, а не из констант
	// документа.
	const QString idTitle = table->horizontalHeaderItem(0)->text();
	const QString nameTitle = table->horizontalHeaderItem(1)->text();
	const QString ratioTitle = table->horizontalHeaderItem(2)->text();
	QVERIFY(idTitle.contains(QStringLiteral("id")));
	QVERIFY(idTitle.startsWith(DatabaseQueryWidget::typeGlyph(
		SQLiteColumnType::Integer)));
	QVERIFY(nameTitle.startsWith(DatabaseQueryWidget::typeGlyph(
		SQLiteColumnType::Text)));
	QVERIFY(ratioTitle.startsWith(DatabaseQueryWidget::typeGlyph(
		SQLiteColumnType::Real)));

	const QList<SQLiteColumn>& schema = document.widget()->resultSchema();
	QCOMPARE(schema.size(), 3);
	QCOMPARE(schema.at(0).name, QStringLiteral("id"));
	QCOMPARE(schema.at(1).name, QStringLiteral("name"));
	QCOMPARE(schema.at(2).name, QStringLiteral("ratio"));
	QCOMPARE(document.widget()->lastRowCount(), 2);
	QVERIFY(document.widget()->statusLabel()->text().contains(QStringLiteral("2")));

	// Текст во всех столбцах, включая числовые, выровнен по левому краю.
	for (int row = 0; row < table->rowCount(); row++) {
		for (int column = 0; column < table->columnCount(); column++) {
			const int alignment = table->item(row, column)->textAlignment();
			QCOMPARE(alignment & Qt::AlignHorizontal_Mask,
				static_cast<int>(Qt::AlignLeft));
		}
	}

	// Ширина столбцов меняется мышью: режим Interactive у заголовка.
	for (int column = 0; column < table->columnCount(); column++) {
		QCOMPARE(table->horizontalHeader()->sectionResizeMode(column),
			QHeaderView::Interactive);
	}
}

void TestDatabaseQuery::executesSelectedSqlAndGlobalFontSizeApplies() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	auto global = environment.controller->globalContext();
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 18);
	auto context = global->createDocumentContext(QStringLiteral("db-query-font"));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	document.setContext(context);

	// Общий размер шрифта применяется к редактору запроса и таблице результата.
	QCOMPARE(document.editor()->fontSize(), 18);
	QCOMPARE(document.widget()->resultTable()->font().pointSize(), 18);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 21);
	QCOMPARE(document.editor()->fontSize(), 21);
	QCOMPARE(document.widget()->resultTable()->font().pointSize(), 21);

	// Текст специально устроен как валидный запрос целиком (комментарий --):
	// при выделении подстроки выполняется только она, без выделения — весь текст.
	const QString tailSql = QStringLiteral("SELECT id FROM sample WHERE id = 1");
	const QString fullSql = QStringLiteral(
		"SELECT id FROM sample WHERE id = 2 -- %1").arg(tailSql);
	document.editor()->setText(fullSql);

	const int start = fullSql.indexOf(tailSql);
	QVERIFY(start > 0);
	document.editor()->setSelectionOffsets(start, fullSql.size());
	QCOMPARE(document.editor()->selectedText(), tailSql);
	QVERIFY(document.executeQuery());
	QCOMPARE(document.widget()->resultTable()->rowCount(), 1);
	QCOMPARE(document.widget()->resultTable()->item(0, 0)->text(), QStringLiteral("1"));

	// Снимаем выделение: выполняется весь текст (комментарий не мешает SQL).
	document.editor()->setSelectionOffsets(0, 0);
	QVERIFY(document.editor()->selectedText().isEmpty());
	QVERIFY(document.executeQuery());
	QCOMPARE(document.widget()->resultTable()->rowCount(), 1);
	QCOMPARE(document.widget()->resultTable()->item(0, 0)->text(), QStringLiteral("2"));

	// Выделение через кнопку ленты тоже учитывается.
	document.editor()->setSelectionOffsets(start, fullSql.size());
	auto* execute = document.findChild<RibbonButton*>(
		QStringLiteral("DatabaseQueryExecuteButton"));
	QVERIFY(execute);
	execute->mainButton()->click();
	QCOMPARE(document.widget()->resultTable()->item(0, 0)->text(), QStringLiteral("1"));
}

void TestDatabaseQuery::showsExpressionTypesAndErrors() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	executeIntoTable(document, QStringLiteral(
		"SELECT 1 + 1 AS total, 'x' AS label, NULL AS empty, "
		"id * 1.0 AS normalized FROM sample WHERE id = 1"));

	auto* table = document.widget()->resultTable();
	QCOMPARE(table->columnCount(), 4);
	QCOMPARE(table->rowCount(), 1);
	QVERIFY(table->horizontalHeaderItem(0)->text().startsWith(
		DatabaseQueryWidget::typeGlyph(SQLiteColumnType::Integer)));
	QVERIFY(table->horizontalHeaderItem(1)->text().startsWith(
		DatabaseQueryWidget::typeGlyph(SQLiteColumnType::Text)));
	QVERIFY(table->horizontalHeaderItem(2)->text().startsWith(
		DatabaseQueryWidget::typeGlyph(SQLiteColumnType::Null)));
	QVERIFY(table->horizontalHeaderItem(3)->text().startsWith(
		DatabaseQueryWidget::typeGlyph(SQLiteColumnType::Real)));
	QCOMPARE(table->item(0, 0)->text(), QStringLiteral("2"));
	QCOMPARE(table->item(0, 1)->text(), QStringLiteral("x"));
	QCOMPARE(table->item(0, 2)->text(), QStringLiteral("NULL"));

	// Ошибка подготовки запроса не роняет документ: текст ошибки — в
	// статусе, последний результат остаётся для сравнения.
	document.editor()->setText(QStringLiteral("SELECT * FROM missing_table"));
	QVERIFY(!document.executeQuery());
	QVERIFY(!document.widget()->lastError().isEmpty());
	QVERIFY(document.widget()->statusLabel()->text().contains(
		QStringLiteral("Ошибка")));
	QCOMPARE(table->rowCount(), 1);

	// Запрос без результирующих столбцов выполняется, таблица пустеет.
	document.editor()->setText(QStringLiteral(
		"UPDATE sample SET name = 'changed' WHERE id = 1"));
	QVERIFY(document.executeQuery());
	QCOMPARE(table->columnCount(), 0);
	QCOMPARE(table->rowCount(), 0);
	QVERIFY(document.widget()->statusLabel()->text().contains(
		QStringLiteral("выполнен")));
	const auto check = environment.databases->connection(QStringLiteral("alpha"))
		->executeQuery(QStringLiteral("SELECT name FROM sample WHERE id = 1"));
	QVERIFY(check && check->next());
	QCOMPARE(check->value(0).toString(), QStringLiteral("changed"));

	// Ошибка уже при чтении строк (не при подготовке) тоже не считается
	// успешным выполнением: abs() минимального int64 переполняет результат.
	document.editor()->setText(QStringLiteral(
		"SELECT abs(-9223372036854775808) AS overflow"));
	QVERIFY(!document.executeQuery());
	QVERIFY(!document.widget()->lastError().isEmpty());
	QVERIFY(document.widget()->statusLabel()->text().contains(
		QStringLiteral("Ошибка")));
}

void TestDatabaseQuery::keepsColumnOrderAndWidthsForSameSchema() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	auto* table = document.widget()->resultTable();
	auto* header = table->horizontalHeader();
	const QString sql = QStringLiteral(
		"SELECT id, name, ratio FROM sample ORDER BY id");
	executeIntoTable(document, sql);
	QCOMPARE(header->count(), 3);

	// Пользователь переставил столбцы мышью и изменил ширину.
	header->moveSection(0, 2);
	header->resizeSection(0, 91);
	header->resizeSection(1, 233);
	header->resizeSection(2, 147);
	const QList<int> order = visualOrder(header);
	QVERIFY(order.at(0) != 0);
	QCOMPARE(header->sectionSize(0), 91);
	QCOMPARE(header->sectionSize(1), 233);
	QCOMPARE(header->sectionSize(2), 147);

	// Тот же запрос и та же схема: порядок и ширины остаются пользовательскими.
	executeIntoTable(document, sql);
	QCOMPARE(table->columnCount(), 3);
	QCOMPARE(visualOrder(header), order);
	QCOMPARE(header->sectionSize(0), 91);
	QCOMPARE(header->sectionSize(1), 233);
	QCOMPARE(header->sectionSize(2), 147);
	QCOMPARE(table->horizontalHeaderItem(0)->text().contains(
		QStringLiteral("id")), true);

	// Схема изменилась (другой набор и число столбцов) — таблица строится
	// заново: исходный порядок и ширина по умолчанию.
	executeIntoTable(document, QStringLiteral(
		"SELECT name, id FROM sample ORDER BY id"));
	QCOMPARE(table->columnCount(), 2);
	QVERIFY(table->horizontalHeaderItem(0)->text().contains(
		QStringLiteral("name")));
	QVERIFY(table->horizontalHeaderItem(1)->text().contains(
		QStringLiteral("id")));
	QCOMPARE(header->visualIndex(0), 0);
	QCOMPARE(header->visualIndex(1), 1);
	QCOMPARE(header->sectionSize(0), 160);
	QCOMPARE(header->sectionSize(1), 160);
}

void TestDatabaseQuery::selectsColumnsAndRowsWithHeaderClicks() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	executeIntoTable(document, QStringLiteral(
		"SELECT id, name, ratio FROM sample ORDER BY id"));
	document.resize(1000, 700);
	document.show();
	QVERIFY(QTest::qWaitForWindowExposed(&document));

	auto* table = document.widget()->resultTable();
	auto* header = table->horizontalHeader();
	auto* rowHeader = table->verticalHeader();
	auto* model = table->selectionModel();
	QVERIFY(model);
	for (int column = 0; column < table->columnCount(); column++) {
		header->resizeSection(column, 120);
	}
	QCoreApplication::processEvents();

	// Щелчок по заголовку выделяет весь столбец.
	clickHeader(header, 0);
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(!model->isColumnSelected(1));
	QVERIFY(!model->isColumnSelected(2));

	// Shift по заголовку — диапазон столбцов от опорного.
	clickHeader(header, 2, Qt::ShiftModifier);
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(1));
	QVERIFY(model->isColumnSelected(2));

	// Ctrl добавляет отдельный столбец, не снимая прежние.
	model->clearSelection();
	clickHeader(header, 0);
	clickHeader(header, 2, Qt::ControlModifier);
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(!model->isColumnSelected(1));
	QVERIFY(model->isColumnSelected(2));

	// Щелчок по ячейке — выделение одной ячейки, а не всей строки.
	model->clearSelection();
	const QModelIndex cell = table->model()->index(0, 1);
	QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
		table->visualRect(cell).center());
	QCOMPARE(model->selectedIndexes().size(), 1);
	QCOMPARE(model->selectedIndexes().first(), cell);

	// Заголовок строки выделяет строку; Shift — диапазон строк.
	model->clearSelection();
	clickHeader(rowHeader, 0);
	QVERIFY(model->isRowSelected(0));
	QVERIFY(!model->isRowSelected(1));
	clickHeader(rowHeader, 1, Qt::ShiftModifier);
	QVERIFY(model->isRowSelected(0));
	QVERIFY(model->isRowSelected(1));

	// Ctrl в заголовке строк добавляет строку к выделению.
	model->clearSelection();
	clickHeader(rowHeader, 0);
	clickHeader(rowHeader, 1, Qt::ControlModifier);
	QVERIFY(model->isRowSelected(0));
	QVERIFY(model->isRowSelected(1));

	// Переставленные столбцы выделяются по видимому порядку: Shift от
	// первого видимого ко второму берёт именно соседние на экране столбцы.
	header->moveSection(0, 2);
	QCoreApplication::processEvents();
	model->clearSelection();
	clickHeader(header, header->logicalIndex(0));
	clickHeader(header, header->logicalIndex(1), Qt::ShiftModifier);
	QVERIFY(model->isColumnSelected(header->logicalIndex(0)));
	QVERIFY(model->isColumnSelected(header->logicalIndex(1)));
	QVERIFY(!model->isColumnSelected(header->logicalIndex(2)));

	document.close();
}

void TestDatabaseQuery::copiesSelectionWithDelimitersAndHeaders() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	executeIntoTable(document, QStringLiteral(
		"SELECT id, name, ratio FROM sample ORDER BY id"));
	document.resize(1000, 700);
	document.show();
	QVERIFY(QTest::qWaitForWindowExposed(&document));

	auto* table = document.widget()->resultTable();
	auto* header = table->horizontalHeader();
	auto* model = table->selectionModel();
	for (int column = 0; column < table->columnCount(); column++) {
		header->resizeSection(column, 120);
	}
	QCoreApplication::processEvents();

	clickHeader(header, 0);
	clickHeader(header, 2, Qt::ControlModifier);
	QCOMPARE(document.widget()->selectionAsText(QStringLiteral("\t"),
		QStringLiteral("\n")),
		QStringLiteral("1\t1.5\n2\t2.5"));
	QCOMPARE(document.widget()->selectedColumnNames(QStringLiteral("|")),
		table->horizontalHeaderItem(0)->text() + QStringLiteral("|")
			+ table->horizontalHeaderItem(2)->text());

	document.widget()->copySelectionWithDelimiters(QStringLiteral(";"),
		QStringLiteral("|"));
	QCOMPARE(QGuiApplication::clipboard()->text(),
		QStringLiteral("1;1.5|2;2.5"));
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(2));

	// Выделение строки — все столбцы выбранных строк, меню то же.
	model->clearSelection();
	table->selectRow(0);
	QCOMPARE(document.widget()->selectionAsText(QStringLiteral("\t"),
		QStringLiteral("\n")), QStringLiteral("1\tone\t1.5"));
	QCOMPARE(document.widget()->selectedColumnNames(QStringLiteral(",")),
		table->horizontalHeaderItem(0)->text() + QStringLiteral(",")
			+ table->horizontalHeaderItem(1)->text() + QStringLiteral(",")
			+ table->horizontalHeaderItem(2)->text());

	// Одна ячейка — одно значение и имя её столбца.
	model->clearSelection();
	model->select(table->model()->index(1, 1),
		QItemSelectionModel::ClearAndSelect);
	QCOMPARE(document.widget()->selectionAsText(QStringLiteral("\t"),
		QStringLiteral("\n")), QStringLiteral("two"));
	QCOMPARE(document.widget()->selectedColumnNames(),
		table->horizontalHeaderItem(1)->text());

	// Порядок столбцов в копии — визуальный.
	model->clearSelection();
	header->moveSection(2, 0);
	QCoreApplication::processEvents();
	clickHeader(header, 2);
	clickHeader(header, 0, Qt::ControlModifier);
	QCOMPARE(document.widget()->selectedColumnNames(QStringLiteral("|")),
		table->horizontalHeaderItem(2)->text() + QStringLiteral("|")
			+ table->horizontalHeaderItem(0)->text());

	document.close();
}

void TestDatabaseQuery::copyDialogOffersEditableDelimiters() {
	DatabaseQueryCopyDialog dialog;
	auto* columns = dialog.findChild<QComboBox*>(
		QStringLiteral("DatabaseQueryCopyColumnDelimiter"));
	auto* rows = dialog.findChild<QComboBox*>(
		QStringLiteral("DatabaseQueryCopyRowDelimiter"));
	QVERIFY(columns);
	QVERIFY(rows);
	QVERIFY(columns->isEditable());
	QVERIFY(rows->isEditable());

	QStringList columnItems;
	for (int index = 0; index < columns->count(); index++) {
		columnItems.append(columns->itemText(index));
	}
	QCOMPARE(columnItems, QStringList({ QStringLiteral("\\t"),
		QStringLiteral(";"), QStringLiteral(":"), QStringLiteral(",") }));
	QStringList rowItems;
	for (int index = 0; index < rows->count(); index++) {
		rowItems.append(rows->itemText(index));
	}
	QCOMPARE(rowItems, QStringList({ QStringLiteral("\\n"),
		QStringLiteral("|") }));

	QCOMPARE(dialog.columnDelimiter(), QStringLiteral("\t"));
	QCOMPARE(dialog.rowDelimiter(), QStringLiteral("\n"));

	// Своё значение можно дописать в оба комбо; \t и \n раскодируются.
	columns->setCurrentText(QStringLiteral("::"));
	rows->setCurrentText(QStringLiteral("<row>"));
	QCOMPARE(dialog.columnDelimiter(), QStringLiteral("::"));
	QCOMPARE(dialog.rowDelimiter(), QStringLiteral("<row>"));
	columns->setCurrentText(QStringLiteral("\\t"));
	rows->setCurrentText(QStringLiteral("\\n"));
	QCOMPARE(dialog.columnDelimiter(), QStringLiteral("\t"));
	QCOMPARE(dialog.rowDelimiter(), QStringLiteral("\n"));
}

void TestDatabaseQuery::contextMenuKeepsSelectionAndOpensEditor() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	executeIntoTable(document, QStringLiteral(
		"SELECT id, name, ratio FROM sample ORDER BY id"));
	document.resize(1000, 700);
	document.show();
	QVERIFY(QTest::qWaitForWindowExposed(&document));

	auto* table = document.widget()->resultTable();
	auto* header = table->horizontalHeader();
	auto* rowHeader = table->verticalHeader();
	auto* model = table->selectionModel();
	for (int column = 0; column < table->columnCount(); column++) {
		header->resizeSection(column, 120);
	}
	QCoreApplication::processEvents();

	clickHeader(header, 0);
	clickHeader(header, 2, Qt::ControlModifier);
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(2));

	// Контекстное меню столбцов не снимает выделение.
	ContextMenuResult menu = showContextMenu(header, sectionCenter(header, 0));
	QVERIFY(menu.opened);
	QVERIFY(menu.actions.contains(
		QStringLiteral("Копировать наименование столбцов")));
	QVERIFY(menu.actions.contains(QStringLiteral("Копировать")));
	QVERIFY(menu.actions.contains(QStringLiteral("Открыть в редакторе")));
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(!model->isColumnSelected(1));
	QVERIFY(model->isColumnSelected(2));

	// Действие «Копировать наименование столбцов» работает с выделением.
	QGuiApplication::clipboard()->clear();
	menu = showContextMenu(header, sectionCenter(header, 0),
		QStringLiteral("Копировать наименование столбцов"));
	QVERIFY(menu.opened);
	QCOMPARE(QGuiApplication::clipboard()->text(),
		document.widget()->selectedColumnNames());
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(2));

	// Действие «Копировать» открывает диалог разделителей; Ok копирует
	// данные по выбранным параметрам.
	QGuiApplication::clipboard()->clear();
	QTimer::singleShot(0, [] {
		auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
		if (!menu) {
			return;
		}
		QTimer::singleShot(0, [] {
			auto* dialog = qobject_cast<DatabaseQueryCopyDialog*>(
				QApplication::activeModalWidget());
			if (!dialog) {
				return;
			}
			auto* columnDelimiter = dialog->findChild<QComboBox*>(
				QStringLiteral("DatabaseQueryCopyColumnDelimiter"));
			auto* rowDelimiter = dialog->findChild<QComboBox*>(
				QStringLiteral("DatabaseQueryCopyRowDelimiter"));
			if (!columnDelimiter || !rowDelimiter) {
				return;
			}
			columnDelimiter->setCurrentText(QStringLiteral(";"));
			rowDelimiter->setCurrentText(QStringLiteral("|"));
			dialog->accept();
		});
		for (QAction* action : menu->actions()) {
			if (action->text() == QStringLiteral("Копировать")) {
				action->trigger();
				break;
			}
		}
		menu->close();
	});
	QContextMenuEvent copyEvent(QContextMenuEvent::Mouse,
		sectionCenter(header, 0),
		header->viewport()->mapToGlobal(sectionCenter(header, 0)));
	QApplication::sendEvent(header->viewport(), &copyEvent);
	QCoreApplication::processEvents();
	QCOMPARE(QGuiApplication::clipboard()->text(),
		QStringLiteral("1;1.5|2;2.5"));
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(2));

	// «Открыть в редакторе» передаёт данные выделения документу: тот
	// показывает стандартный диалог с тегом buffer-editor.
	QSignalSpy opened(document.widget(), &DatabaseQueryWidget::openInEditorRequested);
	menu = showContextMenu(header, sectionCenter(header, 0),
		QStringLiteral("Открыть в редакторе"));
	QVERIFY(menu.opened);
	QCOMPARE(opened.count(), 1);
	QCOMPARE(opened.first().at(0).toString(),
		document.widget()->selectionAsText());
	QVERIFY(model->isColumnSelected(0));
	QVERIFY(model->isColumnSelected(2));

	// Меню строки: те же действия, выделение строки остаётся.
	model->clearSelection();
	clickHeader(rowHeader, 0);
	QVERIFY(model->isRowSelected(0));
	menu = showContextMenu(rowHeader, sectionCenter(rowHeader, 0));
	QVERIFY(menu.opened);
	QVERIFY(menu.actions.contains(QStringLiteral("Копировать")));
	QVERIFY(menu.actions.contains(QStringLiteral("Открыть в редакторе")));
	QVERIFY(model->isRowSelected(0));

	// Меню ячейки: выделение одной ячейки тоже не снимается.
	model->clearSelection();
	const QModelIndex cell = table->model()->index(0, 1);
	QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
		table->visualRect(cell).center());
	QCOMPARE(model->selectedIndexes().size(), 1);
	QCoreApplication::processEvents();
	menu = showContextMenu(table->viewport(), table->visualRect(cell).center());
	QVERIFY(menu.opened);
	QVERIFY(menu.actions.contains(
		QStringLiteral("Копировать наименование столбцов")));
	QVERIFY(menu.actions.contains(QStringLiteral("Копировать")));
	QVERIFY(menu.actions.contains(QStringLiteral("Открыть в редакторе")));
	QCOMPARE(model->selectedIndexes().size(), 1);
	QCOMPARE(model->selectedIndexes().first(), cell);

	document.close();
}

void TestDatabaseQuery::shortcutsExecuteQuery() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	document.resize(900, 600);
	document.editor()->setText(QStringLiteral("SELECT id FROM sample WHERE id = 1"));
	document.show();
	QVERIFY(QTest::qWaitForWindowExposed(&document));
	document.editor()->setFocus();
	QTest::keyClick(document.editor(), Qt::Key_F5);
	QTRY_COMPARE(document.widget()->resultTable()->rowCount(), 1);
	QCOMPARE(document.widget()->resultTable()->item(0, 0)->text(),
		QStringLiteral("1"));

	document.editor()->setText(QStringLiteral("SELECT id FROM sample WHERE id = 2"));
	QTest::keyClick(document.editor(), Qt::Key_X, Qt::AltModifier);
	QTRY_COMPARE(document.widget()->resultTable()->item(0, 0)->text(),
		QStringLiteral("2"));

	QStringList keys;
	for (const QShortcut* shortcut : document.findChildren<QShortcut*>()) {
		keys.append(shortcut->key().toString());
	}
	QVERIFY(keys.contains(QStringLiteral("F5")));
	QVERIFY(keys.contains(QStringLiteral("Alt+X")));
	document.close();
}

void TestDatabaseQuery::documentRestoresStateFromContext() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	environment.addType(QStringLiteral("beta"));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	const auto context = environment.controller->globalContext()
		->createDocumentContext(QStringLiteral("database-query"));
	context->setVariable(QStringLiteral("query"),
		QStringLiteral("SELECT 42 AS answer"));
	// Сохранённая база после перезапуска ещё не открыта: документ открывает
	// её сам и выбирает в комбо.
	context->setVariable(QStringLiteral("database"), QStringLiteral("alpha"));
	document.setContext(context);

	QCOMPARE(document.editor()->text(), QStringLiteral("SELECT 42 AS answer"));
	QVERIFY(!document.editor()->isModified());
	QCOMPARE(document.databaseCombo()->count(), 1);
	QCOMPARE(document.databaseCombo()->currentText(), QStringLiteral("alpha"));
	QVERIFY(document.executeQuery());
	QCOMPARE(document.widget()->resultTable()->rowCount(), 1);
	QCOMPARE(document.widget()->resultTable()->item(0, 0)->text(),
		QStringLiteral("42"));

	QVERIFY(environment.databases->connection(QStringLiteral("beta")));
	QCOMPARE(document.databaseCombo()->count(), 2);
	document.databaseCombo()->setCurrentIndex(
		document.databaseCombo()->findText(QStringLiteral("beta")));
	QCOMPARE(context->variable(QStringLiteral("database")).toString(),
		QStringLiteral("beta"));
	QCOMPARE(environment.databases->openedConnection(
		document.widget()->selectedDatabaseKey()),
		environment.databases->connection(QStringLiteral("beta")));

	// Внешнее изменение переменной query применяется к редактору.
	context->setVariable(QStringLiteral("query"), QStringLiteral("SELECT 7"));
	QCOMPARE(document.editor()->text(), QStringLiteral("SELECT 7"));
}

void TestDatabaseQuery::applicationCloseKeepsStateWithoutPrompt() {
	TestEnvironment environment;
	environment.addType(QStringLiteral("alpha"));
	QVERIFY(environment.openWithSampleTable(QStringLiteral("alpha")));

	DatabaseQueryDocument document(environment.databases.get(),
		environment.languages.get(), nullptr);
	const auto context = environment.controller->globalContext()
		->createDocumentContext(QStringLiteral("database-query-close"));
	document.setContext(context);
	QCOMPARE(document.databaseCombo()->currentText(), QStringLiteral("alpha"));

	document.editor()->setText(QStringLiteral("SELECT 1;"));
	document.editor()->setCursorPosition(0, document.editor()->lineText(0).size());
	QVERIFY(document.editor()->insertText(QStringLiteral("\nSELECT 2;")));
	QVERIFY(document.isModified());

	// MainWindow сохраняет сессии до закрытия документов и вызывает
	// flushDocumentVariables(): запрос и выбранная база попадают в контекст.
	document.flushDocumentVariables();
	QCOMPARE(context->variable(QStringLiteral("query")).toString(),
		document.editor()->text());
	QCOMPARE(context->variable(QStringLiteral("database")).toString(),
		document.databaseCombo()->currentText());

	DatabaseQueryDocumentMetadata metadata;
	const QStringList restore = metadata.restoreVariables();
	QVERIFY(restore.contains(QStringLiteral("query")));
	QVERIFY(restore.contains(QStringLiteral("database")));

	// При завершении приложения диалог не показывается: документ закрывается
	// сразу, а состояние остаётся в контексте для сессии.
	QCoreApplication::instance()->setProperty(
		"redcomplex.applicationClosing", true);
	QVERIFY(document.maybeClose());
	QCoreApplication::instance()->setProperty(
		"redcomplex.applicationClosing", false);

	// Восстановление сессии создаёт новый документ с теми же переменными.
	DatabaseQueryDocument restored(environment.databases.get(),
		environment.languages.get(), nullptr);
	const auto restoredContext = environment.controller->globalContext()
		->createDocumentContext(QStringLiteral("database-query-restored"));
	restoredContext->setVariable(QStringLiteral("query"),
		context->variable(QStringLiteral("query")));
	restoredContext->setVariable(QStringLiteral("database"),
		context->variable(QStringLiteral("database")));
	restored.setContext(restoredContext);
	QCOMPARE(restored.editor()->text(), document.editor()->text());
	QCOMPARE(restored.databaseCombo()->currentText(), QStringLiteral("alpha"));
}

QTEST_MAIN(TestDatabaseQuery)
#include "test_database_query.moc"
#include <QGuiApplication>
