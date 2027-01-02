#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Libs/Base/background_task_registry.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/DataStream/paged_text/text_layout.h"
#include "Libs/BaseWidgets/editor/navigation/text_navigation.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/editor/widgets/replace_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_highlighter.h"
#include "Libs/BaseWidgets/editor/widgets/fold_theme.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_renderer.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"
#include "Libs/Resources/resources.h"
#include "basewidgets/test_language_database.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCodec>
#include <QDataStream>
#include <QIODevice>
#include <QTextDocument>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <QWheelEvent>
#include <QtMath>
#include <QtTest/QtTest>

class TestPagedTextEditor : public QObject {
	Q_OBJECT

private slots:
	void initTestCase();
	void cleanupTestCase();
	void opensLargeFileInBackground();
	void selectionAndCursor();
	void searchCountsInBackground();
	void searchJumpWithWordWrapKeepsMatchVisible();
	void searchFindsAfterTabs();
	void exposesSearchProperties();
	void fontSizeAndWordWrap();
	void frozenEditorKeepsFontSizeAndScroll();
	void embeddedEditorIgnoresMouseGestures();
	void frozenEditorKeepsMouseSelectionByDefault();
	void selectionAutoScrollIsSeparateSwitch();
	void selectionOffsetsDoNotScrollView();
	void offsetAtMatchesTextPositions();
	void contentHeightCountsContentMargins();
	void gutterClickSelectsLine();
	void longLineLoadsHorizontally();
	void gutterStaysOutsideHorizontalScroll();
	void caretAtLineStartIsVisibleNextToGutter();
	void caretStaysVisibleWhenScrolledHorizontally();
	void cursorLineHighlightCanBeToggled();
	void cursorLineHighlightInDocumentProperties();
	void shiftSelectionCrossesLines();
	void highlightingSpansByRules();
	void searchReportsBackgroundProgress();
	void documentRegistersTasksInControllerRegistry();
	void ctrlFShowsSearchBar();
	void switchFileUpdatesTitle();
	void reopensInAnotherEncoding();
	void reportsUnsupportedEncoding();
	void changesEncodingOfUnsavedDocument();
	void changesEncodingOfModifiedFile();
	void insertTextAndUndo();
	void enterAndBackspaceChangeLines();
	void pasteFromClipboard();
	void cutCopiesToClipboard();
	void typingMergesIntoOneUndoStep();
	void modifiedPagesMap();
	void saveWritesModifications();
	void saveKeepsHistory();
	void saveKeepsCrlf();
	void saveKeepsBom();
	void saveAsCreatesFile();
	void saveAsKeepsHistoryOfNewDocument();
	void undoRestoresAcrossPageBoundary();
	void deleteAllPagesAndUndo();
	void selectAllKeepsScrollPosition();
	void readOnlyBlocksEditing();
	void searchReflectsEdits();
	void documentTracksModificationAndSaves();
	void startsEditableWithoutFile();
	void documentStartsEditableWithoutFile();
	void spillsDirtyPagesToTemporaryFile();
	void spilledBufferSaves();
	void spillFileIsRemovedAutomatically();
	void newDocumentSpillsLargeContent();
	void formatsUnsavedDocumentInMemory();
	void formatsModifiedDocumentWithoutTouchingFile();
	void formatsSavedDocumentInPlace();
	void restoresCachedStateAndHistory();
	void restoreRecoversZeroMaxLineLength();
	void readingMarginsConstrainContent();
	void foldingCollapsesBlock();
	void foldingJsonBrackets();
	void foldingXmlElements();
	void foldingYamlIndentation();
	void foldingUpdatesIncrementallyAfterEdit();
	void foldingNestedBlocksCanBeDisabled();
	void foldingKeepsVisibleArea();
	void adjacentFoldedBlocksStaySeparate();
	void foldingFromClosingButtonKeepsBottom();
	void embeddedFoldingCanBeDisabled();
	void blockHighlightIsBelowText();
	void foldThemeLoadsColors();
	void markStripDrawsCursorTokenAndSearchColumns();
	void enterKeepsIndentation();
	void enterIndentsAfterOpeningBracket();
	void replaceDialogDoesNotBuildAllLargeResults();
	void replaceDialogPaginatesResults();
	void replaceDialogSearchFromDialogBuildsFirstPage();
	void replaceAllIsSingleUndoStep();
	void applicationCloseDoesNotAskForUnsavedDocument();
	void formatsSharedBufferInMemory();
	void globalTextOptionsApply();
	void tabSettingsAndSaveConversion();
	void tokenNavigationAndScrolling();
	void ctrlEnterInsertsLineAbove();
	void ctrlBackspaceDeleteByTokens();
	void blockSelectionSkipsShortLines();
	void tabKeepsFocusAndIndents();
	void editorMouseDetails();
	void selectionStaysVisibleOverHighlight();
	void embeddedHighlightingMatchesLanguageRules();
	void htmlEmbeddedBlocks();
	void documentsReactToModifications();
	void multiCursorManagement();
	void ctrlDDuplicatesLine();
	void copyAndCutWholeLine();
	void blockSelectionWithShiftAlt();
	void multiCursorPasteDistributesLines();
	void tabIndentsFullySelectedLines();
	void shiftTabRemovesLeadingTab();
	void altUpDownMovesLinesKeepSelection();
	void altShiftVerticalLinePlacesCursors();
	void ctrlDDuplicatesSelectionAndLines();
	void ctrlLDeletesLineWithoutClipboard();
	void gutterSelectionByDrag();
	void embeddedTextViewApi();
	void documentDataModeSavesToContext();
	void documentPathHasLocationAliasAndTitle();

private:
	/// Невидимое окно-владелец: без видимого top-level окна OLE-буфер обмена
	/// Windows иногда отказывает в OpenClipboard, и тесты копирования падают
	/// в зависимости от того, запущено ли рядом приложение.
	QWidget* clipboardOwner = nullptr;
};

namespace {

/// Test resources and language service built from the reference configuration.
class TestLanguages {
public:
	TestLanguages() {
		database = std::make_unique<TestLanguageDatabase>();
		service = database->service();
	}

	const HighlightLanguage* language(const QString& id) const {
		return service ? service->language(id) : nullptr;
	}

	Resources* resources() {
		return database ? database->resourcesPtr() : nullptr;
	}

	std::unique_ptr<TestLanguageDatabase> database;
	LanguageService* service = nullptr;
};
class TestFormatPlugin : public FormatterPlugin {
public:
	QString mimeType() const override {
		return QStringLiteral("application/json");
	}

	void formatAsync(const QString& text) override {
		QString formatted = text;
		formatted.replace(QStringLiteral("bad"), QStringLiteral("good"));
		emit formattingFinished(formatted);
	}

	void stop() override {
	}
};

/// Подставляемая стратегия: Ctrl+Left/Right прыгает к краю строки.
class TestEdgeNavigationStrategy : public ITextNavigationStrategy {
public:
	QString id() const override {
		return QStringLiteral("test-edges");
	}
	QString title() const override {
		return QStringLiteral("К краям строки");
	}
	int columnAfterMove(const QString& line, int column, int direction) const override {
		Q_UNUSED(column);
		return direction < 0 ? 0 : line.size();
	}
};

int editorGutterWidth(const PagedTextEditor& editor) {
	const int digits = qMax(2, QString::number(qMax(1, editor.lineCount())).size());
	// Колонка номеров строк, полоса отметок (3 отметки по 3 пикселя и два
	// промежутка по 2) и отдельная линейка кнопок блоков (2×16).
	return editor.fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits + 14
		+ 13 + 32;
}

#ifdef Q_OS_WIN
const QByteArray kTestNewline = QByteArrayLiteral("\r\n");
#else
const QByteArray kTestNewline = QByteArrayLiteral("\n");
#endif

QString makeLine(int index) {
	return QStringLiteral("line %1: quick brown fox jumps over the lazy dog")
		.arg(index, 6, 10, QLatin1Char('0'));
}

QStringList makeLines(int count) {
	QStringList lines;
	lines.reserve(count);
	for (int i = 0; i < count; i++) {
		lines.append(makeLine(i));
	}
	return lines;
}

QString writeTextFile(const QString& dirPath, const QString& name,
	const QByteArray& data) {
	const QString path = QDir(dirPath).filePath(name);
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return QString();
	}
	file.write(data);
	file.close();
	return path;
}

QByteArray readAllBytes(const QString& path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	return file.readAll();
}

/// Контроллер без команд и сервисов: нужен только глобальный контекст
/// с системными параметрами.
class TestCommandController : public DocumentsUiController {
public:
	TestCommandController() : DocumentsUiController(nullptr, nullptr) {}
	~TestCommandController() override = default;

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

void TestPagedTextEditor::initTestCase() {
	clipboardOwner = new QWidget();
	clipboardOwner->setWindowTitle(QStringLiteral("TestPagedTextEditor"));
	clipboardOwner->resize(200, 100);
	clipboardOwner->show();
	QTest::qWait(50);
}

void TestPagedTextEditor::cleanupTestCase() {
	delete clipboardOwner;
	clipboardOwner = nullptr;
}

void TestPagedTextEditor::opensLargeFileInBackground() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("large.txt"));

	const int lineCount = 20000;
	QStringList lines;
	lines.reserve(lineCount);
	for (int i = 0; i < lineCount; i++) {
		lines.append(makeLine(i));
	}

	const QByteArray data = lines.join(QLatin1Char('\n')).toUtf8();
	QCOMPARE(data.count('\n'), lineCount - 1);

	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	QCOMPARE(file.write(data), static_cast<qint64>(data.size()));
	file.close();
	QCOMPARE(QFileInfo(path).size(), static_cast<qint64>(data.size()));

	PagedTextEditor editor;
	editor.resize(900, 600);

	QSignalSpy finished(&editor, &PagedTextEditor::indexingFinished);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);
	QCOMPARE(finished.count(), 1);
	QVERIFY(finished.first().at(0).toBool());

	QCOMPARE(editor.lineCount(), lineCount);
	QCOMPARE(editor.lineText(0), lines.first());
	QCOMPARE(editor.lineText(lineCount - 1), lines.last());
	QCOMPARE(editor.maxLineLength(), lines.first().size());

	// Прокрутка к середине: страница читается с диска по требованию.
	editor.verticalScrollBar()->setValue(10000);
	QCOMPARE(editor.firstVisibleLine(), 10000);
	QCOMPARE(editor.lineText(10000), lines.at(10000));

	// В памяти кэш страниц, а не весь файл: после перехода доступны
	// строки из загруженной страницы.
	QCOMPARE(editor.lineText(10001), lines.at(10001));
}

void TestPagedTextEditor::selectionAndCursor() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("select.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("alpha beta gamma\ndelta epsilon\n");
	file.close();

	PagedTextEditor editor;
	editor.resize(800, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 6);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 6);

	// Выделение от «beta» до конца слова.
	editor.setCursorPosition(0, 10, true);
	QCOMPARE(editor.selectedText(), QStringLiteral("beta"));

	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 0, true);
	QCOMPARE(editor.selectedText(), QStringLiteral("alpha beta gamma\n"));
}

void TestPagedTextEditor::searchCountsInBackground() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("search.txt"));

	QStringList lines;
	for (int i = 0; i < 500; i++) {
		lines.append(QStringLiteral("needle %1 needle").arg(i));
	}
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(800, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setSearchQuery(QStringLiteral("needle"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 1000, 15000);
	QVERIFY(editor.currentSearchIndex() >= 0);

	QSignalSpy currentSpy(&editor, &PagedTextEditor::searchCurrentChanged);
	editor.setCursorPosition(250, 0);
	QVERIFY(currentSpy.count() > 0);
	QCOMPARE(currentSpy.last().at(0).toInt(), 500);
	QCOMPARE(currentSpy.last().at(1).toInt(), 1000);

	editor.searchNext();
	QVERIFY(editor.currentSearchIndex() >= 0);
	QVERIFY(!editor.selectedText().isEmpty());

	editor.setSearchQuery(QString());
	QCOMPARE(editor.searchMatchCount(), 0);
}

void TestPagedTextEditor::searchJumpWithWordWrapKeepsMatchVisible() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("wrap-search.txt"));

	QStringList lines;
	for (int i = 0; i < 40; i++) {
		lines.append(QStringLiteral("line %1 with a very long prefix before needle "
			"and some trailing text after it").arg(i));
	}
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(260, 240);
	editor.setWordWrap(true);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setSearchQuery(QStringLiteral("needle"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 40, 10000);

	for (int i = 0; i < 12; i++) {
		editor.searchNext();
		QVERIFY2(editor.isCursorVisible(),
			qPrintable(QStringLiteral("match %1 is outside the viewport").arg(i)));
	}
}

void TestPagedTextEditor::searchFindsAfterTabs() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("ninja.log"));

	// Строка в стиле .ninja_log: поля разделены табуляцией.
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("0\t1\t2\tRedComplexBase\tbuild\n"
		"4\t5\t6\tLibs\tproj\n");
	file.close();

	PagedTextEditor editor;
	editor.resize(800, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setSearchQuery(QStringLiteral("build"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 1, 10000);
	QVERIFY(editor.currentSearchIndex() >= 0);
	// Выделение и копирование идут по исходным колонкам, таб — один символ.
	QCOMPARE(editor.selectedText(), QStringLiteral("build"));

	editor.setSearchQuery(QStringLiteral("Libs"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 1, 10000);
	QCOMPARE(editor.selectedText(), QStringLiteral("Libs"));

	// После ручного переноса курсора переход идёт от него, а не от старой
	// позиции поиска.
	editor.setSearchQuery(QStringLiteral("build"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 1, 10000);
	editor.setCursorPosition(1, 0);
	editor.searchNext();
	QCOMPARE(editor.selectedText(), QStringLiteral("build"));
}

void TestPagedTextEditor::exposesSearchProperties() {
	PagedTextDocument document;
	const auto groups = document.createPropertyGroups(nullptr);
	QCOMPARE(groups.size(), 3);
	QCOMPARE(groups.at(0).id, QStringLiteral("info"));
	QCOMPARE(groups.at(1).id, QStringLiteral("search"));
	QCOMPARE(groups.at(1).title, QStringLiteral("Параметры поиска"));
	QVERIFY(groups.at(1).editor);
	QCOMPARE(groups.at(2).id, QStringLiteral("blocks"));
	QCOMPARE(groups.at(2).title, QStringLiteral("Блоки текста"));
	QVERIFY(groups.at(2).editor);
}

void TestPagedTextEditor::fontSizeAndWordWrap() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("wrap.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("short\nvery long line that should be wrapped when word wrap is enabled");
	file.close();

	PagedTextEditor editor;
	editor.resize(320, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	QVERIFY(!editor.wordWrap());
	editor.setWordWrap(true);
	QVERIFY(editor.wordWrap());
	QCOMPARE(editor.lineCount(), 2);

	const int size = editor.fontSize();
	QWheelEvent wheel(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(editor.viewport(), &wheel);
	QCOMPARE(editor.fontSize(), size + 1);
	editor.setWordWrap(false);
	QVERIFY(!editor.wordWrap());

	QVERIFY(editor.lineNumbersVisible());
	editor.setLineNumbersVisible(false);
	QVERIFY(!editor.lineNumbersVisible());
	editor.setLineNumbersVisible(true);
	QVERIFY(editor.lineNumbersVisible());
}

void TestPagedTextEditor::frozenEditorKeepsFontSizeAndScroll() {
	// Given: замороженный редактор с длинным текстом и колесом над ним.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("frozen.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	QStringList lines;
	for (int index = 0; index < 200; index++) {
		lines.append(QStringLiteral("line %1").arg(index));
	}
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(320, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setReadOnly(true);
	editor.setFrozen(true);
	editor.show();
	QApplication::processEvents();

	const int size = editor.fontSize();
	const int scroll = editor.verticalScrollBar()->value();

	// When: Ctrl+колесо над текстом.
	QWheelEvent zoom(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, -120), Qt::NoButton, Qt::ControlModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(editor.viewport(), &zoom);

	// Then: масштаб не поменялся — замороженный редактор размер не трогает.
	QCOMPARE(editor.fontSize(), size);
	QVERIFY(!zoom.isAccepted());

	// When: обычное колесо и клавиша прокрутки.
	QWheelEvent wheel(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(editor.viewport(), &wheel);
	QKeyEvent pageDown(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
	QApplication::sendEvent(&editor, &pageDown);
	QApplication::processEvents();

	// Then: текст не прокручен, событии не приняты: жест ушёл владельцу.
	QCOMPARE(editor.verticalScrollBar()->value(), scroll);
	QVERIFY(!wheel.isAccepted());
	QVERIFY(!pageDown.isAccepted());

	// Then: правки запрещены, но копирование остаётся.
	QVERIFY(editor.isReadOnly());
	QVERIFY(editor.isFrozen());

	// When: редактор разморожен.
	editor.setFrozen(false);
	QVERIFY(!editor.isFrozen());
	const int before = editor.fontSize();
	QWheelEvent again(QPointF(10, 10), QPointF(10, 10), QPoint(),
		QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
		Qt::NoScrollPhase, false);
	QApplication::sendEvent(editor.viewport(), &again);

	// Then: размер шрифта снова меняется колесом.
	QCOMPARE(editor.fontSize(), before + 1);
}

void TestPagedTextEditor::embeddedEditorIgnoresMouseGestures() {
	// Given: встроенный редактор как блок кода в карточке: заморожен, мышью
	// не выделяет, автопрокрутки нет.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("frozen_mouse.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	QStringList lines;
	for (int index = 0; index < 60; index++) {
		lines.append(QStringLiteral("строка %1 с текстом").arg(index));
	}
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(420, 3000);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setReadOnly(true);
	editor.setFrozen(true);
	editor.setMouseSelectionEnabled(false);
	editor.setSelectionAutoScrollEnabled(false);
	editor.show();
	QApplication::processEvents();

	QVERIFY(!editor.isMouseSelectionEnabled());
	QVERIFY(!editor.isSelectionAutoScrollEnabled());

	const int cursorLine = editor.cursorLine();
	const int cursorColumn = editor.cursorColumn();
	const int scroll = editor.verticalScrollBar()->value();

	// When: щелчок мышью по тексту.
	QMouseEvent press(QEvent::MouseButtonPress, QPointF(60, 40),
		QPointF(60, 40), editor.viewport()->mapToGlobal(QPointF(60, 40)),
		Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(editor.viewport(), &press);

	// Then: курсор не переставился и выделения нет — жест не наш.
	QCOMPARE(editor.cursorLine(), cursorLine);
	QCOMPARE(editor.cursorColumn(), cursorColumn);
	QVERIFY(!editor.hasSelection());

	// When: протяжка вниз за пределы области (автоскролл выделения).
	QMouseEvent move(QEvent::MouseMove, QPointF(60, -200),
		QPointF(60, -200), editor.viewport()->mapToGlobal(QPointF(60, -200)),
		Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(editor.viewport(), &move);
	QApplication::processEvents();

	// Then: текст не прокрутился и выделения не появилось.
	QCOMPARE(editor.verticalScrollBar()->value(), scroll);
	QVERIFY(!editor.hasSelection());
}

void TestPagedTextEditor::frozenEditorKeepsMouseSelectionByDefault() {
	// Given: замороженный редактор, но мышиное выделение не выключено
	// владельцем (так бывает у панели просмотра, встроенной в ленту).
	PagedTextEditor editor;
	editor.resize(420, 300);
	editor.show();
	QApplication::processEvents();
	QVERIFY(editor.setText(QStringLiteral("первая строка\nвторая строка")));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setReadOnly(true);
	editor.setFrozen(true);
	QApplication::processEvents();

	// Then: заморозка сама по себе мышь не отключает.
	QVERIFY(editor.isMouseSelectionEnabled());
	QVERIFY(editor.isSelectionAutoScrollEnabled());

	// When: протяжка мышью по первой строке.
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(6, 4));
	QTest::mouseMove(editor.viewport(), QPoint(80, 4));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(80, 4));
	QApplication::processEvents();

	// Then: выделение появилось — это обычный, просто неизменяемый просмотр.
	QVERIFY(editor.hasSelection());
}

void TestPagedTextEditor::selectionAutoScrollIsSeparateSwitch() {
	// Given: редактор с длинным текстом и включённым выделением мышью, но
	// без автопрокрутки — так работает блок кода в карточке.
	PagedTextEditor editor;
	editor.resize(420, 160);
	// Без полосы номеров строк: щелчок слева попал бы в неё и пошёл бы
	// другим путём (выделение строк целиком).
	editor.setLineNumbersVisible(false);
	editor.show();
	QApplication::processEvents();
	QStringList lines;
	for (int index = 0; index < 200; index++) {
		lines.append(QStringLiteral("строка %1").arg(index));
	}
	QVERIFY(editor.setText(lines.join(QLatin1Char('\n'))));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setReadOnly(true);
	editor.setSelectionAutoScrollEnabled(false);
	editor.setCursorPosition(0, 0);
	editor.verticalScrollBar()->setValue(0);
	QApplication::processEvents();

	const int scroll = editor.verticalScrollBar()->value();

	// When: нажатие в тексте и протяжка далеко вниз за пределы области.
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(6, 4));
	QTest::mouseMove(editor.viewport(), QPoint(6, 900));
	QApplication::processEvents();

	// Then: вид не прокрутился — автопрокрутка выключена, хотя выделение
	// продолжает расти.
	QCOMPARE(editor.verticalScrollBar()->value(), scroll);
	QVERIFY(editor.hasSelection());

	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(6, 900));

	// When: автопрокрутку включили и повторили жест.
	editor.setSelectionAutoScrollEnabled(true);
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(6, 4));
	QTest::mouseMove(editor.viewport(), QPoint(6, 900));
	QApplication::processEvents();

	// Then: теперь текст подкручивается за рукой.
	QVERIFY(editor.verticalScrollBar()->value() > scroll);
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(6, 900));
}

void TestPagedTextEditor::selectionOffsetsDoNotScrollView() {
	// Given: редактор с длинным текстом, вид стоит в начале.
	PagedTextEditor editor;
	editor.resize(420, 160);
	editor.show();
	QApplication::processEvents();
	QStringList lines;
	for (int index = 0; index < 200; index++) {
		lines.append(QStringLiteral("строка %1").arg(index));
	}
	const QString content = lines.join(QLatin1Char('\n'));
	QVERIFY(editor.setText(content));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setReadOnly(true);
	editor.setCursorPosition(0, 0);
	editor.verticalScrollBar()->setValue(0);
	QApplication::processEvents();
	const int scroll = editor.verticalScrollBar()->value();

	// When: владелец задаёт диапазон в середине текста.
	editor.setSelectionOffsets(50, 400);
	QApplication::processEvents();

	// Then: вид не сдвинулся — иначе выделение в карточке крутило бы ленту.
	QCOMPARE(editor.verticalScrollBar()->value(), scroll);

	// Then: диапазон стал выделением и отдаётся как кусок текста.
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), content.mid(50, 350));

	// Then: пустой диапазон снимает выделение.
	editor.setSelectionOffsets(0, 0);
	QVERIFY(!editor.hasSelection());
}

void TestPagedTextEditor::offsetAtMatchesTextPositions() {
	// Given: редактор без файла с тремя строками и известной раскладкой.
	PagedTextEditor editor;
	editor.resize(420, 200);
	editor.setLineNumbersVisible(false);
	editor.setContentMargins(QMargins(0, 0, 0, 0));
	editor.setWordWrap(false);
	editor.show();
	QApplication::processEvents();
	QVERIFY(editor.setText(QStringLiteral("abc\ndef\ngh")));
	editor.setCursorPosition(0, 0);
	editor.verticalScrollBar()->setValue(0);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QApplication::processEvents();

	const int lineHeight = QFontMetrics(editor.font()).lineSpacing();

	// Then: начало Текста — позиция 0, середина второй строки — после 'd'.
	QCOMPARE(editor.offsetAt(QPoint(0, 0)), 0);
	QCOMPARE(editor.offsetAt(QPoint(0, lineHeight)), 4);

	// Then: точка выше текста — начало, ниже — конец.
	QCOMPARE(editor.offsetAt(QPoint(0, -500)), 0);
	QCOMPARE(editor.offsetAt(QPoint(0, 5000)), editor.text().size());
}

void TestPagedTextEditor::contentHeightCountsContentMargins() {
	// Given: встроенный редактор с отступами содержимого, как блок кода в
	// карточке ленты.
	PagedTextEditor editor;
	editor.resize(400, 2000);
	editor.setWordWrap(true);
	editor.setLineNumbersVisible(true);
	editor.setContentMargins(QMargins(6, 4, 6, 4));
	editor.show();
	QApplication::processEvents();

	QStringList lines;
	for (int index = 0; index < 20; index++) {
		lines.append(QStringLiteral("строка кода %1").arg(index));
	}
	QVERIFY(editor.setText(lines.join(QLatin1Char('\n'))));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QApplication::processEvents();

	// Then: высота содержимого включает верхний и нижний отступы: иначе
	// первая и последняя строки срезаны.
	const int height = editor.contentHeightForWidth(400);
	const int lineHeight = QFontMetrics(editor.font()).height();
	QVERIFY(height >= lineHeight * 20);
	QVERIFY(height >= lineHeight * 20 + 8);

	// Then: растущее число строк увеличивает высоту ровно на строку.
	const int single = editor.contentHeightForWidth(400);
	QVERIFY(editor.setText(QStringLiteral("одна строка")));
	QApplication::processEvents();
	const int one = editor.contentHeightForWidth(400);
	QVERIFY(single > one);
	QCOMPARE(one, lineHeight + 8);

	// Then: ширина уже — перенос и большая высота.
	QVERIFY(editor.contentHeightForWidth(80) >= one);
}

void TestPagedTextEditor::gutterClickSelectsLine() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("gutter.txt"));
	const QString longLine = QStringLiteral(
		"first line that is long enough to wrap into several visual rows when narrow");
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write((longLine + "\nsecond line\n").toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(220, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setWordWrap(true);

	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(3, 4));
	QCOMPARE(editor.selectedText(), longLine);
	QCOMPARE(editor.cursorLine(), 0);

	// Клик по второй экранной строке переноса должен попадать в её колонку,
	// а не в начало логической строки.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(80, 20));
	QCOMPARE(editor.cursorLine(), 0);
	QVERIFY(editor.cursorColumn() > 10);

	// Стрелки вверх/вниз ходят по экранным строкам переноса. Число строк
	// зависит от метрик шрифта, поэтому проверяем переход относительно
	// фактической строки, а не фиксированный индекс.
	editor.setCursorPosition(0, 30);
	const int rowAtColumn = editor.cursorVisualRow();
	QVERIFY(rowAtColumn > 0);
	QTest::keyClick(&editor, Qt::Key_Up);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorVisualRow(), rowAtColumn - 1);
	QTest::keyClick(&editor, Qt::Key_Down);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorVisualRow(), rowAtColumn);
}

void TestPagedTextEditor::longLineLoadsHorizontally() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("longline.txt"));
	const QString longLine(5000, QLatin1Char('x'));

	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(longLine.toUtf8());
	file.close();

	PagedTextEditor editor;
	editor.resize(600, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	QCOMPARE(editor.lineText(0).size(), 5000);
	QVERIFY(editor.displayedLineText(0).size() < longLine.size());

	QVERIFY(editor.horizontalScrollBar()->maximum() > 0);
	const int before = editor.displayedLineText(0).size();
	editor.horizontalScrollBar()->setValue(editor.horizontalScrollBar()->maximum());
	QTRY_VERIFY(editor.displayedLineText(0).size() > before);
	QCOMPARE(editor.lineText(0).size(), 5000);
}

void TestPagedTextEditor::blockHighlightIsBelowText() {
	QImage image(200, 80, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::Highlight, QColor(255, 0, 0));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 2;
	model.gutterWidth = 0;
	model.blockHighlightStart = 0;
	model.blockHighlightEnd = 1;
	model.displayLine = [](int line) {
		return QStringLiteral("line %1").arg(line);
	};
	model.rawLine = model.displayLine;

	PagedTextRenderer::paint(painter, model);
	painter.end();

	// Фон блока окрашен даже далеко от текста, но остаётся полупрозрачным:
	// текст и остальные слои рисуются поверх него.
	const QColor blockPixel = image.pixelColor(180, 2);
	const QColor outsidePixel = image.pixelColor(180, 70);
	QVERIFY(blockPixel.red() > outsidePixel.red());
	QVERIFY(blockPixel.red() < 200);
}

void TestPagedTextEditor::foldThemeLoadsColors() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	QFile file(QDir(dir.path()).filePath(QStringLiteral("fold.yaml")));
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
	file.write(
		"fold:\n"
		"  blockBackground: \"#44112233\"\n"
		"  foldedBorder: [10, 20, 30, 200]\n"
		"  endGlyph: \"#abcdef\"\n");
	file.close();

	const FoldTheme theme = FoldTheme::loadFromThemeDirectory(dir.path());
	QCOMPARE(theme.blockBackground(), QColor(0x11, 0x22, 0x33, 0x44));
	QCOMPARE(theme.foldedBorder(), QColor(10, 20, 30, 200));
	QCOMPARE(theme.endGlyph(), QColor(QStringLiteral("#abcdef")));
}

void TestPagedTextEditor::markStripDrawsCursorTokenAndSearchColumns() {
	const int lineHeight = QFontMetrics(QFont(QStringLiteral("Consolas"), 12))
		.height();
	QImage image(240, 2 * lineHeight, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::Highlight, QColor(0, 0, 120));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 2;
	// Раскладка gutter: номера строк (20), полоса отметок (13) и кнопки (32).
	model.markStripLeft = 20;
	model.markStripWidth = 13;
	model.foldGutterOffset = 33;
	model.foldGutterWidth = 32;
	model.gutterWidth = 65;
	model.lineNumbers = true;
	model.wrapped = false;
	model.displayLine = [](int line) {
		return line == 0 ? QStringLiteral("hello hello")
			: QStringLiteral("world");
	};
	model.rawLine = model.displayLine;
	// Курсор в начале первой строки даёт отметку левой колонки.
	model.carets.append({ 0, 0 });
	model.token = QStringLiteral("hello");
	QVector<PagedSearchMatch> matches;
	matches.append({ 1, 0, 5 });
	model.searchMatches = &matches;

	PagedTextRenderer::paint(painter, model);
	painter.end();

	const auto markPixel = [&image, lineHeight](int column, int line) {
		// Колонки полосы: отметка шириной 3 и промежуток 2.
		const int x = 20 + column * 5 + 1;
		return image.pixelColor(x, line * lineHeight + lineHeight / 2);
	};
	const FoldTheme theme;
	QCOMPARE(markPixel(0, 0), theme.cursorMark());
	QCOMPARE(markPixel(1, 0), theme.tokenMark());
	// На первой строке поиска нет: правая колонка остаётся подложкой gutter.
	QCOMPARE(markPixel(2, 0), theme.gutterBackground());
	QCOMPARE(markPixel(2, 1), theme.searchMark());
	// На второй строке нет курсора и вхождений выделенного слова.
	QCOMPARE(markPixel(0, 1), theme.gutterBackground());
	QCOMPARE(markPixel(1, 1), theme.gutterBackground());
	// Полоса отметок не сдвигает текст: он начинается за gutter.
	QVERIFY(image.pixelColor(model.gutterWidth + 2, lineHeight / 2).red() > 100);
}

void TestPagedTextEditor::gutterStaysOutsideHorizontalScroll() {
	QImage image(200, 40, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::AlternateBase, QColor(60, 60, 60));
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::PlaceholderText, QColor(90, 90, 90));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 1;
	model.gutterWidth = 32;
	model.lineNumbers = true;
	model.wrapped = false;
	model.horizontalScroll = 40;
	const QString line = QStringLiteral(
		"0123456789012345678901234567890123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ");
	model.displayLine = [line](int) { return line; };
	model.rawLine = model.displayLine;

	PagedTextRenderer::paint(painter, model);
	painter.end();

	// В области номеров строк нет белых пикселей текста: только фон и номер.
	// Без прижима прокрученная строка рисовалась бы поверх номеров.
	for (int x = 0; x < model.gutterWidth - 1; x++) {
		for (int y = 0; y < image.height(); y++) {
			const QColor pixel = image.pixelColor(x, y);
			QVERIFY2(pixel.red() < 240,
				qPrintable(QStringLiteral("текст наложился на номера строк: "
					"(%1, %2) = %3").arg(x).arg(y).arg(pixel.name())));
		}
	}

	// Правее gutter текст виден: прокрутка прокручивает текст, а не номера.
	bool hasText = false;
	for (int x = model.gutterWidth + 1; x < image.width() && !hasText; x++) {
		for (int y = 0; y < image.height() && !hasText; y++) {
			hasText = image.pixelColor(x, y).red() > 240;
		}
	}
	QVERIFY(hasText);
}

void TestPagedTextEditor::caretAtLineStartIsVisibleNextToGutter() {
	QImage image(160, 40, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::AlternateBase, QColor(60, 60, 60));
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::PlaceholderText, QColor(90, 90, 90));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 1;
	model.gutterWidth = 32;
	model.lineNumbers = true;
	model.wrapped = false;
	model.hasFocus = true;
	// Пустая строка: кроме каретки в начале строки, у gutter ничего нет.
	model.displayLine = [](int) { return QString(); };
	model.rawLine = model.displayLine;
	model.carets.append({ 0, 0 });

	PagedTextRenderer::paint(painter, model);
	painter.end();

	// Каретка стоит на границе gutter: она не должна пропадать под его
	// областью.
	bool visible = false;
	for (int x = model.gutterWidth - 1;
		x <= model.gutterWidth + 1 && !visible; x++) {
		for (int y = 0; y < image.height() && !visible; y++) {
			const QColor pixel = image.pixelColor(x, y);
			visible = pixel.red() > 200
				&& pixel.green() > 200 && pixel.blue() > 200;
		}
	}
	QVERIFY2(visible, "каретка в начале строки скрыта областью номеров строк");
}

void TestPagedTextEditor::caretStaysVisibleWhenScrolledHorizontally() {
	QImage image(160, 40, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::AlternateBase, QColor(60, 60, 60));
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::PlaceholderText, QColor(90, 90, 90));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 1;
	model.gutterWidth = 32;
	model.lineNumbers = true;
	model.wrapped = false;
	model.hasFocus = true;
	model.horizontalScroll = 20;
	// Пустая строка: кроме каретки, в области номеров строк ничего нет.
	model.displayLine = [](int) { return QString(); };
	model.rawLine = model.displayLine;
	model.carets.append({ 0, 0 });

	PagedTextRenderer::paint(painter, model);
	painter.end();

	// Каретка в начале строки при прокрутке вправо уходит на область
	// номеров строк (32 - 20 = 12) и должна рисоваться поверх неё.
	const int caretX = model.gutterWidth - model.horizontalScroll;
	bool visible = false;
	for (int x = caretX - 2; x <= caretX + 2 && !visible; x++) {
		for (int y = 0; y < image.height() && !visible; y++) {
			const QColor pixel = image.pixelColor(x, y);
			visible = pixel.red() > 200 && pixel.green() > 200
				&& pixel.blue() > 200;
		}
	}
	QVERIFY2(visible, "каретка в начале строки скрыта под областью номеров "
		"строк");
}

void TestPagedTextEditor::cursorLineHighlightCanBeToggled() {
	QImage image(200, 80, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::Highlight, QColor(220, 0, 0));
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 2;
	model.gutterWidth = 0;
	model.lineNumbers = false;
	model.wrapped = false;
	model.displayLine = [](int line) {
		return line == 0 ? QStringLiteral("first") : QStringLiteral("second");
	};
	model.rawLine = model.displayLine;
	model.carets.append({ 0, 0 });

	const int lineHeight = QFontMetrics(model.font).height();
	const int sampleX = image.width() - 20;

	// Включено по умолчанию: строка с курсором подсвечена, соседняя — нет.
	QVERIFY(model.highlightCursorLines);
	PagedTextRenderer::paint(painter, model);
	painter.end();
	QVERIFY2(image.pixelColor(sampleX, lineHeight / 2).red() > 0,
		"строка с курсором не подсвечена");
	QCOMPARE(image.pixelColor(sampleX, lineHeight + lineHeight / 2).red(), 0);

	// Выключено: подсветка исчезает, остаётся обычный фон.
	QImage plain(200, 80, QImage::Format_ARGB32_Premultiplied);
	plain.fill(Qt::black);
	QPainter plainPainter(&plain);
	model.highlightCursorLines = false;
	PagedTextRenderer::paint(plainPainter, model);
	plainPainter.end();
	QCOMPARE(plain.pixelColor(sampleX, lineHeight / 2).red(), 0);

	// Сам редактор переключает настройку и сообщает об изменении.
	PagedTextEditor editor;
	QVERIFY(editor.isCursorLineHighlightEnabled());
	QSignalSpy changed(&editor, &PagedTextEditor::cursorLineHighlightEnabledChanged);
	editor.setCursorLineHighlightEnabled(false);
	QVERIFY(!editor.isCursorLineHighlightEnabled());
	QCOMPARE(changed.count(), 1);
	editor.setCursorLineHighlightEnabled(true);
	QVERIFY(editor.isCursorLineHighlightEnabled());
	QCOMPARE(changed.count(), 2);
}

void TestPagedTextEditor::cursorLineHighlightInDocumentProperties() {
	PagedTextDocument document;
	auto* editor = document.editor();
	QVERIFY(editor);
	QVERIFY(editor->isCursorLineHighlightEnabled());

	// Параметр находится в свойствах документа и включён по умолчанию.
	auto* properties = document.createPropertiesEditor(&document);
	QVERIFY(properties);
	auto* check = properties->findChild<QCheckBox*>(
		QStringLiteral("PagedCursorLineHighlight"));
	QVERIFY(check);
	QVERIFY(check->isChecked());

	// Выключение в свойствах сразу меняет редактор.
	check->setChecked(false);
	QVERIFY(!editor->isCursorLineHighlightEnabled());
	check->setChecked(true);
	QVERIFY(editor->isCursorLineHighlightEnabled());

	// Изменение из редактора отражается в свойствах.
	editor->setCursorLineHighlightEnabled(false);
	QVERIFY(!check->isChecked());
}

void TestPagedTextEditor::shiftSelectionCrossesLines() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("shift.txt"));
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("one\ntwo\n");
	file.close();

	PagedTextEditor editor;
	editor.resize(400, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 0);
	for (int i = 0; i < 4; i++) {
		QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
	}
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.cursorColumn(), 0);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\n"));

	QTest::keyClick(&editor, Qt::Key_Left, Qt::ShiftModifier);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 3);
	QCOMPARE(editor.selectedText(), QStringLiteral("one"));
}

void TestPagedTextEditor::highlightingSpansByRules() {
	TestLanguages languages;
	const auto* json = languages.language(QStringLiteral("json"));
	QVERIFY(json);

	PagedTextHighlighter highlighter;
	highlighter.setLanguage(json);

	const auto spans = highlighter.spansForLine(QStringLiteral("\"a\": \"b\""));
	QCOMPARE(spans.size(), 2);
	QCOMPARE(spans.at(0).start, 0);
	QCOMPARE(spans.at(0).length, 4);
	QCOMPARE(spans.at(1).start, 5);
	QCOMPARE(spans.at(1).length, 3);

	PagedTextEditor editor;
	QVERIFY(editor.setHighlightingLanguage(json));
	QCOMPARE(editor.highlightingLanguage(), json);
	QVERIFY(!editor.setHighlightingLanguage(json));
}

void TestPagedTextEditor::searchReportsBackgroundProgress() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("background-search.txt"));

	QStringList lines;
	for (int i = 0; i < 20000; i++) {
		lines.append(makeLine(i));
	}
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	BackgroundTaskRegistry tasks;
	PagedTextEditor editor;
	editor.resize(500, 300);
	editor.setBackgroundTaskRegistry(&tasks);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);

	QSignalSpy progress(&editor, &PagedTextEditor::searchProgressChanged);
	editor.setSearchQuery(QStringLiteral("quick"));
	QVERIFY(tasks.taskCount() > 0);
	QTRY_VERIFY_WITH_TIMEOUT(editor.searchMatchCount() > 0, 15000);
	QTRY_COMPARE_WITH_TIMEOUT(tasks.taskCount(), 0, 15000);
	QVERIFY(progress.count() > 0);
}

void TestPagedTextEditor::documentRegistersTasksInControllerRegistry() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("paged-tasks.txt"));

	QStringList lines;
	for (int i = 0; i < 20000; i++) {
		lines.append(makeLine(i));
	}
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(lines.join(QLatin1Char('\n')).toUtf8());
	file.close();

	TestCommandController controller;
	QVERIFY(controller.backgroundTasks() != nullptr);

	// Реестр задач принадлежит контроллеру: документ берёт его из своего
	// контекста и передаёт редактору, глобального синглтона нет.
	PagedTextDocument document;
	document.setContext(controller.globalContext()->createDocumentContext(
		QStringLiteral("paged-tasks")));
	document.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!document.editor()->isIndexing(), 15000);

	document.editor()->setSearchQuery(QStringLiteral("quick"));
	QVERIFY(controller.backgroundTasks()->taskCount() > 0);
	QTRY_COMPARE_WITH_TIMEOUT(controller.backgroundTasks()->taskCount(), 0, 15000);
}

void TestPagedTextEditor::ctrlFShowsSearchBar() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("find.txt"),
			QByteArray("alpha\nbeta\n"));
	QVERIFY(!path.isEmpty());

	PagedTextDocument document;
	document.resize(700, 400);
	document.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!document.editor()->isIndexing(), 10000);

	auto* searchBar = document.findChild<SearchBar*>();
	QVERIFY(searchBar);
	QVERIFY(searchBar->isHidden());

	// Ctrl+F из текста открывает панель поиска и ставит фокус в поле запроса.
	document.show();
	document.activateWindow();
	document.editor()->setFocus();
	QTRY_COMPARE(QApplication::focusWidget(), document.editor());
	QTest::keyClick(document.editor(), Qt::Key_F, Qt::ControlModifier);
	QVERIFY(!searchBar->isHidden());
	QTRY_COMPARE(QApplication::focusWidget(), searchBar->input());
}

void TestPagedTextEditor::switchFileUpdatesTitle() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto first = dir.filePath(QStringLiteral("first.log"));
	const auto second = dir.filePath(QStringLiteral("second.log"));
	for (const auto& path : { first, second }) {
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("line\n");
	}

	PagedTextDocument document;
	document.openFile(first);
	QCOMPARE(document.title(), QStringLiteral("first.log"));

	document.openFile(second);
	QCOMPARE(document.title(), QStringLiteral("second.log"));
}

void TestPagedTextEditor::reopensInAnotherEncoding() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("cp1251.txt"));

	QTextCodec* cp1251 = QTextCodec::codecForName("Windows-1251");
	QVERIFY(cp1251);
	{
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(cp1251->fromUnicode(QStringLiteral("привет\nмир")));
	}

	PagedTextEditor editor;
	editor.resize(800, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QVERIFY(editor.lineText(0) != QStringLiteral("привет"));

	editor.setEncoding(QStringLiteral("Windows-1251"));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.encoding(), QStringLiteral("Windows-1251"));
	QCOMPARE(editor.lineText(0), QStringLiteral("привет"));
	QCOMPARE(editor.lineText(1), QStringLiteral("мир"));
}

void TestPagedTextEditor::reportsUnsupportedEncoding() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("small.txt"));

	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("hello");
	file.close();

	PagedTextEditor editor;
	QSignalSpy finished(&editor, &PagedTextEditor::indexingFinished);
	editor.openFile(path, QStringLiteral("UTF-16"));

	QCOMPARE(finished.count(), 1);
	QCOMPARE(finished.first().at(0).toBool(), false);
	QVERIFY(!finished.first().at(1).toString().isEmpty());
	QCOMPARE(editor.lineCount(), 0);
}

void TestPagedTextEditor::changesEncodingOfUnsavedDocument() {
	PagedTextEditor editor;
	editor.resize(400, 300);
	editor.newDocument();
	QVERIFY(editor.insertText(QStringLiteral("привет\nмир")));
	QVERIFY(editor.isModified());

	QTextCodec* cp1251 = QTextCodec::codecForName("Windows-1251");
	QVERIFY(cp1251);

	// Сохранение не требуется: у документа без файла меняется кодировка
	// модели, а набранный текст остаётся как есть и кодируется новой
	// кодировкой при записи.
	QVERIFY(editor.setEncoding(QStringLiteral("Windows-1251")));
	QCOMPARE(editor.encoding(), QStringLiteral("Windows-1251"));
	QCOMPARE(editor.lineText(0), QStringLiteral("привет"));
	QCOMPARE(editor.lineText(1), QStringLiteral("мир"));
	QCOMPARE(editor.lineCount(), 2);
	QVERIFY(editor.isModified());

	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("cp1251-saved.txt"));
	QVERIFY(editor.saveAs(path));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	QByteArray expected = cp1251->fromUnicode(QStringLiteral("привет"));
	expected += kTestNewline;
	expected += cp1251->fromUnicode(QStringLiteral("мир"));
	QCOMPARE(readAllBytes(path), expected);
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.lineText(0), QStringLiteral("привет"));
}

void TestPagedTextEditor::changesEncodingOfModifiedFile() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("cp1251-many.txt"));

	QTextCodec* cp1251 = QTextCodec::codecForName("Windows-1251");
	QVERIFY(cp1251);

	// Две страницы: первая останется чистой, вторая будет изменена до смены
	// кодировки.
	QStringList lines;
	lines.reserve(2500);
	lines.append(QStringLiteral("привет"));
	for (int i = 1; i < 2499; i++) {
		lines.append(QStringLiteral("строка %1").arg(i));
	}
	lines.append(QStringLiteral("мир"));
	{
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(cp1251->fromUnicode(lines.join(QLatin1Char('\n'))));
	}
	const QByteArray original = readAllBytes(path);

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.lineCount(), 2500);
	QVERIFY(editor.lineText(0) != QStringLiteral("привет"));

	// Правка на второй странице: она останется текстом в памяти.
	const QString lastBefore = editor.lineText(2499);
	editor.setCursorPosition(2499, 0);
	QVERIFY(editor.insertText(QStringLiteral("edited ")));
	QVERIFY(editor.isModified());

	// Смена кодировки не требует сохранения и не трогает файл.
	QVERIFY(editor.setEncoding(QStringLiteral("Windows-1251")));
	QCOMPARE(editor.encoding(), QStringLiteral("Windows-1251"));

	// Чистая страница перечитана из файла уже в новой кодировке...
	QCOMPARE(editor.lineText(0), QStringLiteral("привет"));
	QCOMPARE(editor.lineText(1), QStringLiteral("строка 1"));
	// ...а изменённая строка осталась ровно тем, что было в редакторе.
	QCOMPARE(editor.lineText(2499), QStringLiteral("edited ") + lastBefore);
	QVERIFY(editor.isModified());
	QCOMPARE(readAllBytes(path), original);
}

void TestPagedTextEditor::insertTextAndUndo() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("edit.txt"),
		QByteArray("alpha beta\ngamma\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(800, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	QVERIFY(!editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 0);

	editor.setCursorPosition(0, 5);
	QVERIFY(editor.insertText(QStringLiteral(" X")));
	QCOMPARE(editor.lineText(0), QStringLiteral("alpha X beta"));
	QCOMPARE(editor.cursorColumn(), 7);
	QVERIFY(editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 1);

	QVERIFY(editor.canUndo());
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("alpha beta"));
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 0);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 5);

	QVERIFY(editor.canRedo());
	QVERIFY(editor.redo());
	QCOMPARE(editor.lineText(0), QStringLiteral("alpha X beta"));
	QVERIFY(editor.isModified());
}

void TestPagedTextEditor::enterAndBackspaceChangeLines() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("lines.txt"),
		QByteArray("one\ntwo\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.lineCount(), 3);

	editor.setCursorPosition(0, 3);
	QTest::keyClick(&editor, Qt::Key_Return);
	QCOMPARE(editor.lineCount(), 4);
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QString());

	QTest::keyClicks(&editor, QStringLiteral("hi"));
	QCOMPARE(editor.lineText(1), QStringLiteral("hi"));

	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineText(1), QStringLiteral("h"));
	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineText(1), QString());
	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 3);

	// Delete в конце строки убирает перевод строки и склеивает строки.
	QTest::keyClick(&editor, Qt::Key_Delete);
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("onetwo"));
}

void TestPagedTextEditor::pasteFromClipboard() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("paste.txt"),
		QByteArray("start\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Буфер обмена может содержать CRLF: в модели всегда '\n'.
	QGuiApplication::clipboard()->setText(QStringLiteral("A\r\nB\nC"));
	QTest::qWait(100);
	editor.setCursorPosition(0, 0);
	QTest::keyClick(&editor, Qt::Key_V, Qt::ControlModifier);
	QTest::qWait(100);

	QCOMPARE(editor.lineCount(), 4);
	QCOMPARE(editor.lineText(0), QStringLiteral("A"));
	QCOMPARE(editor.lineText(1), QStringLiteral("B"));
	QCOMPARE(editor.lineText(2), QStringLiteral("Cstart"));
	QCOMPARE(editor.lineText(3), QString());
	QVERIFY(editor.isModified());

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("start"));

	// Вставка методом редактора работает так же, как Ctrl+V.
	QVERIFY(editor.insertText(QStringLiteral("xy")));
	QCOMPARE(editor.lineText(0), QStringLiteral("xystart"));
}

void TestPagedTextEditor::cutCopiesToClipboard() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("cut.txt"),
		QByteArray("cut me\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(0, 3, true);
	QVERIFY(editor.hasSelection());
	QTest::keyClick(&editor, Qt::Key_X, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("cut"));
	QCOMPARE(editor.lineText(0), QStringLiteral(" me"));
	QVERIFY(editor.isModified());

	// Копирование текст не меняет.
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(0, 3, true);
	QTest::keyClick(&editor, Qt::Key_C, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral(" me"));
	QCOMPARE(editor.lineText(0), QStringLiteral(" me"));
}

void TestPagedTextEditor::typingMergesIntoOneUndoStep() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("typed.txt"),
		QByteArray("abc\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 3);
	QTest::keyClicks(&editor, QStringLiteral("xyz"));
	QCOMPARE(editor.lineText(0), QStringLiteral("abcxyz"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("abc"));
	QVERIFY(!editor.canUndo());
	QCOMPARE(editor.cursorColumn(), 3);

	QVERIFY(editor.redo());
	QCOMPARE(editor.lineText(0), QStringLiteral("abcxyz"));
}

void TestPagedTextEditor::modifiedPagesMap() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QStringList lines = makeLines(6000);
	const auto path = writeTextFile(dir.path(), QStringLiteral("pages.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.lineCount(), 6000);

	// Правка строки 10 держит в памяти только первую страницу.
	editor.setCursorPosition(10, 0);
	QVERIFY(editor.insertText(QStringLiteral(">")));
	QCOMPARE(editor.lineText(10), QStringLiteral(">") + lines.at(10));
	QCOMPARE(editor.modifiedPageCount(), 1);
	// Незатронутая страница по-прежнему читается с диска.
	QCOMPARE(editor.lineText(3500), lines.at(3500));

	editor.setCursorPosition(4100, 0);
	QVERIFY(editor.insertText(QStringLiteral("<")));
	QCOMPARE(editor.modifiedPageCount(), 2);
	QCOMPARE(editor.lineText(4100), QStringLiteral("<") + lines.at(4100));

	QVERIFY(editor.undo());
	QCOMPARE(editor.modifiedPageCount(), 1);
	QVERIFY(editor.undo());
	QCOMPARE(editor.modifiedPageCount(), 0);
	QCOMPARE(editor.lineText(10), lines.at(10));
	QVERIFY(!editor.isModified());
}

void TestPagedTextEditor::saveKeepsHistory() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QStringList lines = makeLines(600);
	const auto path = writeTextFile(dir.path(), QStringLiteral("undo.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(100, 0);
	QVERIFY(editor.insertText(QStringLiteral("FIRST ")));
	editor.setCursorPosition(300, 0);
	QVERIFY(editor.insertText(QStringLiteral("EDIT ")));
	QVERIFY(editor.canUndo());

	// Сохранение не должно терять историю правок: снимки чистых страниц
	// фиксируются текстом до записи файла.
	QVERIFY(editor.save());
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);
	QVERIFY(!editor.isModified());
	QVERIFY(editor.canUndo());
	QVERIFY(!editor.canRedo());

	// Отмена после сохранения возвращает текст до правки, а не сохранённый.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(300), lines.at(300));
	QVERIFY(editor.isModified());
	QVERIFY(editor.canUndo());
	QVERIFY(editor.canRedo());

	// Вторая отмена снимает и первую правку: снимок «до» прочитан из файла
	// до записи, после записи он уже не совпадает с тем, что на диске.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(100), lines.at(100));
	QCOMPARE(editor.lineText(300), lines.at(300));

	QVERIFY(editor.redo());
	QCOMPARE(editor.lineText(100), QStringLiteral("FIRST ") + lines.at(100));
	QVERIFY(editor.redo());
	QCOMPARE(editor.lineText(300), QStringLiteral("EDIT ") + lines.at(300));
	QVERIFY(!editor.isModified());

	// Файл на диске остаётся сохранённым даже после отмены в редакторе.
	const QStringList saved = QString::fromUtf8(readAllBytes(path)).split('\n');
	QCOMPARE(saved.value(100), QStringLiteral("FIRST ") + lines.at(100));
	QCOMPARE(saved.value(300), QStringLiteral("EDIT ") + lines.at(300));
}

void TestPagedTextEditor::saveWritesModifications() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const int count = 6000;
	const QStringList lines = makeLines(count);
	const auto path = writeTextFile(dir.path(), QStringLiteral("save.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 0);
	QVERIFY(editor.insertText(QStringLiteral("HEAD ")));
	editor.setCursorPosition(4100, 0);
	QVERIFY(editor.insertText(QStringLiteral(">")));
	editor.setCursorPosition(5000, 0);
	QVERIFY(editor.insertText(QStringLiteral("NEW\n")));
	QCOMPARE(editor.lineCount(), count + 1);

	QVERIFY(editor.save());
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 0);
	QCOMPARE(editor.lineCount(), count + 1);
	QCOMPARE(editor.lineText(0), QStringLiteral("HEAD ") + lines.at(0));
	QCOMPARE(editor.lineText(4100), QStringLiteral(">") + lines.at(4100));
	QCOMPARE(editor.lineText(5000), QStringLiteral("NEW"));
	QCOMPARE(editor.lineText(5001), lines.at(5000));

	const QList<QByteArray> savedLines = readAllBytes(path).split('\n');
	QCOMPARE(int(savedLines.size()), count + 1);
	QCOMPARE(QString::fromUtf8(savedLines.at(0)), QStringLiteral("HEAD ") + lines.at(0));
	QCOMPARE(QString::fromUtf8(savedLines.at(5000)), QStringLiteral("NEW"));
	QCOMPARE(QString::fromUtf8(savedLines.at(5001)), lines.at(5000));
}

void TestPagedTextEditor::saveKeepsCrlf() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("crlf.txt"),
		QByteArray("first\r\nsecond\r\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.lineText(0), QStringLiteral("first"));

	editor.setCursorPosition(0, 0);
	QVERIFY(editor.insertText(QStringLiteral(">")));
	QVERIFY(editor.save());
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Неизменённая часть и переводы строк остались прежними.
	QCOMPARE(readAllBytes(path), QByteArray(">first\r\nsecond\r\n"));
}

void TestPagedTextEditor::saveKeepsBom() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("bom.txt"),
		QByteArray("\xEF\xBB\xBF") + QByteArray("bom\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	// BOM не попадает в текст строки.
	QCOMPARE(editor.lineText(0), QStringLiteral("bom"));

	editor.setCursorPosition(0, 0);
	QVERIFY(editor.insertText(QStringLiteral(">")));
	QVERIFY(editor.save());
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	const QByteArray saved = readAllBytes(path);
	QVERIFY(saved.startsWith(QByteArray("\xEF\xBB\xBF")));
	QCOMPARE(saved.mid(3), QByteArray(">bom\n"));
}

void TestPagedTextEditor::saveAsCreatesFile() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QCOMPARE(editor.lineCount(), 1);
	QVERIFY(!editor.isModified());

	QVERIFY(editor.insertText(QStringLiteral("hello\nworld")));
	QCOMPARE(editor.lineCount(), 2);
	QVERIFY(editor.isModified());

	const auto path = dir.filePath(QStringLiteral("created.txt"));
	QVERIFY(editor.saveAs(path));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	QVERIFY(!editor.isModified());
	QCOMPARE(editor.filePath(), path);
#ifdef Q_OS_WIN
	// У нового файла нет исходного перевода строки: берётся платформенный.
	QCOMPARE(readAllBytes(path), QByteArray("hello\r\nworld"));
#else
	QCOMPARE(readAllBytes(path), QByteArray("hello\nworld"));
#endif
	QCOMPARE(editor.lineText(0), QStringLiteral("hello"));
	QCOMPARE(editor.lineText(1), QStringLiteral("world"));
}

void TestPagedTextEditor::saveAsKeepsHistoryOfNewDocument() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();

	// Первая правка нового документа: откатывается к пустой строке.
	QVERIFY(editor.insertText(QStringLiteral("hello\nworld")));
	QVERIFY(editor.canUndo());

	const auto path = dir.filePath(QStringLiteral("newhistory.txt"));
	QVERIFY(editor.saveAs(path));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QVERIFY(!editor.isModified());
	QVERIFY(editor.canUndo());

	// У файла не было прежнего содержимого: снимок «до» — пустая строка.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 1);
	QCOMPARE(editor.lineText(0), QString());
	QVERIFY(editor.isModified());

	QVERIFY(editor.redo());
	QCOMPARE(editor.lineText(0), QStringLiteral("hello"));
	QCOMPARE(editor.lineText(1), QStringLiteral("world"));
}

void TestPagedTextEditor::undoRestoresAcrossPageBoundary() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const int count = 5000;
	const QStringList lines = makeLines(count);
	const auto path = writeTextFile(dir.path(), QStringLiteral("boundary.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(1995, 0);
	editor.setCursorPosition(2005, 0, true);
	QVERIFY(editor.insertText(QStringLiteral("X")));

	QCOMPARE(editor.lineCount(), count - 10);
	QCOMPARE(editor.lineText(1995), QStringLiteral("X") + lines.at(2005));
	QCOMPARE(editor.lineText(1996), lines.at(2006));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), count);
	QCOMPARE(editor.lineText(1995), lines.at(1995));
	QCOMPARE(editor.lineText(2004), lines.at(2004));
	QCOMPARE(editor.lineText(2005), lines.at(2005));
	QCOMPARE(editor.cursorLine(), 2005);
	QCOMPARE(editor.cursorColumn(), 0);
	QVERIFY(!editor.isModified());

	QVERIFY(editor.redo());
	QCOMPARE(editor.lineCount(), count - 10);
	QCOMPARE(editor.lineText(1995), QStringLiteral("X") + lines.at(2005));
}

void TestPagedTextEditor::deleteAllPagesAndUndo() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const int count = 6000;
	const QStringList lines = makeLines(count);
	const auto path = writeTextFile(dir.path(), QStringLiteral("deleteall.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.selectAll();
	QVERIFY(editor.deleteSelection());
	QCOMPARE(editor.lineCount(), 1);
	QCOMPARE(editor.lineText(0), QString());
	QVERIFY(editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 3);

	// Отмена большого удаления не хранит текст: страницы снова читаются
	// из файла.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), count);
	QCOMPARE(editor.lineText(0), lines.at(0));
	QCOMPARE(editor.lineText(count - 1), lines.at(count - 1));
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.modifiedPageCount(), 0);

	QVERIFY(editor.redo());
	QCOMPARE(editor.lineCount(), 1);
}

void TestPagedTextEditor::selectAllKeepsScrollPosition() {
	QStringList lines;
	for (int line = 0; line < 200; line++) {
		lines.append(QStringLiteral("line %1").arg(line));
	}
	const QString allText = lines.join(QLatin1Char('\n'));

	PagedTextEditor editor;
	editor.resize(500, 300);
	editor.setText(allText);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Ctrl+A: выделен весь текст, курсор — в его конце, но вертикальная
	// прокрутка остаётся там, где пользователь читал документ.
	editor.setCursorPosition(40, 2);
	editor.verticalScrollBar()->setValue(40);
	QTest::keyClick(&editor, Qt::Key_A, Qt::ControlModifier);
	QCOMPARE(editor.verticalScrollBar()->value(), 40);
	QCOMPARE(editor.cursorLine(), editor.lineCount() - 1);
	QCOMPARE(editor.cursorColumn(), lines.last().size());
	QCOMPARE(editor.selectedText(), allText);

	// То же для вызова из меню: selectAll() не зависит от способа вызова.
	editor.setCursorPosition(10, 0);
	editor.verticalScrollBar()->setValue(10);
	editor.selectAll();
	QCOMPARE(editor.verticalScrollBar()->value(), 10);
	QCOMPARE(editor.selectedText(), allText);

	// Выделение остаётся целым, когда вид уезжает за его пределы, и
	// повторное выделение по-прежнему не двигает прокрутку.
	editor.verticalScrollBar()->setValue(150);
	QCOMPARE(editor.selectedText(), allText);
	editor.selectAll();
	QCOMPARE(editor.verticalScrollBar()->value(), 150);
}

void TestPagedTextEditor::readOnlyBlocksEditing() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("readonly.txt"),
		QByteArray("readonly\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setReadOnly(true);
	QVERIFY(!editor.insertText(QStringLiteral("x")));
	QTest::keyClicks(&editor, QStringLiteral("abc"));
	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineText(0), QStringLiteral("readonly"));
	QVERIFY(!editor.isModified());

	editor.setReadOnly(false);
	QVERIFY(editor.insertText(QStringLiteral("x")));
	QCOMPARE(editor.lineText(0), QStringLiteral("xreadonly"));
}

void TestPagedTextEditor::searchReflectsEdits() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	QStringList lines;
	for (int i = 0; i < 40; i++) {
		lines.append(QStringLiteral("needle %1").arg(i));
	}
	const auto path = writeTextFile(dir.path(), QStringLiteral("searchedit.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setSearchQuery(QStringLiteral("needle"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 40, 15000);

	// Заменяем первое совпадение: поиск пересчитывается в фоне и не
	// переводит курсор на найденное.
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(0, 6, true);
	QVERIFY(editor.insertText(QStringLiteral("hay")));
	QCOMPARE(editor.cursorColumn(), 3);
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 39, 15000);
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 3);
}

void TestPagedTextEditor::documentTracksModificationAndSaves() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("document.txt"),
		QByteArray("doc\n"));
	QVERIFY(!path.isEmpty());

	PagedTextDocument document;
	document.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!document.editor()->isIndexing(), 10000);
	QVERIFY(!document.isModified());
	QCOMPARE(document.title(), QFileInfo(path).fileName());

	document.editor()->setCursorPosition(0, 0);
	QVERIFY(document.editor()->insertText(QStringLiteral("new ")));
	QVERIFY(document.isModified());

	QVERIFY(document.save());
	QTRY_VERIFY_WITH_TIMEOUT(!document.editor()->isIndexing(), 15000);
	QVERIFY(!document.isModified());
	QCOMPARE(document.title(), QFileInfo(path).fileName());
	QCOMPARE(document.editor()->filePath(), path);
	QCOMPARE(readAllBytes(path), QByteArray("new doc\n"));
}

void TestPagedTextEditor::startsEditableWithoutFile() {
	PagedTextEditor editor;
	editor.resize(600, 400);

	// Документ без файла — это одна пустая строка, а не пустой просмотрщик.
	QCOMPARE(editor.lineCount(), 1);
	QVERIFY(!editor.isIndexing());
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.filePath(), QString());

	QVERIFY(editor.insertText(QStringLiteral("hello\nworld")));
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("hello"));
	QCOMPARE(editor.lineText(1), QStringLiteral("world"));
	QVERIFY(editor.isModified());

	// Enter, Backspace и буфер обмена работают так же, как с файлом.
	editor.setCursorPosition(1, 5);
	QTest::keyClick(&editor, Qt::Key_Return);
	QCOMPARE(editor.lineCount(), 3);
	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineCount(), 2);

	QGuiApplication::clipboard()->setText(QStringLiteral("!"));
	QTest::qWait(100);
	editor.setCursorPosition(0, 0);
	QTest::keyClick(&editor, Qt::Key_V, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(editor.lineText(0), QStringLiteral("!hello"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("hello"));
}

void TestPagedTextEditor::documentStartsEditableWithoutFile() {
	PagedTextDocument document;
	QVERIFY(document.editor() != nullptr);
	QCOMPARE(document.editor()->lineCount(), 1);
	QCOMPARE(document.title(), QStringLiteral("Без имени"));

	document.editor()->setCursorPosition(0, 0);
	QVERIFY(document.editor()->insertText(QStringLiteral("документ")));
	QCOMPARE(document.editor()->lineText(0), QStringLiteral("документ"));
	QVERIFY(document.isModified());

	QVERIFY(document.editor()->undo());
	QVERIFY(!document.isModified());
}

void TestPagedTextEditor::spillsDirtyPagesToTemporaryFile() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const int count = 5000;
	const QStringList lines = makeLines(count);
	const auto path = writeTextFile(dir.path(), QStringLiteral("spill.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setMemoryBudget(32 * 1024);
	QCOMPARE(editor.memoryBudget(), qint64(32 * 1024));

	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(10, 0);
	QVERIFY(editor.insertText(QStringLiteral("A")));
	QCOMPARE(editor.lineText(10), QStringLiteral("A") + lines.at(10));
	QVERIFY2(editor.spilledPageCount() > 0,
		"изменённая страница должна уйти во временный файл");

	const QString spillPath = editor.spillFilePath();
	QVERIFY(!spillPath.isEmpty());
	QVERIFY(QFile::exists(spillPath));
	// В памяти — страницы, а не весь файл.
	QVERIFY(editor.bufferedBytes() < 2 * 1024 * 1024);

	// Вторая правка страницы, которая уже лежит в файле подкачки.
	QVERIFY(editor.insertText(QStringLiteral("BC")));
	QCOMPARE(editor.lineText(10), QStringLiteral("ABC") + lines.at(10));
	QCOMPARE(editor.modifiedPageCount(), 1);

	// Снимки для отмены читаются из файла подкачки.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(10), QStringLiteral("A") + lines.at(10));
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(10), lines.at(10));
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.spilledPageCount(), 0);

	// Незатронутая страница по-прежнему читается из файла.
	QCOMPARE(editor.lineText(4500), lines.at(4500));
}

void TestPagedTextEditor::spilledBufferSaves() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const int count = 5000;
	const QStringList lines = makeLines(count);
	const auto path = writeTextFile(dir.path(), QStringLiteral("spillsave.txt"),
		lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setMemoryBudget(16 * 1024);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(10, 0);
	QVERIFY(editor.insertText(QStringLiteral("A")));
	editor.setCursorPosition(3100, 0);
	QVERIFY(editor.insertText(QStringLiteral("B")));
	QVERIFY(editor.spilledPageCount() >= 2);

	// Сохранение читает выгруженные страницы из файла подкачки.
	QVERIFY(editor.save());
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.lineText(10), QStringLiteral("A") + lines.at(10));
	QCOMPARE(editor.lineText(3100), QStringLiteral("B") + lines.at(3100));
	QVERIFY(editor.spillFilePath().isEmpty());

	const QList<QByteArray> savedLines = readAllBytes(path).split('\n');
	QCOMPARE(QString::fromUtf8(savedLines.at(10)), QStringLiteral("A") + lines.at(10));
	QCOMPARE(QString::fromUtf8(savedLines.at(3100)), QStringLiteral("B") + lines.at(3100));
}

void TestPagedTextEditor::spillFileIsRemovedAutomatically() {
	QString spillPath;
	{
		PagedTextEditor editor;
		editor.resize(600, 400);
		editor.setMemoryBudget(16 * 1024);
		editor.newDocument();
		QVERIFY(editor.insertText(QString(64 * 1024, QLatin1Char('x'))));
		spillPath = editor.spillFilePath();
		QVERIFY(!spillPath.isEmpty());
		QVERIFY(QFile::exists(spillPath));
	}

	// Файл подкачки удаляется вместе с редактором (QTemporaryFile).
	QVERIFY(!QFile::exists(spillPath));
}

void TestPagedTextEditor::newDocumentSpillsLargeContent() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QStringList lines = makeLines(3000);

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setMemoryBudget(64 * 1024);
	editor.newDocument();

	// Без файла всё содержимое — изменённые страницы: большая вставка
	// должна уйти в файл подкачки, а не остаться в памяти.
	QVERIFY(editor.insertText(lines.join(QLatin1Char('\n'))));
	QCOMPARE(editor.lineCount(), 3000);
	QVERIFY(editor.spilledPageCount() > 0);
	QVERIFY(!editor.spillFilePath().isEmpty());
	QVERIFY(editor.bufferedBytes() < 2 * 1024 * 1024);

	const auto path = dir.filePath(QStringLiteral("from-buffer.txt"));
	QVERIFY(editor.saveAs(path));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 15000);
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.lineCount(), 3000);
	QCOMPARE(editor.lineText(0), lines.at(0));
	QCOMPARE(editor.lineText(2999), lines.at(2999));
}

void TestPagedTextEditor::formatsUnsavedDocumentInMemory() {
	Resources resources;
	FormatterPluginManager formatters(&resources);
	formatters.registerPlugin(std::make_unique<TestFormatPlugin>());
	TestLanguages languages;
	const auto* language = languages.language(QStringLiteral("json"));

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setFormatterManager(&formatters);
	editor.setHighlightingLanguage(language);
	editor.newDocument();
	QVERIFY(editor.insertText(QStringLiteral("bad one\nbad two")));
	QVERIFY(editor.isModified());
	QVERIFY(editor.filePath().isEmpty());

	QSignalSpy started(&editor, &PagedTextEditor::formattingStarted);
	QSignalSpy finished(&editor, &PagedTextEditor::formattingFinished);
	QSignalSpy failed(&editor, &PagedTextEditor::formattingFailed);

	// Документ без файла: сохранение не требуется, содержимое уходит во
	// временный файл и возвращается в память.
	QVERIFY2(editor.formatDocument(), failed.isEmpty() ? "formatDocument() == false"
		: qPrintable(failed.last().at(0).toString()));
	QCOMPARE(started.count(), 1);
	QCOMPARE(finished.count(), 1);
	QCOMPARE(finished.first().at(0).toBool(), true);
	QCOMPARE(failed.count(), 0);
	QVERIFY(!editor.isFormatting());
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("good one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("good two"));
	QVERIFY(editor.isModified());
	QVERIFY(editor.filePath().isEmpty());

	// Форматирование — одна операция: прежняя история правок не применима.
	QVERIFY(!editor.canUndo());
}

void TestPagedTextEditor::formatsModifiedDocumentWithoutTouchingFile() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("format.txt"),
		QByteArrayLiteral("bad line\n"));
	QVERIFY(!path.isEmpty());
	const QByteArray original = readAllBytes(path);

	Resources resources;
	FormatterPluginManager formatters(&resources);
	formatters.registerPlugin(std::make_unique<TestFormatPlugin>());
	TestLanguages languages;
	const auto* language = languages.language(QStringLiteral("json"));

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setFormatterManager(&formatters);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setHighlightingLanguage(language);

	QVERIFY(editor.insertText(QStringLiteral("new ")));
	QVERIFY(editor.isModified());

	QSignalSpy finished(&editor, &PagedTextEditor::formattingFinished);
	QSignalSpy failed(&editor, &PagedTextEditor::formattingFailed);

	QVERIFY2(editor.formatDocument(), failed.isEmpty() ? "formatDocument() == false"
		: qPrintable(failed.last().at(0).toString()));
	QCOMPARE(failed.count(), 0);
	QCOMPARE(finished.count(), 1);
	QCOMPARE(finished.first().at(0).toBool(), true);

	// Результат — в памяти, файл на диске не изменился.
	QCOMPARE(editor.lineText(0), QStringLiteral("new good line"));
	QCOMPARE(editor.lineText(1), QString());
	QVERIFY(editor.isModified());
	QCOMPARE(editor.filePath(), path);
	QCOMPARE(readAllBytes(path), original);
}

void TestPagedTextEditor::formatsSavedDocumentInPlace() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("inplace.txt"),
		QByteArrayLiteral("bad line\n"));
	QVERIFY(!path.isEmpty());

	Resources resources;
	FormatterPluginManager formatters(&resources);
	formatters.registerPlugin(std::make_unique<TestFormatPlugin>());
	TestLanguages languages;
	const auto* language = languages.language(QStringLiteral("json"));

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setFormatterManager(&formatters);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	editor.setHighlightingLanguage(language);
	QVERIFY(!editor.isModified());

	QSignalSpy finished(&editor, &PagedTextEditor::formattingFinished);
	QVERIFY(editor.formatDocument());
	QCOMPARE(finished.count(), 1);
	QCOMPARE(finished.first().at(0).toBool(), true);

	// Сохранённый документ без правок по-прежнему пишется на месте.
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QVERIFY(!editor.isModified());
	QCOMPARE(editor.lineText(0), QStringLiteral("good line"));
	QCOMPARE(readAllBytes(path), QByteArrayLiteral("good line\n"));
}

void TestPagedTextEditor::foldingKeepsVisibleArea() {
	PagedTextEditor editor;
	editor.resize(400, 160);
	QStringList lines;
	for (int line = 0; line < 200; line++) {
		lines.append(QStringLiteral("line %1").arg(line));
	}
	lines[10] = QStringLiteral("{");
	lines[12] = QStringLiteral("}");
	editor.setText(lines.join(QLatin1Char('\n')));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	editor.setCursorPosition(55, 0);
	editor.verticalScrollBar()->setValue(50);
	QCOMPARE(editor.verticalScrollBar()->value(), 50);

	QVERIFY(editor.toggleFold(10));
	// Две строки блока исчезли выше видимой области: номер экранной строки
	// верхней логической строки уменьшился на две, текст остался на месте.
	QCOMPARE(editor.verticalScrollBar()->value(), 48);
	QVERIFY(editor.unfoldAll());
	QCOMPARE(editor.verticalScrollBar()->value(), 50);
}

void TestPagedTextEditor::adjacentFoldedBlocksStaySeparate() {
	PagedTextEditor editor;
	editor.resize(400, 100);
	QStringList lines;
	for (int line = 0; line < 40; line++) {
		lines.append(QStringLiteral("line %1").arg(line));
	}
	lines[5] = QStringLiteral("{");
	lines[7] = QStringLiteral("}");
	lines[8] = QStringLiteral("{");
	lines[10] = QStringLiteral("}");
	editor.setText(lines.join(QLatin1Char('\n')));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_COMPARE_WITH_TIMEOUT(editor.foldableBlocks().size(), 2, 5000);
	const int initialMaximum = editor.verticalScrollBar()->maximum();
	QVERIFY(editor.toggleFold(5));
	QVERIFY(editor.toggleFold(8));
	// Скрыты по две строки в каждом блоке, а не пять строк общего диапазона.
	QCOMPARE(editor.verticalScrollBar()->maximum(), initialMaximum - 4);
}

void TestPagedTextEditor::foldingFromClosingButtonKeepsBottom() {
	PagedTextEditor editor;
	editor.resize(400, 300);
	QStringList lines;
	for (int line = 0; line < 100; line++) {
		lines.append(QStringLiteral("line %1").arg(line));
	}
	lines[55] = QStringLiteral("{");
	lines[60] = QStringLiteral("}");
	editor.setText(lines.join(QLatin1Char('\n')));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	editor.setCursorPosition(65, 0);
	editor.verticalScrollBar()->setValue(50);
	QVERIFY(editor.toggleFold(55, true));
	// Верх блока встал на место прежней нижней кнопки, нижний текст остался.
	QCOMPARE(editor.verticalScrollBar()->value(), 45);
}

void TestPagedTextEditor::embeddedFoldingCanBeDisabled() {
	PagedTextEditor editor;
	editor.setText(QStringLiteral(
		"<style>\n.a {\n  color: red;\n}\n</style>"));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("html");
	language->info.foldMode = QStringLiteral("xml");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_COMPARE_WITH_TIMEOUT(editor.foldableBlocks().size(), 2, 5000);
	QCOMPARE(editor.blockLanguage(0), QStringLiteral("css"));
	QCOMPARE(editor.blockLanguage(1), QStringLiteral("css"));

	editor.setEmbeddedFoldingEnabled(false);
	QTRY_COMPARE_WITH_TIMEOUT(editor.foldableBlocks().size(), 1, 5000);
	QVERIFY(editor.blockLanguage(1).isEmpty());
}

void TestPagedTextEditor::applicationCloseDoesNotAskForUnsavedDocument() {
	PagedTextDocument document;
	document.editor()->setText(QStringLiteral("text"));
	QVERIFY(document.editor()->insertText(QStringLiteral(" changed")));
	QVERIFY(document.isModified());

	QCoreApplication::instance()->setProperty(
		"redcomplex.applicationClosing", true);
	QVERIFY(document.maybeClose());
	QCoreApplication::instance()->setProperty(
		"redcomplex.applicationClosing", false);
}

void TestPagedTextEditor::formatsSharedBufferInMemory() {
	Resources resources;
	FormatterPluginManager formatters(&resources);
	formatters.registerPlugin(std::make_unique<TestFormatPlugin>());
	TestLanguages languages;
	const auto* language = languages.language(QStringLiteral("json"));

	auto buffer = std::make_shared<ContextBuffer>(
		QStringLiteral("bad one\nbad two"));

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.setFormatterManager(&formatters);
	QVERIFY(editor.attachBuffer(buffer));
	editor.setHighlightingLanguage(language);
	QVERIFY(editor.hasBufferWriteAccess());

	QSignalSpy finished(&editor, &PagedTextEditor::formattingFinished);
	QSignalSpy failed(&editor, &PagedTextEditor::formattingFailed);

	QVERIFY2(editor.formatDocument(), failed.isEmpty() ? "formatDocument() == false"
		: qPrintable(failed.last().at(0).toString()));
	QCOMPARE(failed.count(), 0);
	QCOMPARE(finished.count(), 1);

	// Буфер без файла: результат остаётся в общей модели и доступен
	// всем, кто держит тот же буфер.
	QCOMPARE(buffer->lineAt(0), QStringLiteral("good one"));
	QCOMPARE(buffer->lineAt(1), QStringLiteral("good two"));
	QVERIFY(buffer->hasChanges());
	QVERIFY(editor.isModified());
	QVERIFY(buffer->path().isEmpty());
	QCOMPARE(editor.lineText(0), QStringLiteral("good one"));
}

void TestPagedTextEditor::globalTextOptionsApply() {
	TestCommandController controller;
	const QStringList names = controller.systemOptions()->optionNames();
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextBufferLimit)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextWordWrap)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextFontFamily)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextEncoding)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextReadingMode)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextFolding)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextNestedFolding)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextEmbeddedFolding)));
	QVERIFY(names.contains(QString::fromLatin1(SystemOptions::kDocumentsTextBlockHighlight)));

	auto global = controller.globalContext();
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontFamily),
		QStringLiteral("Courier New"));
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 17);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextWordWrap), true);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextEncoding),
		QStringLiteral("Windows-1251"));
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextBufferLimit), 1);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextTabSpaces), 6);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextTabEdit),
		QStringLiteral("tabs"));
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextTabSave),
		QStringLiteral("spaces"));
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextNavigation),
		QStringLiteral("words"));
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextReadingMode), true);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFolding), false);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextNestedFolding), false);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextEmbeddedFolding), false);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextBlockHighlight), false);

	PagedTextDocument paged;
	paged.setContext(global->createDocumentContext(QStringLiteral("paged-options")));
	QCOMPARE(paged.editor()->font().pointSize(), 17);
	QCOMPARE(paged.editor()->font().family(), QStringLiteral("Courier New"));
	QVERIFY(paged.editor()->wordWrap());
	QCOMPARE(paged.editor()->encoding(), QStringLiteral("Windows-1251"));
	QCOMPARE(paged.editor()->memoryBudget(), qint64(1) * 1024 * 1024);
	QCOMPARE(paged.editor()->tabWidth(), 6);
	QCOMPARE(paged.editor()->tabMode(), Extensions::TextEdit::TabMode::Tabs);
	QCOMPARE(paged.editor()->saveTabMode(), Extensions::TextEdit::TabMode::Spaces);
	QVERIFY(paged.editor()->navigationStrategy() != nullptr);
	QCOMPARE(paged.editor()->navigationStrategy()->id(), QStringLiteral("words"));
	QVERIFY(!paged.editor()->isFoldingEnabled());
	QVERIFY(!paged.editor()->isNestedFoldingEnabled());
	QVERIFY(!paged.editor()->isEmbeddedFoldingEnabled());
	QVERIFY(!paged.editor()->isBlockHighlightEnabled());
	QVERIFY(paged.editor()->contentMaxWidth() > 0);

	// Изменение общего размера шрифта сразу применяется к открытому документу.
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 21);
	QCOMPARE(paged.editor()->fontSize(), 21);
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 23);
	QCOMPARE(paged.editor()->fontSize(), 23);
	// 0 — возврат к системному моноширинному размеру, а не сохранение 23.
	global->setVariable(QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 0);
	QCOMPARE(paged.editor()->fontSize(),
		QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize());
}

void TestPagedTextEditor::tabSettingsAndSaveConversion() {
	PagedTextEditor editor;
	editor.resize(400, 300);
	editor.newDocument();

	editor.setTabWidth(4);
	editor.setTabMode(Extensions::TextEdit::TabMode::Spaces);
	editor.setCursorPosition(0, 0);
	QTest::keyClick(&editor, Qt::Key_Tab);
	QCOMPARE(editor.lineText(0), QStringLiteral("    "));
	QVERIFY(editor.insertText(QStringLiteral("abc")));
	QCOMPARE(editor.lineText(0), QStringLiteral("    abc"));

	editor.setTabMode(Extensions::TextEdit::TabMode::Tabs);
	editor.setCursorPosition(0, 0);
	QTest::keyClick(&editor, Qt::Key_Tab);
	QCOMPARE(editor.lineText(0), QStringLiteral("\t    abc"));

	// Сохранение: сначала как есть (табы), затем с заменой ведущих табов.
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString tabsPath = dir.filePath(QStringLiteral("tabs.txt"));
	const QString spacesPath = dir.filePath(QStringLiteral("spaces.txt"));

	PagedTextEditor saveEditor;
	saveEditor.newDocument();
	QVERIFY(saveEditor.insertText(QStringLiteral("a\n\tb")));
	saveEditor.setTabWidth(2);
	saveEditor.setSaveTabMode(Extensions::TextEdit::TabMode::Tabs);
	QVERIFY(saveEditor.saveAs(tabsPath));
	QTRY_VERIFY_WITH_TIMEOUT(!saveEditor.isIndexing(), 10000);
	QByteArray expectedTabs = QByteArray("a") + kTestNewline + "\tb";
	QCOMPARE(readAllBytes(tabsPath), expectedTabs);

	saveEditor.setSaveTabMode(Extensions::TextEdit::TabMode::Spaces);
	QVERIFY(saveEditor.saveAs(spacesPath));
	QTRY_VERIFY_WITH_TIMEOUT(!saveEditor.isIndexing(), 10000);
	QByteArray expectedSpaces = QByteArray("a") + kTestNewline + "  b";
	QCOMPARE(readAllBytes(spacesPath), expectedSpaces);
}

void TestPagedTextEditor::tokenNavigationAndScrolling() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("tokens.txt"),
		QByteArray("foo bar  baz\nsecond line\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(500, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Ctrl+Left: от конца слова — к его началу; от пробелов — к концу
	// предыдущего слова. Ctrl+Right — наоборот.
	editor.setCursorPosition(0, 12);
	QTest::keyClick(&editor, Qt::Key_Left, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 9);
	QTest::keyClick(&editor, Qt::Key_Left, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 7);
	QTest::keyClick(&editor, Qt::Key_Right, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 9);
	QTest::keyClick(&editor, Qt::Key_Right, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 12);

	// Стратегию можно заменить во время работы.
	TestEdgeNavigationStrategy edges;
	editor.setNavigationStrategy(&edges);
	editor.setCursorPosition(1, 3);
	QTest::keyClick(&editor, Qt::Key_Right, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 11);
	QTest::keyClick(&editor, Qt::Key_Left, Qt::ControlModifier);
	QCOMPARE(editor.cursorColumn(), 0);
	editor.setNavigationStrategy(nullptr);

	// Ctrl+Up/Down прокручивают экран, не перемещая курсор.
	QTemporaryDir scrollDir;
	QVERIFY(scrollDir.isValid());
	QStringList lines;
	for (int i = 0; i < 100; i++) {
		lines.append(QStringLiteral("line %1").arg(i));
	}
	const auto scrollPath = writeTextFile(scrollDir.path(),
		QStringLiteral("scroll.txt"), lines.join(QLatin1Char('\n')).toUtf8());
	QVERIFY(!scrollPath.isEmpty());

	PagedTextEditor scrolling;
	scrolling.resize(400, 300);
	scrolling.openFile(scrollPath);
	QTRY_VERIFY_WITH_TIMEOUT(!scrolling.isIndexing(), 10000);
	scrolling.setCursorPosition(10, 2);
	scrolling.verticalScrollBar()->setValue(0);
	QTest::keyClick(&scrolling, Qt::Key_Down, Qt::ControlModifier);
	QCOMPARE(scrolling.verticalScrollBar()->value(), 1);
	QCOMPARE(scrolling.cursorLine(), 10);
	QCOMPARE(scrolling.cursorColumn(), 2);
	QTest::keyClick(&scrolling, Qt::Key_Up, Qt::ControlModifier);
	QCOMPARE(scrolling.verticalScrollBar()->value(), 0);
	QCOMPARE(scrolling.cursorLine(), 10);
}

void TestPagedTextEditor::ctrlEnterInsertsLineAbove() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("enter.txt"),
		QByteArray("one\ntwo\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(400, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(1, 2);
	QTest::keyClick(&editor, Qt::Key_Return, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 4);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QString());
	QCOMPARE(editor.lineText(2), QStringLiteral("two"));
	QCOMPARE(editor.cursorLine(), 2);
	QCOMPARE(editor.cursorColumn(), 2);

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
}

void TestPagedTextEditor::ctrlBackspaceDeleteByTokens() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("delete-tokens.txt"),
		QByteArray("one two three\nsecond\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(500, 300);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 13);
	QTest::keyClick(&editor, Qt::Key_Backspace, Qt::ControlModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one two "));
	QCOMPARE(editor.cursorColumn(), 8);

	QTest::keyClick(&editor, Qt::Key_Backspace, Qt::ControlModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one two"));
	QCOMPARE(editor.cursorColumn(), 7);

	// Ctrl+Delete в конце строки удаляет перевод строки.
	QTest::keyClick(&editor, Qt::Key_Delete, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("one twosecond"));
}

void TestPagedTextEditor::blockSelectionSkipsShortLines() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("block-short.txt"),
		QByteArray("0123456789\n\n01234\n01234567\n0123456789A"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);
	QCOMPARE(editor.lineCount(), 5);

	const int charWidth = editor.fontMetrics().horizontalAdvance(QLatin1Char('W'));
	const int lineHeight = editor.fontMetrics().height();
	const int gutter = editorGutterWidth(editor);

	// Курсор стоит в 6-м символе первой строки; мышью тянем к 9-му
	// символу пятой строки.
	editor.setCursorPosition(0, 5);
	QTest::mousePress(editor.viewport(), Qt::LeftButton,
		Qt::ShiftModifier | Qt::AltModifier,
		QPoint(gutter + 5 * charWidth + 1, lineHeight / 2));
	QTest::mouseMove(editor.viewport(),
		QPoint(gutter + 9 * charWidth + 1,
			4 * lineHeight + lineHeight / 2));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton,
		Qt::ShiftModifier | Qt::AltModifier,
		QPoint(gutter + 9 * charWidth + 1,
			4 * lineHeight + lineHeight / 2));

	QCOMPARE(editor.cursorCount(), 3);
	const QList<QPoint> positions = editor.cursorPositions();
	QCOMPARE(positions.at(0), QPoint(0, 9));
	QCOMPARE(positions.at(1), QPoint(3, 8));
	QCOMPARE(positions.at(2), QPoint(4, 9));

	QTest::keyClick(&editor, Qt::Key_C, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(),
		QStringLiteral("5678\n567\n5678"));
}

void TestPagedTextEditor::tabKeepsFocusAndIndents() {
	QWidget host;
	host.resize(400, 300);
	auto* layout = new QVBoxLayout(&host);
	PagedTextEditor editor(&host);
	QLineEdit other(&host);
	layout->addWidget(&editor);
	layout->addWidget(&other);

	host.show();
	host.activateWindow();
	editor.setFocus();
	QTRY_COMPARE(QApplication::focusWidget(), &editor);
	editor.setTabWidth(4);
	editor.setTabMode(Extensions::TextEdit::TabMode::Spaces);

	QTest::keyClick(host.windowHandle(), Qt::Key_Tab);
	QCOMPARE(QApplication::focusWidget(), &editor);
	QCOMPARE(editor.lineText(0), QStringLiteral("    "));

	// Shift+Tab (Key_Backtab) тоже не уводит фокус: QWidget::event() сам
	// обрабатывает Backtab сменой фокуса, если клавишу не перехватить.
	QVERIFY(editor.setText(QStringLiteral("\tone")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(0, 4, /*keepAnchor*/ true);
	QTest::keyClick(host.windowHandle(), Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(QApplication::focusWidget(), &editor);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.selectedText(), QStringLiteral("one"));
}

void TestPagedTextEditor::editorMouseDetails() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("mouse.md"),
		QByteArray("# Heading\nplain line\nthird\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Курсор мыши — «палочка» текстового редактора.
	QCOMPARE(editor.viewport()->cursor().shape(), Qt::IBeamCursor);

	// Заголовок рисуется крупным шрифтом: клик по второй строке должен
	// учитывать реальную высоту первой, а не fontMetrics().
	TestLanguages languages;
	QVERIFY(editor.setHighlightingLanguage(languages.language(QStringLiteral("markdown"))));
	QVERIFY(editor.isHighlightingEnabled());

	const int gutter = editorGutterWidth(editor);
	const int width = qMax(1, editor.viewport()->width() - gutter - 8);
	QTextCharFormat headingFormat;
	headingFormat.setFontPointSize(24);
	QVector<QTextLayout::FormatRange> formats;
	formats.append({ 0, static_cast<int>(editor.lineText(0).size()),
		headingFormat });
	TextLayout heading(editor.lineText(0), editor.font(), false, width,
		editor.tabWidth(), formats);
	TextLayout plain(editor.lineText(1), editor.font(), false, width,
		editor.tabWidth());
	const int clickY = qCeil(heading.lineAt(0).height())
		+ qCeil(plain.lineAt(0).height()) / 2;
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(gutter + 1, clickY));
	QCOMPARE(editor.cursorLine(), 1);

	// Клик ниже последней строки ставит курсор в её конец.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(gutter + 1, editor.viewport()->height() - 4));
	QCOMPARE(editor.cursorLine(), editor.lineCount() - 1);
	QCOMPARE(editor.cursorColumn(),
		editor.lineText(editor.lineCount() - 1).size());
}

void TestPagedTextEditor::selectionStaysVisibleOverHighlight() {
	QImage image(120, 40, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::black);
	QPainter painter(&image);

	PagedTextPaintModel model;
	model.viewport = image.rect();
	model.palette.setColor(QPalette::Base, Qt::black);
	model.palette.setColor(QPalette::Text, Qt::white);
	model.palette.setColor(QPalette::Highlight, Qt::red);
	model.font = QFont(QStringLiteral("Consolas"));
	model.font.setPointSize(12);
	model.lineCount = 1;
	model.gutterWidth = 0;
	model.lineNumbers = false;
	model.wrapped = false;
	model.displayLine = [](int) { return QStringLiteral("    "); };
	model.rawLine = model.displayLine;

	// Подсветка заливает строку синим фоном — выделение обязано быть поверх.
	QTextCharFormat highlight;
	highlight.setBackground(QColor(0, 0, 180));
	model.highlightSpans = [highlight](int) {
		return QVector<PagedTextSpan>{ { 0, 4, highlight } };
	};
	model.selections.append({ 0, 0, 0, 1 });

	PagedTextRenderer::paint(painter, model);
	painter.end();

	const QColor selected = image.pixelColor(4, 8);
	QVERIFY2(selected.red() > 40,
		qPrintable(QStringLiteral("выделение скрыто подсветкой: %1")
			.arg(selected.name())));
}

void TestPagedTextEditor::embeddedHighlightingMatchesLanguageRules() {
	TestLanguages languages;
	const auto* markdown = languages.language(QStringLiteral("markdown"));
	QVERIFY(markdown != nullptr);
	QCOMPARE(markdown->handlerId, QStringLiteral("markdown"));

	const QStringList lines = {
		QStringLiteral("# Heading"),
		QStringLiteral("```bash"),
		QStringLiteral("# comment"),
		QStringLiteral("```"),
	};

	PagedTextHighlighter highlighter;
	highlighter.setLanguageService(languages.service);
	highlighter.setLineSource([&lines](int line) {
		return line >= 0 && line < lines.size() ? lines.at(line) : QString();
	});
	highlighter.setLineCount(lines.size());
	highlighter.setLanguage(markdown);

	const auto heading = highlighter.spansForLine(0, lines.at(0));
	QVERIFY(!heading.isEmpty());
	QCOMPARE(heading.first().format.foreground().color(),
		QColor(QStringLiteral("#569CD6")));

	const auto fence = highlighter.spansForLine(1, lines.at(1));
	QCOMPARE(fence.size(), 1);
	QCOMPARE(fence.first().format.background().color(),
		QColor(QStringLiteral("#1E1E1E")));

	// Внутри блока работает подсветка вложенного языка, а не Markdown.
	const auto comment = highlighter.spansForLine(2, lines.at(2));
	QCOMPARE(comment.size(), 1);
	QCOMPARE(comment.first().format.foreground().color(),
		QColor(QStringLiteral("#6A9955")));

	const auto closing = highlighter.spansForLine(3, lines.at(3));
	QCOMPARE(closing.size(), 1);
	QCOMPARE(closing.first().format.background().color(),
		QColor(QStringLiteral("#1E1E1E")));

	// После закрывающего блока снова действуют правила Markdown.
	const auto outside = highlighter.spansForLine(4, QStringLiteral("# Again"));
	QVERIFY(!outside.isEmpty());
	QCOMPARE(outside.first().format.foreground().color(),
		QColor(QStringLiteral("#569CD6")));
}

void TestPagedTextEditor::htmlEmbeddedBlocks() {
	TestLanguages languages;
	const auto* html = languages.language(QStringLiteral("html"));
	QVERIFY(html != nullptr);

	PagedTextHighlighter highlighter;
	highlighter.setLanguageService(languages.service);
	highlighter.setLanguage(html);

	const QStringList lines = {
		QStringLiteral("  <script"),
		QStringLiteral("    src=\"/captcha\""),
		QStringLiteral("  ></script>"),
	};
	highlighter.setLineSource([&lines](int line) {
		return line >= 0 && line < lines.size() ? lines.at(line) : QString();
	});
	highlighter.setLineCount(lines.size());

	const QColor tagColor(QStringLiteral("#569CD6"));
	const auto hasSpan = [](const QVector<PagedTextSpan>& spans, int start, int length,
		const QColor& color) {
		for (const auto& span : spans) {
			if (span.start == start && span.length == length
				&& span.format.foreground().color() == color) {
				return true;
			}
		}
		return false;
	};

	// Многострочный открывающий тег: имя тега и закрывающая скобка
	// подсвечиваются, хотя у блока нет вложенного языка.
	const auto first = highlighter.spansForLine(0, lines.at(0));
	QVERIFY(hasSpan(first, 2, 7, tagColor));

	const auto attributes = highlighter.spansForLine(1, lines.at(1));
	QVERIFY(!attributes.isEmpty());

	const auto closing = highlighter.spansForLine(2, lines.at(2));
	QVERIFY(hasSpan(closing, 2, 1, tagColor));
	QVERIFY(hasSpan(closing, 3, 8, tagColor));
	QVERIFY(hasSpan(closing, 11, 1, tagColor));

	// Однострочный блок: начало, конец и закрывающий тег тоже подсвечиваются.
	const QString oneLine = QStringLiteral("<script src=\"x\"></script>");
	const auto inlineSpans = highlighter.spansForLine(oneLine);
	QVERIFY(hasSpan(inlineSpans, 0, 7, tagColor));
	QVERIFY(hasSpan(inlineSpans, 15, 1, tagColor));
	QVERIFY(hasSpan(inlineSpans, 16, 8, tagColor));
	QVERIFY(hasSpan(inlineSpans, 24, 1, tagColor));
}

void TestPagedTextEditor::documentsReactToModifications() {
	TestCommandController controller;
	controller.initSystemContexts();

	PagedTextDocument paged;
	auto pagedContext = controller.globalContext()->createDocumentContext(
		QStringLiteral("modified-paged"));
	paged.setContext(pagedContext);
	paged.newFile();
	QVERIFY(!paged.isModified());

	QWidget* pagedTabEditor = paged.createTabPropertiesEditor(nullptr);
	auto* pagedModifiedCheck = pagedTabEditor->findChild<QCheckBox*>();
	QVERIFY(pagedModifiedCheck);
	QVERIFY(!pagedModifiedCheck->isChecked());

	QVERIFY(paged.editor()->insertText(QStringLiteral("text")));
	QVERIFY(paged.isModified());
	QCOMPARE(pagedContext->variable(QStringLiteral("modified")).toBool(), true);
	QVERIFY(pagedModifiedCheck->isChecked());
	delete pagedTabEditor;
}

void TestPagedTextEditor::multiCursorManagement() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("cursors.txt"),
		QByteArray("abc\ndef\nghi\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 1);
	QCOMPARE(editor.cursorCount(), 1);
	editor.addCursorAt(2, 0);
	QCOMPARE(editor.cursorCount(), 2);
	const QList<QPoint> positions = editor.cursorPositions();
	QCOMPARE(positions.size(), 2);
	QCOMPARE(positions.at(0), QPoint(0, 1));
	QCOMPARE(positions.at(1), QPoint(2, 0));

	// На одной строке второй курсор не появляется.
	editor.addCursorAt(2, 2);
	QCOMPARE(editor.cursorCount(), 2);

	// Alt+клик по строке, где уже есть курсор, убирает его.
	const int charWidth = editor.fontMetrics().horizontalAdvance(QLatin1Char('W'));
	const int lineHeight = editor.fontMetrics().height();
	const int gutter = editorGutterWidth(editor);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::AltModifier,
		QPoint(gutter + 2 * charWidth + 1, 2 * lineHeight + lineHeight / 2));
	QCOMPARE(editor.cursorCount(), 1);

	// Alt+клик по свободной строке добавляет курсор.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::AltModifier,
		QPoint(gutter + 1, lineHeight + lineHeight / 2));
	QCOMPARE(editor.cursorCount(), 2);

	// Обычный клик снова оставляет один курсор.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		QPoint(gutter + 1, lineHeight / 2));
	QCOMPARE(editor.cursorCount(), 1);
}

void TestPagedTextEditor::ctrlDDuplicatesLine() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("duplicate.txt"),
		QByteArray("one\ntwo\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	editor.setCursorPosition(0, 1);
	QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 4);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("one"));
	QCOMPARE(editor.lineText(2), QStringLiteral("two"));
	QCOMPARE(editor.cursorLine(), 1);

	// Копия выделена целиком: ввод заменит именно её.
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("one"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
}

void TestPagedTextEditor::copyAndCutWholeLine() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("linecopy.txt"),
		QByteArray("alpha\nbeta\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Без выделения копируется строка целиком.
	editor.setCursorPosition(0, 2);
	QTest::keyClick(&editor, Qt::Key_C, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("alpha"));
	QVERIFY(!editor.isModified());

	// Вырезание без выделения удаляет строку целиком.
	QTest::keyClick(&editor, Qt::Key_X, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("alpha"));
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("beta"));
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 0);
	QVERIFY(editor.isModified());

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.lineText(0), QStringLiteral("alpha"));

	// Несколько курсоров без выделения: вырезаются все их строки.
	editor.setCursorPosition(0, 0);
	editor.addCursorAt(2, 0);
	QCOMPARE(editor.cursorCount(), 2);
	QTest::keyClick(&editor, Qt::Key_X, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("alpha\n"));
	QCOMPARE(editor.lineCount(), 1);
	QCOMPARE(editor.lineText(0), QStringLiteral("beta"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.cursorCount(), 2);
}

void TestPagedTextEditor::blockSelectionWithShiftAlt() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = writeTextFile(dir.path(), QStringLiteral("block.txt"),
		QByteArray("abc\ndef\nghi\n"));
	QVERIFY(!path.isEmpty());

	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.openFile(path);
	QTRY_VERIFY_WITH_TIMEOUT(!editor.isIndexing(), 10000);

	// Shift+Alt+→/↓ — прямоугольник от курсора (0,1) до (2,2).
	editor.setCursorPosition(0, 1);
	QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier | Qt::AltModifier);
	QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier | Qt::AltModifier);
	QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier | Qt::AltModifier);

	QCOMPARE(editor.cursorCount(), 3);
	const QList<QPoint> positions = editor.cursorPositions();
	QCOMPARE(positions.at(0), QPoint(0, 2));
	QCOMPARE(positions.at(1), QPoint(1, 2));
	QCOMPARE(positions.at(2), QPoint(2, 2));

	// Копируется прямоугольник: по одному символу с каждой строки.
	QTest::keyClick(&editor, Qt::Key_C, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("b\ne\nh"));

	// Ввод заменяет выделение на каждой строке.
	QTest::keyClicks(&editor, QStringLiteral("X"));
	QCOMPARE(editor.lineText(0), QStringLiteral("aXc"));
	QCOMPARE(editor.lineText(1), QStringLiteral("dXf"));
	QCOMPARE(editor.lineText(2), QStringLiteral("gXi"));
	QCOMPARE(editor.cursorCount(), 3);

	// Одна отмена возвращает и текст, и набор курсоров.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("abc"));
	QCOMPARE(editor.lineText(1), QStringLiteral("def"));
	QCOMPARE(editor.lineText(2), QStringLiteral("ghi"));
	QCOMPARE(editor.cursorCount(), 3);

	// Мышью: Shift+Alt от курсора (0,0) до (2,3).
	editor.setCursorPosition(0, 0);
	const int charWidth = editor.fontMetrics().horizontalAdvance(QLatin1Char('W'));
	const int lineHeight = editor.fontMetrics().height();
	const int gutter = editorGutterWidth(editor);
	const QPoint blockEnd(gutter + 3 * charWidth + 1,
		2 * lineHeight + lineHeight / 2);
	QTest::mousePress(editor.viewport(), Qt::LeftButton,
		Qt::ShiftModifier | Qt::AltModifier, QPoint(gutter + 1, lineHeight / 2));
	QTest::mouseMove(editor.viewport(), blockEnd);
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton,
		Qt::ShiftModifier | Qt::AltModifier, blockEnd);

	QCOMPARE(editor.cursorCount(), 3);
	const QList<QPoint> mousePositions = editor.cursorPositions();
	QCOMPARE(mousePositions.at(0), QPoint(0, 3));
	QCOMPARE(mousePositions.at(1), QPoint(1, 3));
	QCOMPARE(mousePositions.at(2), QPoint(2, 3));
}

void TestPagedTextEditor::multiCursorPasteDistributesLines() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.insertText(QStringLiteral("one\ntwo\nthree")));
	editor.setCursorPosition(0, 0);
	editor.addCursorAt(1, 0);
	editor.addCursorAt(2, 0);
	QCOMPARE(editor.cursorCount(), 3);

	// Строк в буфере больше, чем курсоров: лишние строки не вставляются.
	QGuiApplication::clipboard()->setText(QStringLiteral("A\nB\nC\nD"));
	QTest::qWait(100);
	QTest::keyClick(&editor, Qt::Key_V, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(editor.lineText(0), QStringLiteral("Aone"));
	QCOMPARE(editor.lineText(1), QStringLiteral("Btwo"));
	QCOMPARE(editor.lineText(2), QStringLiteral("Cthree"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QCOMPARE(editor.lineText(2), QStringLiteral("three"));

	// Строк меньше, чем курсоров: они идут по кругу.
	QGuiApplication::clipboard()->setText(QStringLiteral("X\nY"));
	QTest::qWait(100);
	QTest::keyClick(&editor, Qt::Key_V, Qt::ControlModifier);
	QTest::qWait(100);
	QCOMPARE(editor.lineText(0), QStringLiteral("Xone"));
	QCOMPARE(editor.lineText(1), QStringLiteral("Ytwo"));
	QCOMPARE(editor.lineText(2), QStringLiteral("Xthree"));

	// Backspace удаляет по символу у каждого курсора одной правкой.
	QTest::keyClick(&editor, Qt::Key_Backspace);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QCOMPARE(editor.lineText(2), QStringLiteral("three"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("Xone"));
	QCOMPARE(editor.lineText(1), QStringLiteral("Ytwo"));
	QCOMPARE(editor.lineText(2), QStringLiteral("Xthree"));
}

void TestPagedTextEditor::tabIndentsFullySelectedLines() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree")));
	editor.setTabWidth(4);
	editor.setTabMode(Extensions::TextEdit::TabMode::Spaces);

	// Выделены две строки целиком: Tab добавляет ведущий '\t' в обе.
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QVERIFY(editor.hasSelection());
	QTest::keyClick(&editor, Qt::Key_Tab);

	QCOMPARE(editor.lineText(0), QStringLiteral("\tone"));
	QCOMPARE(editor.lineText(1), QStringLiteral("\ttwo"));
	QCOMPARE(editor.lineText(2), QStringLiteral("three"));
	// Выделение не снято: оно сдвинулось вместе со своими символами.
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.cursorColumn(), 4);
	QCOMPARE(editor.selectedText(), QStringLiteral("\tone\n\ttwo"));

	// Одна отмена возвращает и текст, и выделение.
	QVERIFY(editor.undo());
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QCOMPARE(editor.cursorColumn(), 3);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));
}

void TestPagedTextEditor::shiftTabRemovesLeadingTab() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("\tone\n\ttwo\n\tthree")));

	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 4, /*keepAnchor*/ true);

	// Настоящий Shift+Tab приходит как Key_Backtab (с ShiftModifier).
	QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);

	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	// Строка без выделения не тронута.
	QCOMPARE(editor.lineText(2), QStringLiteral("\tthree"));
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.cursorColumn(), 3);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));

	// Синтезированный Shift+Tab (Key_Tab + ShiftModifier) работает так же.
	QVERIFY(editor.setText(QStringLiteral("\tone\n\ttwo")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 4, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Tab, Qt::ShiftModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));

	// Backtab без ShiftModifier — тоже деиндент: на части платформ
	// модификатор не приходит.
	QVERIFY(editor.setText(QStringLiteral("\tone\n\ttwo")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 4, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Backtab);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));

	// Строка без ведущего '\t' не меняется, выделение остаётся на месте.
	QVERIFY(editor.setText(QStringLiteral("\tone\ntwo")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));

	// Пробельный отступ: если '\t' нет, снимается ровно tabWidth пробелов в
	// начале строки. Меньший отступ не трогается, пробелы дальше по строке —
	// тоже.
	editor.setTabWidth(4);
	QVERIFY(editor.setText(QStringLiteral(
		"    one\n      two\n   three\n        four    five")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(3, editor.lineText(3).size(), /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("  two"));
	// Три пробела меньше ширины табуляции — строка остаётся как была.
	QCOMPARE(editor.lineText(2), QStringLiteral("   three"));
	// Пробелы внутри строки сохранены, снят только отступ.
	QCOMPARE(editor.lineText(3), QStringLiteral("    four    five"));
	QCOMPARE(editor.selectedText(),
		QStringLiteral("one\n  two\n   three\n    four    five"));

	// Позиции внутри строки сдвигаются на число удалённых символов.
	QVERIFY(editor.setText(QStringLiteral("    one\n        abc")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 10, /*keepAnchor*/ true); // «        ab»
	QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("    abc"));
	QCOMPARE(editor.cursorColumn(), 6);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\n    ab"));

	// Без выделения Shift+Tab ничего не добавляет и не убирает.
	QVERIFY(editor.setText(QStringLiteral("\tthree")));
	editor.setCursorPosition(0, 1);
	QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("\tthree"));
}

void TestPagedTextEditor::altUpDownMovesLinesKeepSelection() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree")));

	// Выделение внутри второй строки едет вместе со строкой.
	editor.setCursorPosition(1, 1);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Up, Qt::AltModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("two"));
	QCOMPARE(editor.lineText(1), QStringLiteral("one"));
	QCOMPARE(editor.lineText(2), QStringLiteral("three"));
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 3);
	QCOMPARE(editor.selectedText(), QStringLiteral("wo"));

	QTest::keyClick(&editor, Qt::Key_Down, Qt::AltModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("two"));
	QCOMPARE(editor.selectedText(), QStringLiteral("wo"));

	// Первая строка выше не уходит: Alt+Up ничего не делает.
	editor.setCursorPosition(0, 1);
	QTest::keyClick(&editor, Qt::Key_Up, Qt::AltModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.cursorLine(), 0);

	// Блок из двух выделенных строк переезжает ниже соседней.
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_Down, Qt::AltModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("three"));
	QCOMPARE(editor.lineText(1), QStringLiteral("one"));
	QCOMPARE(editor.lineText(2), QStringLiteral("two"));
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));
	QVERIFY(editor.hasSelection());
}

void TestPagedTextEditor::altShiftVerticalLinePlacesCursors() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("abcdef\nab\nfghij")));

	// Shift+Alt+Down без горизонтального сдвига — вертикальная линия:
	// курсоры встают на каждой строке, которая до неё дотягивается.
	editor.setCursorPosition(0, 3);
	QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier | Qt::AltModifier);
	QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier | Qt::AltModifier);

	QCOMPARE(editor.cursorCount(), 2);
	const QList<QPoint> positions = editor.cursorPositions();
	QCOMPARE(positions.at(0), QPoint(0, 3));
	QCOMPARE(positions.at(1), QPoint(2, 3));
	QVERIFY(!editor.hasSelection());

	// Линия выделения не превращается в прямоугольник: ввод ставит символ
	// в каждую позицию курсора.
	QTest::keyClicks(&editor, QStringLiteral("X"));
	QCOMPARE(editor.lineText(0), QStringLiteral("abcXdef"));
	QCOMPARE(editor.lineText(1), QStringLiteral("ab"));
	QCOMPARE(editor.lineText(2), QStringLiteral("fghXij"));
}

void TestPagedTextEditor::ctrlDDuplicatesSelectionAndLines() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree")));

	// Один курсор, выделены целые строки: копия строк ниже выделения.
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(0, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 4);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("one"));
	QCOMPARE(editor.lineText(2), QStringLiteral("two"));
	QCOMPARE(editor.cursorLine(), 1);
	// Выделена вся копия, а не схлопнутая каретка.
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("one"));

	QVERIFY(editor.undo());
	QCOMPARE(editor.lineCount(), 3);

	// Блок из двух строк: копия ниже, выделение — на всей копии.
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree")));
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 5);
	QCOMPARE(editor.lineText(2), QStringLiteral("one"));
	QCOMPARE(editor.lineText(3), QStringLiteral("two"));
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo"));
	QCOMPARE(editor.cursorLine(), 3);

	// Иначе копия встаёт справа от выделения.
	QVERIFY(editor.setText(QStringLiteral("abc")));
	editor.setCursorPosition(0, 1);
	editor.setCursorPosition(0, 2, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
	QCOMPARE(editor.lineText(0), QStringLiteral("abbc"));
	QCOMPARE(editor.cursorLine(), 0);
	QCOMPARE(editor.cursorColumn(), 3);
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("b"));

	// Курсор без выделения по-прежнему дублирует строку ниже.
	QVERIFY(editor.setText(QStringLiteral("one\ntwo")));
	editor.setCursorPosition(0, 1);
	QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 3);
	QCOMPARE(editor.lineText(1), QStringLiteral("one"));
	QVERIFY(editor.hasSelection());
	QCOMPARE(editor.selectedText(), QStringLiteral("one"));
}

void TestPagedTextEditor::ctrlLDeletesLineWithoutClipboard() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree")));

	QGuiApplication::clipboard()->setText(QStringLiteral("keep"));
	QTest::qWait(50);

	// Строка под курсором удаляется целиком, буфер обмена не меняется.
	editor.setCursorPosition(1, 1);
	QTest::keyClick(&editor, Qt::Key_L, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 2);
	QCOMPARE(editor.lineText(0), QStringLiteral("one"));
	QCOMPARE(editor.lineText(1), QStringLiteral("three"));
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.cursorColumn(), 0);
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("keep"));
	QVERIFY(editor.isModified());

	// Выделение из двух строк удаляется обеими строками.
	QVERIFY(editor.undo());
	editor.setCursorPosition(0, 0);
	editor.setCursorPosition(1, 3, /*keepAnchor*/ true);
	QTest::keyClick(&editor, Qt::Key_L, Qt::ControlModifier);
	QCOMPARE(editor.lineCount(), 1);
	QCOMPARE(editor.lineText(0), QStringLiteral("three"));
	QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("keep"));
}

void TestPagedTextEditor::gutterSelectionByDrag() {
	PagedTextEditor editor;
	editor.resize(600, 400);
	editor.newDocument();
	QVERIFY(editor.setText(QStringLiteral("one\ntwo\nthree\nfour")));

	const int gutter = editorGutterWidth(editor);
	const int lineHeight = editor.fontMetrics().height();
	const auto pointForLine = [gutter, lineHeight](int line) {
		return QPoint(qMax(1, gutter / 2), line * lineHeight + lineHeight / 2);
	};

	// Щелчок по номеру строки выделяет строку целиком.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		pointForLine(1));
	QCOMPARE(editor.cursorCount(), 1);
	QCOMPARE(editor.selectedText(), QStringLiteral("two"));

	// Протягивание вниз по полосе выделяет все строки, через которые провели.
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		pointForLine(0));
	QTest::mouseMove(editor.viewport(), pointForLine(1));
	QTest::mouseMove(editor.viewport(), pointForLine(2));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		pointForLine(2));
	QCOMPARE(editor.cursorCount(), 1);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo\nthree"));

	// Протягивание вверх выделяет те же строки, каретка — на верхней.
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		pointForLine(3));
	QTest::mouseMove(editor.viewport(), pointForLine(1));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
		pointForLine(1));
	QCOMPARE(editor.selectedText(), QStringLiteral("two\nthree\nfour"));
	QCOMPARE(editor.cursorLine(), 1);

	// Ctrl добавляет строки под мышью к остальному выделению новым курсором.
	editor.setCursorPosition(0, 0);
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::ControlModifier,
		pointForLine(2));
	QTest::mouseMove(editor.viewport(), pointForLine(3));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::ControlModifier,
		pointForLine(3));
	QCOMPARE(editor.cursorCount(), 2);
	QCOMPARE(editor.cursorPositions(),
		QList<QPoint>({ QPoint(0, 0), QPoint(3, 4) }));
	QCOMPARE(editor.selectedText(), QStringLiteral("three\nfour"));

	// Shift: всё от курсора вниз до строки под мышью.
	editor.setCursorPosition(1, 0);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(3));
	QCOMPARE(editor.cursorCount(), 1);
	QCOMPARE(editor.selectedText(), QStringLiteral("two\nthree\nfour"));

	// Строка выше курсора: выделение от нижнего курсора вверх до неё.
	editor.setCursorPosition(2, 0);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(0));
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo\nthree"));
	QCOMPARE(editor.cursorLine(), 0);

	// При нескольких курсорах Shift тянет от самого верхнего вниз.
	editor.setCursorPosition(0, 0);
	QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::ControlModifier,
		pointForLine(2));
	QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::ControlModifier,
		pointForLine(2));
	QCOMPARE(editor.cursorCount(), 2);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(3));
	QCOMPARE(editor.cursorCount(), 1);
	QCOMPARE(editor.selectedText(), QStringLiteral("one\ntwo\nthree\nfour"));

	// Shift работает от границ выделения, а не от строки каретки.
	QVERIFY(editor.setText(QStringLiteral("l0\nl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9")));

	// Исходное выделение — строки 2..5 (с 3-й по 6-ю), выделено частично.
	editor.setCursorPosition(2, 1);
	editor.setCursorPosition(5, 2, /*keepAnchor*/ true);
	// Щелчок ниже верхней строки: верх не меняется, низ — на строке щелчка.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(4));
	QCOMPARE(editor.cursorCount(), 1);
	QCOMPARE(editor.selectedText(), QStringLiteral("l2\nl3\nl4"));
	// Ниже неё же — верх по-прежнему 2, низ уезжает вниз.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(9));
	QCOMPARE(editor.selectedText(),
		QStringLiteral("l2\nl3\nl4\nl5\nl6\nl7\nl8\nl9"));
	// И обратно выше — верх не меняется.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(7));
	QCOMPARE(editor.selectedText(), QStringLiteral("l2\nl3\nl4\nl5\nl6\nl7"));
	// Щелчок выше верхней строки: верх становится строкой щелчка, нижняя
	// (7) остаётся на месте.
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(0));
	QCOMPARE(editor.selectedText(),
		QStringLiteral("l0\nl1\nl2\nl3\nl4\nl5\nl6\nl7"));

	// То же от исходного выделения 2..5: щелчок по 4-й строке (индекс 3)
	// даёт 2..3, затем по 7-й (индекс 6) — 2..6.
	editor.setCursorPosition(2, 1);
	editor.setCursorPosition(5, 2, /*keepAnchor*/ true);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(3));
	QCOMPARE(editor.selectedText(), QStringLiteral("l2\nl3"));
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(6));
	QCOMPARE(editor.selectedText(), QStringLiteral("l2\nl3\nl4\nl5\nl6"));

	// И от того же выделения щелчок выше верха: с 1-й строки (индекс 0)
	// до нижней строки выделения (5).
	editor.setCursorPosition(2, 1);
	editor.setCursorPosition(5, 2, /*keepAnchor*/ true);
	QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier,
		pointForLine(0));
	QCOMPARE(editor.selectedText(), QStringLiteral("l0\nl1\nl2\nl3\nl4\nl5"));
}

void TestPagedTextEditor::embeddedTextViewApi() {
	PagedTextEditor editor;
	editor.resize(400, 300);

	// Встроенному редактору документ не открывают: текст ставится напрямую.
	QCOMPARE(editor.text(), QString());
	QVERIFY(editor.setText(QStringLiteral("a\nb")));
	QCOMPARE(editor.text(), QStringLiteral("a\nb"));
	QCOMPARE(editor.lineCount(), 2);
	QVERIFY(!editor.isModified());

	editor.setPlaceholderText(QStringLiteral("пусто"));
	QCOMPARE(editor.placeholderText(), QStringLiteral("пусто"));

	// Правка делает документ изменённым, markContentSaved фиксирует точку.
	QVERIFY(editor.insertText(QStringLiteral("x")));
	QVERIFY(editor.isModified());
	editor.markContentSaved();
	QVERIFY(!editor.isModified());
}

void TestPagedTextEditor::documentDataModeSavesToContext() {
	TestCommandController controller;
	controller.initSystemContexts();

	PagedTextDocument document;
	auto context = controller.globalContext()->createDocumentContext(
		QStringLiteral("data-mode"));
	context->setVariable(QStringLiteral("data"), QStringLiteral("script line"));
	document.setContext(context);

	// Текст из data показан как исходное содержимое, правок ещё нет.
	QCOMPARE(document.editor()->text(), QStringLiteral("script line"));
	QVERIFY(!document.isModified());
	QCOMPARE(document.title(), QStringLiteral("Данные"));

	QSignalSpy saveEvents(context.get(), &CommandContext::eventFired);
	QVERIFY(document.editor()->insertText(QStringLiteral("new ")));
	QVERIFY(document.isModified());
	QVERIFY(document.save());
	QCOMPARE(context->variable(QStringLiteral("data")).toString(),
		QStringLiteral("new script line"));
	QVERIFY(!document.isModified());

	// Документ сообщает о сохранении: на это событие подписан SystemRouter.
	bool saveCompleted = false;
	for (const auto& arguments : saveEvents) {
		if (arguments.at(0).toString() == CommandContext::documentSaveCompleteEvent()) {
			saveCompleted = true;
		}
	}
	QVERIFY(saveCompleted);

	// `data` может появиться и после создания документа — так SystemRouter
	// отдаёт скрипт уже открытому text-editor.
	PagedTextDocument late;
	late.setContext(controller.globalContext()->createDocumentContext(
		QStringLiteral("data-late")));
	QCOMPARE(late.editor()->text(), QString());
	QVERIFY(!late.isModified());
	late.context()->setVariable(QStringLiteral("data"),
		QStringLiteral("late script"));
	QCOMPARE(late.editor()->text(), QStringLiteral("late script"));
	QVERIFY(!late.isModified());
}


void TestPagedTextEditor::documentPathHasLocationAliasAndTitle() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const auto path = dir.filePath(QStringLiteral("note.txt"));

	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	QVERIFY(file.write("hello") == 5);
	file.close();

	TestCommandController controller;
	controller.initSystemContexts();

	PagedTextDocument document;
	auto context = controller.globalContext()->createDocumentContext(
		QStringLiteral("editor"));
	QVERIFY(context->setVariable(QStringLiteral("path"), path));
	document.setContext(context);

	// `path` — имя переменной, `location` — её второе имя (алиас): значение
	// одно, документ находится по обоим именам, и оба видны в перечислении.
	QVERIFY(context->variableNames().contains(QStringLiteral("location")));
	QVERIFY(context->variableNames().contains(QStringLiteral("path")));
	QCOMPARE(context->variable(QStringLiteral("location")).toString(), path);
	QCOMPARE(document.title(), QStringLiteral("note.txt"));
	QCOMPARE(document.tabToolTip(), path);

	// Запись по алиасу — та же переменная пути: файл переоткрывается.
	const auto other = dir.filePath(QStringLiteral("other.txt"));
	QFile second(other);
	QVERIFY(second.open(QIODevice::WriteOnly));
	QVERIFY(second.write("world") == 5);
	second.close();
	QVERIFY(context->setVariable(QStringLiteral("location"), other));
	QCOMPARE(context->variable(QStringLiteral("path")).toString(), other);
	QCOMPARE(document.title(), QStringLiteral("other.txt"));
	QTRY_COMPARE_WITH_TIMEOUT(document.editor()->text(), QStringLiteral("world"), 5000);

	// В метаданных типа объявлены оба имени: документ находят и по `path`,
	// и по `location` (список переменных в диалоге создания документа).
	PagedTextDocumentMetadata metadata;
	QStringList declared;
	for (const auto& variable : metadata.variables()) {
		declared << variable.name;
	}
	QCOMPARE(declared,
		QStringList({ QStringLiteral("path"), QStringLiteral("location") }));

	// Документ без файла: оба имени всё равно есть в контексте и видны в
	// списке переменных.
	PagedTextDocument empty;
	auto emptyContext = controller.globalContext()->createDocumentContext(
		QStringLiteral("empty"));
	empty.setContext(emptyContext);
	QVERIFY(emptyContext->variableNames().contains(QStringLiteral("path")));
	QVERIFY(emptyContext->variableNames().contains(QStringLiteral("location")));

	// Адрес, переданный до привязки контекста под именем алиаса (диалог
	// создания пишет переменные раньше setContext), не теряется: он становится
	// значением общей записи `path`.
	PagedTextDocument preset;
	auto presetContext = controller.globalContext()->createDocumentContext(
		QStringLiteral("preset"));
	QVERIFY(presetContext->setVariable(QStringLiteral("location"), other));
	preset.setContext(presetContext);
	QCOMPARE(presetContext->variable(QStringLiteral("path")).toString(), other);
	QCOMPARE(presetContext->variable(QStringLiteral("location")).toString(), other);
	QCOMPARE(preset.title(), QStringLiteral("other.txt"));
}
void TestPagedTextEditor::restoresCachedStateAndHistory() {
	PagedTextEditor source;
	source.setText(QStringLiteral("one\ntwo"));
	source.setCursorPosition(0, 0);
	QVERIFY(source.insertText(QStringLiteral("zero\n")));

	const QByteArray bufferState = source.exportBufferState();
	const QByteArray historyState = source.exportHistoryState();
	QVERIFY(!bufferState.isEmpty());
	QVERIFY(!historyState.isEmpty());

	PagedTextEditor restored;
	QVERIFY(restored.restoreCachedState(bufferState, historyState));
	QCOMPARE(restored.text(), source.text());
	QVERIFY(restored.canUndo());
	QVERIFY(restored.undo());
	QCOMPARE(restored.text(), QStringLiteral("one\ntwo"));
}

void TestPagedTextEditor::restoreRecoversZeroMaxLineLength() {
	PagedTextEditor source;
	source.setText(QStringLiteral("one\ntwo"));
	source.setCursorPosition(0, 0);
	QVERIFY(source.insertText(QStringLiteral("zero\n")));
	const QByteArray state = source.exportBufferState();
	QVERIFY(!state.isEmpty());

	// Портим максимальную длину строки, как в старых сессиях.
	QDataStream in(state);
	in.setVersion(QDataStream::Qt_6_0);
	QByteArray magic;
	qint32 version = 0;
	QString path;
	QByteArray codec;
	QVector<qint64> starts;
	qint64 size = 0;
	QString newline;
	bool bom = false;
	qint32 maxLength = 0;
	qint32 pages = 0;
	in >> magic >> version >> path >> codec >> starts >> size >> newline
		>> bom >> maxLength >> pages;
	QVERIFY(in.status() == QDataStream::Ok);
	const QByteArray tail = state.mid(in.device()->pos());

	QByteArray broken;
	QDataStream out(&broken, QIODevice::WriteOnly);
	out.setVersion(QDataStream::Qt_6_0);
	out << magic << version << path << codec << starts << size << newline
		<< bom << qint32(0) << pages;
	out.writeRawData(tail.constData(), tail.size());

	PagedTextEditor restored;
	QString error;
	QVERIFY2(restored.restoreCachedState(broken, QByteArray(), &error),
		qPrintable(error));
	QCOMPARE(restored.text(), source.text());
	QVERIFY(restored.maxLineLength() > 0);
}

void TestPagedTextEditor::readingMarginsConstrainContent() {
	PagedTextEditor editor;
	editor.resize(400, 200);
	editor.setText(QStringLiteral("text"));
	editor.show();
	QCoreApplication::processEvents();

	const int wideWidth = editor.viewport()->width();
	editor.setContentMargins(QMargins(10, 6, 10, 6));
	editor.setContentMaxWidth(200);
	QCoreApplication::processEvents();

	QVERIFY(editor.viewport()->width() < wideWidth);
	QVERIFY(editor.viewport()->width() <= 200);
	QCOMPARE(editor.contentMargins(), QMargins(10, 6, 10, 6));
	QCOMPARE(editor.contentMaxWidth(), 200);
}

void TestPagedTextEditor::foldingCollapsesBlock() {
	PagedTextEditor editor;
	editor.resize(300, 200);
	editor.setText(QStringLiteral("a\n/* start\nmiddle\nend */\nb"));

	auto rules = std::make_shared<SimpleHighlightRules>();
	HighlightRule rule;
	rule.kind = HighlightRule::Kind::Block;
	rule.fold = true;
	rule.startText = QStringLiteral("/\\*");
	rule.endText = QStringLiteral("\\*/");
	rule.start = QRegularExpression(QStringLiteral("/\\*"));
	rule.end = QRegularExpression(QStringLiteral("\\*/"));
	rule.style = QStringLiteral("comment");
	QVERIFY(rules->addRule(rule));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("test");
	language->rules = rules;
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const auto blocks = editor.foldableBlocks();
	QCOMPARE(blocks.first().first, 1);
	QCOMPARE(blocks.first().second, 3);

	const int maximum = editor.verticalScrollBar()->maximum();
	QVERIFY(editor.toggleFold(1));
	QVERIFY(editor.verticalScrollBar()->maximum() < maximum);
	QVERIFY(editor.toggleFold(1));
	QCOMPARE(editor.verticalScrollBar()->maximum(), maximum);
}

void TestPagedTextEditor::foldingJsonBrackets() {
	PagedTextEditor editor;
	editor.resize(300, 200);
	editor.setText(QStringLiteral("{\n  \"a\": 1\n}"));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const auto blocks = editor.foldableBlocks();
	QCOMPARE(blocks.first().first, 0);
	QCOMPARE(blocks.first().second, 2);
}

void TestPagedTextEditor::foldingXmlElements() {
	PagedTextEditor editor;
	editor.resize(300, 200);
	editor.setText(QStringLiteral(
		"<root>\n  <child>\n    value\n  </child>\n</root>"));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("xml");
	language->info.foldMode = QStringLiteral("xml");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const auto blocks = editor.foldableBlocks();
	QCOMPARE(blocks.first().first, 0);
	QCOMPARE(blocks.first().second, 4);
}

void TestPagedTextEditor::foldingYamlIndentation() {
	PagedTextEditor editor;
	editor.resize(300, 200);
	editor.setText(QStringLiteral(
		"root:\n  child: 1\n  other: 2\nnext: 3"));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("yaml");
	language->info.foldMode = QStringLiteral("indent");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const auto blocks = editor.foldableBlocks();
	QCOMPARE(blocks.first().first, 0);
	QCOMPARE(blocks.first().second, 2);
}

void TestPagedTextEditor::foldingUpdatesIncrementallyAfterEdit() {
	PagedTextEditor editor;
	QString text = QStringLiteral("{\n");
	for (int line = 0; line < 1200; line++) {
		text += QStringLiteral("  \"key%1\": 1,\n").arg(line);
	}
	text += QStringLiteral("}\n");
	editor.setText(text);

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const int originalEnd = editor.foldableBlocks().first().second;

	// Правка в середине: локальный скан должен сохранить внешний блок и
	// сдвинуть его конец на добавленную строку.
	editor.setCursorPosition(600, 0);
	QVERIFY(editor.insertText(QStringLiteral("\n")));
	QTRY_VERIFY_WITH_TIMEOUT(!editor.foldableBlocks().isEmpty(), 5000);
	const auto blocks = editor.foldableBlocks();
	QCOMPARE(blocks.first().first, 0);
	QCOMPARE(blocks.first().second, originalEnd + 1);
}

void TestPagedTextEditor::foldingNestedBlocksCanBeDisabled() {
	PagedTextEditor editor;
	editor.setText(QStringLiteral(
		"<root>\n  <child>\n    value\n  </child>\n</root>"));

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("xml");
	language->info.foldMode = QStringLiteral("xml");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());
	editor.setFoldingEnabled(true);

	QTRY_COMPARE_WITH_TIMEOUT(editor.foldableBlocks().size(), 2, 5000);
	QVERIFY(editor.isNestedFoldingEnabled());

	editor.setNestedFoldingEnabled(false);
	QCOMPARE(editor.foldableBlocks().size(), 1);
	QCOMPARE(editor.foldableBlocks().first().first, 0);
	QCOMPARE(editor.foldableBlocks().first().second, 4);

	editor.setNestedFoldingEnabled(true);
	QCOMPARE(editor.foldableBlocks().size(), 2);
}

void TestPagedTextEditor::enterKeepsIndentation() {
	PagedTextEditor editor;
	editor.setText(QStringLiteral("    text"));
	editor.setCursorPosition(0, 8);

	QTest::keyClick(&editor, Qt::Key_Return);
	QCOMPARE(editor.text(), QStringLiteral("    text\n    "));
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.cursorColumn(), 4);
}

void TestPagedTextEditor::enterIndentsAfterOpeningBracket() {
	PagedTextEditor editor;
	editor.setTabWidth(4);
	editor.setText(QStringLiteral("{"));
	editor.setCursorPosition(0, 1);

	auto language = std::make_shared<HighlightLanguage>();
	language->info.id = QStringLiteral("json");
	language->info.foldMode = QStringLiteral("brackets");
	language->rules = std::make_shared<SimpleHighlightRules>();
	editor.setHighlightingLanguage(language.get());

	QTest::keyClick(&editor, Qt::Key_Return);
	QCOMPARE(editor.text(), QStringLiteral("{\n    "));
	QCOMPARE(editor.cursorLine(), 1);
	QCOMPARE(editor.cursorColumn(), 4);
}

void TestPagedTextEditor::replaceDialogDoesNotBuildAllLargeResults() {
	PagedTextEditor editor;
	QString data;
	for (int line = 0; line < 10000; line++) {
		data += QStringLiteral("match\n");
	}
	editor.setText(data);
	editor.setSearchQuery(QStringLiteral("match"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 10000, 10000);

	// Диалог не должен создавать по элементу и кнопке на каждое совпадение:
	// это и вешало приложение на больших файлах.
	ReplaceDialog dialog(&editor);
	dialog.setQuery(QStringLiteral("match"));
	dialog.refreshResults();

	auto* results = dialog.findChild<QTreeWidget*>(QStringLiteral("ReplaceResults"));
	QVERIFY(results);
	QCOMPARE(results->topLevelItemCount(), 200);
}

void TestPagedTextEditor::replaceDialogPaginatesResults() {
	PagedTextEditor editor;
	QString data;
	for (int line = 0; line < 450; line++) {
		data += QStringLiteral("match\n");
	}
	editor.setText(data);
	editor.setSearchQuery(QStringLiteral("match"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 450, 10000);

	ReplaceDialog dialog(&editor);
	dialog.setQuery(QStringLiteral("match"));
	dialog.refreshResults();

	auto* results = dialog.findChild<QTreeWidget*>(QStringLiteral("ReplaceResults"));
	auto* next = dialog.findChild<QPushButton*>(QStringLiteral("ReplaceNextPage"));
	auto* previous = dialog.findChild<QPushButton*>(QStringLiteral("ReplacePreviousPage"));
	auto* label = dialog.findChild<QLabel*>(QStringLiteral("ReplacePageLabel"));
	QVERIFY(results && next && previous && label);

	QCOMPARE(results->topLevelItemCount(), 200);
	QCOMPARE(results->topLevelItem(0)->data(0, Qt::UserRole).toInt(), 0);
	QVERIFY(next->isEnabled());
	QVERIFY(!previous->isEnabled());

	next->click();
	QCOMPARE(results->topLevelItemCount(), 200);
	QCOMPARE(results->topLevelItem(0)->data(0, Qt::UserRole).toInt(), 200);
	QVERIFY(label->text().contains(QStringLiteral("2")));

	next->click();
	QCOMPARE(results->topLevelItemCount(), 50);
	QCOMPARE(results->topLevelItem(0)->data(0, Qt::UserRole).toInt(), 400);
	QVERIFY(!next->isEnabled());

	previous->click();
	QCOMPARE(results->topLevelItemCount(), 200);
	QCOMPARE(results->topLevelItem(0)->data(0, Qt::UserRole).toInt(), 200);
}

void TestPagedTextEditor::replaceDialogSearchFromDialogBuildsFirstPage() {
	PagedTextEditor editor;
	QString data;
	for (int line = 0; line < 450; line++) {
		data += QStringLiteral("match\n");
	}
	editor.setText(data);

	ReplaceDialog dialog(&editor);
	auto* searchEdit = dialog.findChild<QLineEdit*>(
		QStringLiteral("ReplaceSearchEdit"));
	auto* searchButton = dialog.findChild<QPushButton*>(
		QStringLiteral("ReplaceSearchButton"));
	auto* results = dialog.findChild<QTreeWidget*>(
		QStringLiteral("ReplaceResults"));
	QVERIFY(searchEdit && searchButton && results);

	// Поиск запускается из диалога; до завершения список не строится, после
	// завершения появляется только первая страница.
	searchEdit->setText(QStringLiteral("match"));
	searchButton->click();
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 450, 10000);
	QTRY_COMPARE_WITH_TIMEOUT(results->topLevelItemCount(), 200, 10000);
}

void TestPagedTextEditor::replaceAllIsSingleUndoStep() {
	PagedTextEditor editor;
	editor.setText(QStringLiteral("one one one"));
	editor.setSearchQuery(QStringLiteral("one"));
	QTRY_COMPARE_WITH_TIMEOUT(editor.searchMatchCount(), 3, 10000);

	QCOMPARE(editor.replaceAllSearchMatches(QStringLiteral("one"),
		QStringLiteral("two")), 3);
	QCOMPARE(editor.text(), QStringLiteral("two two two"));

	// Один undo возвращает весь результат массовой замены, а не последнее
	// совпадение; redo так же применяет его целиком.
	QVERIFY(editor.undo());
	QCOMPARE(editor.text(), QStringLiteral("one one one"));
	QVERIFY(editor.redo());
	QCOMPARE(editor.text(), QStringLiteral("two two two"));
}

QTEST_MAIN(TestPagedTextEditor)
#include "test_paged_text_editor.moc"
