#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/Base/background_task_registry.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/DataStream/paged_text/text_layout.h"
#include "Libs/BaseWidgets/editor/navigation/text_navigation.h"
#include "Libs/DataStream/paged_text/paged_document_buffer.h"
#include "Libs/DataStream/paged_text/paged_edit_history.h"
#include "Libs/DataStream/paged_text/paged_file_indexer.h"
#include "Libs/DataStream/paged_text/paged_line_chunks.h"
#include "Libs/DataStream/paged_text/paged_search.h"
#include "Libs/DataStream/paged_text/paged_text_cursor.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_highlighter.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_fold_index.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_renderer.h"

#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QList>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QTextCodec>
#include <QTextLine>
#include <QThread>
#include <QTimer>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <QtMath>
#include <QUuid>

#include <atomic>
#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace {

/// Дополнительный отступ справа, чтобы последний символ не упирался в край.
constexpr int kHorizontalMarginPx = 24;

/// Виды простых правок, которые история склеивает в один шаг отмены.
constexpr int kMergeInsert = 1;
constexpr int kMergeBackspace = 2;
constexpr int kMergeDelete = 3;

/// Задержка перезапуска поиска после правки: не считаем весь файл на
/// каждое нажатие клавиши.
constexpr int kSearchRefreshDelayMs = 150;

/// Задержка пересчёта сворачиваемых блоков после правки.
constexpr int kFoldRefreshDelayMs = 400;

/// Ширина колонки кнопок блоков: меню и сворачивание.
constexpr int kFoldButtonWidth = 16;
constexpr int kFoldGutterWidth = 2 * kFoldButtonWidth;

/// Толщина одной отметки строки и промежуток между ними.
constexpr int kMarkWidth = 3;
constexpr int kMarkGap = 2;
/// Полоса отметок слева от кнопок блоков: строки с курсорами, вхождения
/// выделенного слова, найденные совпадения поиска.
constexpr int kMarkStripWidth = 3 * kMarkWidth + 2 * kMarkGap;

/// Длина подписи задачи поиска: запрос может быть многострочным (вставка из
/// буфера), а подпись показывается в статус-баре. Задача всегда однострочная.
constexpr int kSearchLabelLength = 64;

/// Подпись фоновой задачи поиска: одна строка ограниченной длины.
QString searchTaskLabel(const QString& query) {
	QString text = query.simplified();
	if (text.size() > kSearchLabelLength) {
		text = text.left(kSearchLabelLength - 1) + QChar(0x2026);
	}
	return PagedTextEditor::tr("Поиск: %1").arg(text);
}

} // namespace

struct PagedTextEditor::Private {
	PagedTextEditor* q = nullptr;

	QString path;
	QString encodingName = QStringLiteral("UTF-8");
	QTextCodec* codec = nullptr;
	/// Подсказка пустого документа (встроенный редактор без файла).
	QString placeholder;

	bool indexing = false;
	bool ready = false;
	bool wrapLines = false;
	bool showLineNumbers = true;
	/// Поля режима чтения и фактически применённые поля viewport.
	QMargins contentMargins;
	int contentMaxWidth = 0;
	QMargins appliedViewportMargins;
	bool applyingViewportMargins = false;
	bool readOnly = false;
	/// Заморозка: читать можно, менять масштаб и прокручивать — нет.
	bool frozen = false;
	/// Мышь ставит курсор и выделяет текст; у встроенного редактора это
	/// решает владелец.
	bool mouseSelectionEnabled = true;
	/// Автопрокрутка при выделении за краем области.
	bool selectionAutoScrollEnabled = true;
	bool cursorLineHighlightEnabled = true;
	QString error;

	int lines = 0;
	int maxLineLength = 0;
	qint64 fileSize = 0;
	QVector<qint64> lineStarts;

	PagedDocumentBuffer ownedBuffer;
	/// Текущая модель: собственная либо предоставленная общим буфером.
	PagedDocumentBuffer* buffer = &ownedBuffer;
	/// Общий буфер из документа; nullptr — редактор работает с ownedBuffer.
	std::shared_ptr<IPagedTextBuffer> source;
	quint64 sourceRevision = 0;
	/// Ревизия, зафиксированная «сохранением в буфер» (без файла).
	quint64 savedRevision = 0;
	PagedEditHistory history;
	PagedLineChunks chunks;
	PagedTextHighlighter highlighter;
	/// Размер шрифта при создании редактора: точка отсчёта для масштаба
	/// размеров подсветки (заголовки Markdown и т. п.).
	int baseFontPointSize = 10;
	bool highlightingEnabled = true;
	const LanguageService* languageService = nullptr;
	FormatterPluginManager* formatterManager = nullptr;
	FormatterPlugin* currentFormatter = nullptr;
	QString formatSource;
	/// Временный файл, через который форматируется несохранённый документ;
	/// живёт все время форматирования и удаляется вместе с ним.
	QString formatTempPath;
	/// Реестр фоновых задач приложения. Приходит от документа из контекста
	/// (`CommandController`), поэтому глобального синглтона нет; nullptr —
	/// задачи не регистрируются.
	QPointer<BackgroundTaskRegistry> tasks;
	/// Идентификаторы задач постоянны: вычисляются один раз в конструкторе.
	QString indexId;
	QString searchId;
	QString formatId;

	/// Ширина отступа/табуляции, стратегии Tab и сохранения.
	int tabWidth = TextLayout::kDefaultTabWidth;
	Extensions::TextEdit::TabMode tabMode = Extensions::TextEdit::TabMode::Spaces;
	Extensions::TextEdit::TabMode saveTabMode = Extensions::TextEdit::TabMode::Spaces;
	/// Подставляемая стратегия Ctrl+Left/Right (nullptr — по умолчанию).
	const ITextNavigationStrategy* navigation = nullptr;

	bool modified = false;
	/// Содержимое страниц — исходный текст документа: правок пользователя
	/// ещё нет. Выставляется `setText()` и `markContentSaved()`.
	bool contentSaved = false;
	bool undoAvailable = false;
	bool redoAvailable = false;
	/// Последнее известное состояние доступа к общему буферу (для сигнала).
	bool lastWriteAccess = true;
	int spilledPages = 0;

	QFutureWatcher<PagedIndexResult>* watcher = nullptr;
	std::shared_ptr<std::atomic_bool> cancelFlag;
	quint64 generation = 0;
	quint64 activeGeneration = 0;

	int cursorLine = 0;
	int cursorColumn = 0;
	int anchorLine = 0;
	int anchorColumn = 0;
	/// Дополнительные курсоры (без основного): на каждой строке не больше
	/// одного курсора. Основной хранится в полях выше.
	QVector<PagedCursorState> extraCursors;
	bool selecting = false;
	/// Выделение протягиванием по полосе номеров строк: строка под курсором
	/// мыши становится активной границей выделения.
	bool gutterSelecting = false;
	/// Строка закреплённой границы выделения по полосе.
	int gutterAnchorLine = 0;
	/// Курсоры, которые сохраняются при протягивании по полосе с Ctrl.
	QVector<PagedCursorState> gutterCursors;
	/// Прямоугольное выделение Shift+Alt: начало области — верхний курсор.
	bool blockActive = false;
	bool blockSelecting = false;
	int blockAnchorLine = 0;
	int blockAnchorColumn = 0;
	int blockActiveLine = 0;
	int blockActiveColumn = 0;
	int restoreLine = -1;
	int restoreCursorLine = -1;
	int restoreCursorColumn = 0;

	QString searchText;
	QVector<PagedSearchMatch> searchMatches;
	int searchTotal = 0;
	int searchCurrent = -1;
	bool searching = false;
	bool searchSelectionActive = false;
	bool searchCaseSensitive = false;
	bool searchJumpOnFinish = true;
	int rowOffsetPx = 0;
	bool loadingMoreHorizontally = false;
	QFutureWatcher<PagedSearchOutcome>* searchWatcher = nullptr;
	std::shared_ptr<std::atomic_bool> searchCancel;
	quint64 searchGeneration = 0;
	quint64 searchActiveGeneration = 0;
	QTimer* searchRefreshTimer = nullptr;

	/// Сворачивание блоков start/end.
	bool foldingEnabled = false;
	bool nestedFolding = true;
	bool embeddedFolding = true;
	bool blockHighlight = true;
	FoldTheme foldTheme;
	QVector<PagedFoldRange> foldBlocks;
	QSet<int> foldedStarts;
	QFutureWatcher<PagedFoldIndex>* foldWatcher = nullptr;
	PagedFoldIndex foldIndex;
	QTimer* foldRefreshTimer = nullptr;
	std::shared_ptr<std::atomic_bool> foldCancel;
	quint64 foldGeneration = 0;
	quint64 foldResultGeneration = 0;
	/// Правка, после которой нужен не полный, а локальный пересчёт блоков.
	int foldEditLine = -1;
	int foldLineDelta = 0;

	void clearPages();
	const QString& indexTaskId() const;
	const QString& searchTaskId() const;
	const QString& formatTaskId() const;
	/// Зарегистрировать фоновую задачу, если реестр доступен.
	void beginBackgroundTask(const QString& id, const QString& label);
	/// Завершить фоновую задачу, если реестр доступен.
	void endBackgroundTask(const QString& id);
	/// Завершить задачи чтения файла: индексацию и поиск.
	void endFileTasks();
	QString lineAt(int line) const;
	QString visibleText(int line) const;
	int lineLimit(int line) const;
	int maxLineLimit() const;
	void maybeLoadMoreHorizontally();
	void updateScrollBars();

	int lineHeight() const;
	/// Отступы содержимого, которые редактор применит при заданной ширине:
	/// отступы темы плюс центрирование колонки.
	QMargins marginsForWidth(int width) const;
	/// Позиция (строка, колонка) в общем тексте: строки разделены '\n'.
	int offsetOf(int line, int column) const;
	/// Обратный перевод позиции в общем тексте в строку и колонку.
	void lineColumnAt(int offset, int& line, int& column) const;
	bool hasSelection() const;
	void normalizedSelection(int& startLine, int& startColumn,
		int& endLine, int& endColumn) const;
	QString selectedToken() const;
	int lineNumberWidth() const;
	int gutterWidth() const;
	int foldGutterLeft() const;
	int logicalLineAtY(int y) const;
	bool positionAt(int x, int y, int& line, int& column) const;
	void ensureCursorVisible();
	bool cursorRowGeometry(int line, int& y, int& height) const;
	const ITextNavigationStrategy& navigationStrategy() const;
	QVector<QTextLayout::FormatRange> formatsForLine(int line) const;
	TextLayout layoutForLine(int line, int width) const;
	void selectMatch(int index);
	void updateCurrentForCursor();
	void moveCursorVertically(int delta, bool keepAnchor);
	void moveCursorsByToken(int direction, bool keepAnchor);
	void deleteByToken(int direction);
	void insertLineAbove();
	/// Перевести Enter на новую строку с учётом языка и текущего отступа.
	void insertNewLineWithIndent();
	QString lineIndent(int line, int column) const;
	void scrollViewportByLine(int delta);

	// Редактирование.
	struct EditRange {
		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		QString text;
	};

	bool canEdit() const;
	/// Прервать текущее форматирование и убрать его временный файл.
	void cancelFormatting();
	/// Удалить временный файл форматирования, если он есть.
	void clearFormatTemp();
	/// Подготовить текст для форматирования: для сохранённого документа без
	/// правок он читается из файла, для несохранённого — из временного файла,
	/// куда выгружено текущее содержимое (inMemory = true).
	bool prepareFormatSource(QString& source, bool& inMemory, QString& error);
	void resetEditState();
	/// Снять флаги отмены/повтора, не трогая саму историю.
	void resetHistoryFlags();
	/// Зафиксировать текст чистых страниц в истории перед записью файла.
	///
	/// Снимок чистой страницы означает «читать из файла»; после записи это
	/// вернуло бы уже сохранённое содержимое. Вызывать до `saveTo()`.
	void materializeHistory();
	/// Число строк до переиндексации для `openFile(..., keepHistory)`;
	/// -1 — история не сохраняется.
	///
	/// Номера страниц в снимках истории привязаны к раскладке страниц, а
	/// раскладка — к числу исходных строк. Если после записи строк стало
	/// другое число, восстановление снимка сдвинуло бы границы страниц
	/// (лишняя пустая строка или потерянная хвостовая) — такую историю
	/// лучше выбросить, чем применить наполовину.
	int historyLinesBefore = -1;
	/// Раскладка страниц, которую `openFile()` должен принять за исходную;
	/// -1 — взять текущую (нужно `detachBufferToFile()`).
	int pendingHistoryLines = -1;
	bool replaceRange(int startLine, int startColumn, int endLine, int endColumn,
		const QString& text, int mergeKind);
	void syncModel();
	void afterEdit();
	void applyHistoryState(const PagedCursorState& cursor,
		const QVector<PagedCursorState>& extraCursors);
	void backspace();
	void deleteForward();
	void startSearch(const QString& query, bool jump);
	void scheduleSearchRefresh();
	void syncSpillState();

	// Сворачивание блоков.
	void startFoldScan();
	void scheduleFoldScan();
	/// Только свёрнутые диапазоны, без перекрытий.
	QVector<PagedFoldRange> activeFoldRanges() const;
	int displayLineCount() const;
	int hiddenLinesBefore(int line) const;
	int logicalForDisplay(int display) const;
	int displayForLogical(int line) const;
	int nextVisibleLine(int line) const;
	bool isHidden(int line) const;
	/// Диапазон блока, начинающегося на строке.
	bool foldRangeAtStart(int line, PagedFoldRange& range) const;
	/// Курсор над реально нарисованной кнопкой блока (меню или свернуть).
	bool foldButtonAt(int x, int y) const;
	int foldGutterWidth() const;
	int markStripLeft() const;

	// Многокурсорный режим.
	bool cursorHasSelection(const PagedCursorState& cursor) const;
	PagedCursorState primaryState() const;
	void setPrimaryState(const PagedCursorState& state);
	QVector<PagedCursorState> allCursors() const;
	QVector<PagedCursorState> orderedCursors() const;
	bool anySelection() const;
	void clearExtraCursors();
	void applyCursorSet(const QVector<PagedCursorState>& cursors);
	void toggleCursorAt(int line, int column);
	QString selectionText(const PagedCursorState& cursor) const;
	void normalizedCursor(const PagedCursorState& cursor, int& startLine,
		int& startColumn, int& endLine, int& endColumn) const;
	void mapCaretAfterEdit(const QVector<EditRange>& edits, int index,
		int& line, int& column) const;
	/// Сдвиг строки от правок, которые начинаются выше `index`.
	int lineDeltaAbove(const QVector<EditRange>& edits, int index) const;
	bool applyEdits(const QVector<EditRange>& edits,
		const QVector<PagedCursorState>& caretsAfter, int mergeKind);
	bool applyInsertionText(const QString& text, int mergeKind);
	void applyInsertionForCursors(const QVector<QString>& texts);
	QVector<PagedCursorState> caretSetForEdits(const QVector<EditRange>& edits) const;
	/// Курсоры, у которых выделена вставленная правкой копия: каретка — в
	/// конце вставки, якорь — в заданном начале копии (`selectionStarts[i]`
	/// в координатах до правки).
	QVector<PagedCursorState> selectionSetForEdits(
		const QVector<EditRange>& edits,
		const QVector<QPair<int, int>>& selectionStarts) const;
	bool lineDeleteRange(int line, int& startLine, int& startColumn,
		int& endLine, int& endColumn) const;
	void cutContent();
	/// Строки, на которые действуют курсоры: от начала выделения до его
	/// конца, без повторов, по возрастанию.
	QVector<int> cursorLines() const;
	/// Непрерывные участки cursorLines(): блоки для перемещения строк.
	QVector<QPair<int, int>> cursorLineRuns() const;
	/// Есть ли выделение, целиком закрывающее хотя бы одну строку.
	bool hasLineWiseSelection() const;
	/// Строки, целиком закрытые выделением одного курсора.
	bool fullySelectedLines(const PagedCursorState& cursor, int& firstLine,
		int& lastLine) const;
	/// Границы выделения по строкам: верхняя и нижняя строки всех курсоров
	/// с учётом якорей выделений.
	void selectionLineBounds(int& top, int& bottom) const;
	/// Tab/Shift+Tab: добавить или убрать ведущий '\t' у строк под курсорами.
	void indentLines(bool unindent);
	/// Alt+Up/Down: сдвинуть строки под курсорами и сохранить выделение.
	void moveLinesBy(int delta);
	/// Ctrl+L: удалить строки под курсорами, не трогая буфер обмена.
	void deleteLines();
	/// Ctrl+D: дублировать выделенные строки ниже либо выделение справа.
	void duplicateSelection();
	/// Каретки в начале удаляемых диапазонов с поправкой на удалённые выше
	/// строки (общая часть вырезания и удаления строк).
	QVector<PagedCursorState> caretsAtRemovalStarts(
		const QVector<EditRange>& merged,
		const QVector<QPair<int, int>>& starts) const;
	void pasteAtCursors(const QString& text);
	void moveAllCursorsByLine(int delta, bool keepAnchor, bool pageStep);
	void moveAllCursorsByColumn(int delta, bool keepAnchor);
	void moveAllCursorsToColumn(bool toEnd, bool keepAnchor);
	void beginBlockSelection(int line, int column);
	void updateBlockSelection(int line, int column);
	void clearBlockState();
	bool handleBlockKey(int key, int pageStep);
	/// Начать выделение по полосе номеров строк: `extend` (Shift) — от
	/// верхней или нижней строки выделения, `addCursor` (Ctrl) — добавить
	/// строку к набору курсоров, иначе выделяется только строка под мышью.
	void beginGutterSelection(int line, bool extend, bool addCursor);
	/// Продолжить протягивание по полосе до строки `line`.
	void updateGutterSelection(int line);
	/// Применить набор курсоров: сохранённые и активный по строке `line`.
	void applyGutterCursor(int line);
	void paintCursors(PagedTextPaintModel& model) const;

	// Общий буфер (IPagedTextBuffer).
	bool canWrite() const;
	/// Перечитать строки/метаданные из общего буфера после внешней правки.
	void refreshFromSource();
	/// Сообщить общему буферу о правке редактора-писателя.
	void notifySourceChanged();
	/// Заменить всё содержимое (форматирование общего буфера).
	bool replaceAllText(const QString& text);
	/// Обновить подписи и сигналы после смены прав доступа.
	void updateAccessState();
};

void PagedTextEditor::Private::clearPages() {
	buffer->clear();
}

const QString& PagedTextEditor::Private::indexTaskId() const {
	return indexId;
}

const QString& PagedTextEditor::Private::searchTaskId() const {
	return searchId;
}

const QString& PagedTextEditor::Private::formatTaskId() const {
	return formatId;
}

void PagedTextEditor::Private::beginBackgroundTask(const QString& id,
	const QString& label) {
	if (tasks) {
		tasks->beginTask(id, label);
	}
}

void PagedTextEditor::Private::endBackgroundTask(const QString& id) {
	if (tasks) {
		tasks->endTask(id);
	}
}

void PagedTextEditor::Private::endFileTasks() {
	endBackgroundTask(indexTaskId());
	endBackgroundTask(searchTaskId());
}

void PagedTextEditor::Private::cancelFormatting() {
	if (currentFormatter) {
		currentFormatter->stop();
		currentFormatter->disconnect(q);
		currentFormatter = nullptr;
		endBackgroundTask(formatTaskId());
	}
	clearFormatTemp();
}

void PagedTextEditor::Private::clearFormatTemp() {
	if (formatTempPath.isEmpty()) {
		return;
	}
	QFile::remove(formatTempPath);
	formatTempPath.clear();
}

bool PagedTextEditor::Private::prepareFormatSource(QString& source, bool& inMemory,
	QString& error) {
	QTextCodec* textCodec = codec ? codec : QTextCodec::codecForName("UTF-8");
	const auto decode = [textCodec](const QByteArray& bytes) {
		QString text = textCodec ? textCodec->toUnicode(bytes)
			: QString::fromUtf8(bytes);
		if (text.startsWith(QChar(0xFEFF))) {
			text.remove(0, 1);
		}
		return text;
	};

	// Несохранённый документ (нет пути или есть правки в памяти) нельзя
	// прочитать с диска: выгружаем его текущее содержимое во временный файл,
	// из него берём текст и держим файл до конца форматирования. Исходный
	// файл при этом не меняется.
	inMemory = path.isEmpty() || q->isModified();
	QString sourcePath = path;
	if (inMemory) {
		QString suffix = QFileInfo(path).suffix();
		if (suffix.isEmpty()) {
			suffix = QStringLiteral("txt");
		}
		// Имя уникально, а файл ещё не создан: saveTo() пишет через
		// QSaveFile (временный файл и переименование), поэтому открытый
		// дескриптор QTemporaryFile здесь не подходит.
		sourcePath = QDir::temp().filePath(QStringLiteral("paged-format-%1.%2")
			.arg(QUuid::createUuid().toString(QUuid::WithoutBraces), suffix));
		formatTempPath = sourcePath;

		QString writeError;
		if (!buffer->saveTo(sourcePath, &writeError, { })) {
			error = writeError.isEmpty()
				? q->tr("Не удалось записать временный файл: %1").arg(sourcePath)
				: writeError;
			clearFormatTemp();
			return false;
		}
	}

	QFile file(sourcePath);
	if (!file.open(QIODevice::ReadOnly)) {
		error = inMemory
			? q->tr("Не удалось прочитать временный файл: %1").arg(sourcePath)
			: q->tr("Не удалось открыть файл: %1").arg(sourcePath);
		clearFormatTemp();
		return false;
	}
	const QByteArray bytes = file.readAll();
	file.close();
	source = decode(bytes);
	return true;
}

QString PagedTextEditor::Private::lineAt(int line) const {
	if (!ready || line < 0) {
		return QString();
	}
	// Кэш числа строк отстаёт на время правки (обновляется в syncModel):
	// для новых строк источник истины — модель.
	if (line >= lines && line >= buffer->lineCount()) {
		return QString();
	}
	return buffer->lineAt(line);
}

QString PagedTextEditor::Private::visibleText(int line) const {
	return chunks.displayedText(lineAt(line), line, wrapLines, maxLineLength);
}

int PagedTextEditor::Private::lineLimit(int line) const {
	return chunks.limit(line, wrapLines, maxLineLength);
}

int PagedTextEditor::Private::maxLineLimit() const {
	return chunks.maximumLimit(wrapLines, maxLineLength);
}

void PagedTextEditor::Private::maybeLoadMoreHorizontally() {
	if (!ready || wrapLines || loadingMoreHorizontally) {
		return;
	}

	auto* horizontal = q->horizontalScrollBar();
	const int threshold = qMax(1, q->fontMetrics().horizontalAdvance(QLatin1Char('W'))) * 2;
	if (horizontal->maximum() <= 0
		|| horizontal->value() < horizontal->maximum() - threshold) {
		return;
	}

	loadingMoreHorizontally = true;
	bool loaded = false;
	const int first = q->verticalScrollBar()->value();
	const int visibleLines = qMax(1, q->verticalScrollBar()->pageStep());
	for (int i = first; i < lines && i < first + visibleLines; i++) {
		if (lineLimit(i) < lineAt(i).size()) {
			chunks.loadMore(i);
			loaded = true;
		}
	}
	loadingMoreHorizontally = false;

	if (loaded) {
		updateScrollBars();
		q->viewport()->update();
	}
}

QMargins PagedTextEditor::Private::marginsForWidth(int width) const {
	// Сначала отступы темы, затем центрирование колонки: freeSpace — то, что
	// осталось сверх максимальной ширины. Остаток от деления отдаём правой
	// стороне, чтобы колонка не смещалась больше чем на пиксель.
	QMargins margins = contentMargins;
	if (contentMaxWidth > 0) {
		const int freeSpace = width - contentMaxWidth;
		if (freeSpace > 0) {
			const int leftSide = freeSpace / 2;
			margins.setLeft(margins.left() + leftSide);
			margins.setRight(margins.right() + (freeSpace - leftSide));
		}
	}

	return margins;
}

int PagedTextEditor::Private::offsetOf(int line, int column) const {
	if (lines <= 0) {
		return 0;
	}

	if (line <= 0) {
		return qBound(0, column, lineAt(0).size());
	}

	int offset = 0;
	const int stop = qBound(0, line, lines);
	for (int current = 0; current < stop; current++) {
		offset += lineAt(current).size() + 1;
	}

	return offset + qBound(0, column, lineAt(stop < lines ? stop : lines - 1).size());
}

void PagedTextEditor::Private::lineColumnAt(int offset, int& line,
	int& column) const {
	line = 0;
	column = 0;
	if (lines <= 0) {
		return;
	}

	int remaining = qMax(0, offset);
	for (int current = 0; current < lines; current++) {
		const int length = lineAt(current).size();
		if (remaining <= length) {
			line = current;
			column = remaining;
			return;
		}

		remaining -= length + 1;
	}

	// За концом текста: конец последней строки.
	line = lines - 1;
	column = lineAt(line).size();
}

int PagedTextEditor::Private::lineHeight() const {
	return qMax(1, q->fontMetrics().height());
}

const ITextNavigationStrategy& PagedTextEditor::Private::navigationStrategy() const {
	return navigation ? *navigation : WordTextNavigationStrategy::instance();
}

QVector<QTextLayout::FormatRange> PagedTextEditor::Private::formatsForLine(
	int line) const {
	QVector<QTextLayout::FormatRange> ranges;
	if (!highlightingEnabled) {
		return ranges;
	}

	const QString text = visibleText(line);
	for (const PagedTextSpan& span : highlighter.spansForLine(line, text)) {
		const int from = qBound(0, span.start, text.size());
		const int to = qBound(0, span.start + span.length, text.size());
		if (to > from) {
			ranges.append({ from, to - from, span.format });
		}
	}
	return ranges;
}

TextLayout PagedTextEditor::Private::layoutForLine(int line, int width) const {
	return TextLayout(visibleText(line), q->font(), wrapLines, width, tabWidth,
		formatsForLine(line));
}

bool PagedTextEditor::Private::hasSelection() const {
	for (const PagedCursorState& cursor : extraCursors) {
		if (cursorHasSelection(cursor)) {
			return true;
		}
	}
	return cursorHasSelection(primaryState());
}

void PagedTextEditor::Private::normalizedSelection(int& startLine, int& startColumn,
	int& endLine, int& endColumn) const {
	if (cursorLine < anchorLine
		|| (cursorLine == anchorLine && cursorColumn < anchorColumn)) {
		startLine = cursorLine;
		startColumn = cursorColumn;
		endLine = anchorLine;
		endColumn = anchorColumn;
		return;
	}

	startLine = anchorLine;
	startColumn = anchorColumn;
	endLine = cursorLine;
	endColumn = cursorColumn;
}

QString PagedTextEditor::Private::selectedToken() const {
	if (!hasSelection()) {
		return QString();
	}

	int startLine = 0;
	int startColumn = 0;
	int endLine = 0;
	int endColumn = 0;
	normalizedSelection(startLine, startColumn, endLine, endColumn);
	if (startLine != endLine || endColumn <= startColumn
		|| endColumn - startColumn > 128) {
		return QString();
	}

	const QString text = lineAt(startLine).mid(startColumn,
		endColumn - startColumn);
	for (const QChar character : text) {
		if (!character.isLetterOrNumber() && character != QLatin1Char('_')) {
			return QString();
		}
	}
	return text;
}

int PagedTextEditor::Private::lineNumberWidth() const {
	if (!showLineNumbers) {
		return 0;
	}

	const int digits = qMax(2, QString::number(qMax(1, lines)).size());
	return q->fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits + 14;
}

int PagedTextEditor::Private::gutterWidth() const {
	// Номера строк, полоса отметок и отдельная линейка кнопок блоков.
	// Линейка существует всегда, даже если сворачивание выключено: тогда она
	// просто пустая, но текст и номера не «прыгают» при включении блоков.
	return lineNumberWidth() + kMarkStripWidth + foldGutterWidth();
}

int PagedTextEditor::Private::logicalLineAtY(int y) const {
	if (!ready || lines <= 0) {
		return 0;
	}

	const int first = logicalForDisplay(q->verticalScrollBar()->value());
	const int layoutWidth = qMax(1, q->viewport()->width() - gutterWidth() - 8);
	int top = -rowOffsetPx;
	for (int i = first; i < lines; i = nextVisibleLine(i)) {
		TextLayout layout = layoutForLine(i, layoutWidth);
		const int count = qMax(1, layout.lineCount());
		for (int visual = 0; visual < count; visual++) {
			const QTextLine textLine = layout.lineAt(visual);
			const int height = textLine.isValid()
				? qMax(1, qCeil(textLine.height())) : q->fontMetrics().height();
			if (y < top + height) {
				return i;
			}
			top += height;
		}
		if (top > q->viewport()->height()) {
			break;
		}
	}
	return qMax(0, lines - 1);
}

bool PagedTextEditor::Private::positionAt(int x, int y, int& line, int& column) const {
	if (!ready || lines <= 0) {
		return false;
	}

	const int first = logicalForDisplay(q->verticalScrollBar()->value());
	const int gutter = gutterWidth();
	const qreal contentX = x - gutter
		+ (wrapLines ? 0 : q->horizontalScrollBar()->value());
	const int layoutWidth = qMax(1, q->viewport()->width() - gutter - 8);
	int top = -rowOffsetPx;
	for (int i = first; i < lines; i = nextVisibleLine(i)) {
		const QString text = visibleText(i);
		TextLayout layout = layoutForLine(i, layoutWidth);
		int visual = 0;
		int rowTop = 0;
		int rowHeight = 0;
		if (layout.rowAtY(y - top, visual, rowTop, rowHeight)) {
			line = i;
			column = qBound(0, layout.columnAt(visual, contentX), text.size());
			return true;
		}
		const int count = qMax(1, layout.lineCount());
		for (int row = 0; row < count; row++) {
			const QTextLine textLine = layout.lineAt(row);
			top += textLine.isValid()
				? qMax(1, qCeil(textLine.height())) : q->fontMetrics().height();
		}
		if (top > q->viewport()->height()) {
			break;
		}
	}
	return false;
}

void PagedTextEditor::Private::ensureCursorVisible() {
	if (!ready || lines <= 0) {
		return;
	}

	// Свёрнутый блок не может содержать курсор: показываем его начало.
	if (foldingEnabled && isHidden(cursorLine)) {
		cursorLine = logicalForDisplay(displayForLogical(cursorLine));
		cursorColumn = qMin(cursorColumn, lineAt(cursorLine).size());
		anchorLine = cursorLine;
		anchorColumn = cursorColumn;
	}

	auto* vertical = q->verticalScrollBar();
	int cursorY = 0;
	int cursorHeight = 0;
	if (!cursorRowGeometry(cursorLine, cursorY, cursorHeight)) {
		return;
	}

	const int viewportHeight = q->viewport()->height();
	const int pageStep = qMax(1, vertical->pageStep());
	const int cursorDisplay = displayForLogical(cursorLine);
	if (cursorDisplay < vertical->value()
		|| cursorDisplay >= vertical->value() + pageStep) {
		// Далёкий переход не считаем построчно: сразу ставим строку
		// началом области и при необходимости прокручиваем внутри неё.
		vertical->setValue(cursorDisplay);
		rowOffsetPx = qMax(0, cursorY + cursorHeight - viewportHeight);
		if (cursorY < rowOffsetPx) {
			rowOffsetPx = cursorY;
		}
		return;
	}

	// Экранная позиция строки курсора относительно текущей прокрутки.
	int visibleY = -rowOffsetPx + cursorY;
	int previousHeight = 0;
	const int layoutWidth = qMax(1, q->viewport()->width() - gutterWidth() - 8);
	for (int i = logicalForDisplay(vertical->value()); i < cursorLine;
		i = nextVisibleLine(i)) {
		TextLayout layout = layoutForLine(i, layoutWidth);
		for (int visual = 0; visual < layout.lineCount(); visual++) {
			previousHeight += qMax(1, qCeil(layout.lineAt(visual).height()));
		}
	}
	visibleY += previousHeight;

	if (visibleY >= 0 && visibleY + cursorHeight <= viewportHeight) {
		return;
	}

	// Строку с найденным фрагментом ставим началом видимой области, а
	// внутри неё оставляем нужную экранную строку.
	vertical->setValue(cursorDisplay);
	rowOffsetPx = qMax(0, cursorY + cursorHeight - viewportHeight);
	if (cursorY < rowOffsetPx) {
		rowOffsetPx = cursorY;
	}
}

bool PagedTextEditor::Private::cursorRowGeometry(int line, int& y, int& height) const {
	if (line < 0 || line >= lines) {
		return false;
	}

	const QString text = visibleText(line);
	const int column = qMin(cursorColumn, text.size());
	const int layoutWidth = qMax(1, q->viewport()->width() - gutterWidth() - 8);
	TextLayout layout = layoutForLine(line, layoutWidth);
	int visual = 0;
	return layout.rowForColumn(column, visual, y, height);
}

void PagedTextEditor::Private::moveCursorVertically(int delta, bool keepAnchor) {
	if (!ready || lines <= 0) {
		return;
	}

	// Со свёрнутыми блоками двигаемся по видимым строкам: скрытые строки
	// не должны попадать под курсор.
	if (!foldedStarts.isEmpty()) {
		const int display = displayForLogical(cursorLine);
		const int target = qBound(0, display + delta, qMax(0, displayLineCount() - 1));
		const int targetLine = logicalForDisplay(target);
		if (targetLine != cursorLine) {
			q->setCursorPosition(targetLine,
				qMin(cursorColumn, lineAt(targetLine).size()), keepAnchor);
		}
		return;
	}

	const int layoutWidth = qMax(1, q->viewport()->width() - gutterWidth() - 8);
	const PagedTextPosition target = PagedTextCursor::moveVertical(
		{ cursorLine, cursorColumn }, delta,
		[this](int line) { return visibleText(line); },
		q->font(), wrapLines, layoutWidth, lines, tabWidth,
		[this](int line) { return formatsForLine(line); });
	if (target.line != cursorLine || target.column != cursorColumn) {
		q->setCursorPosition(target.line, target.column, keepAnchor);
	}
}

void PagedTextEditor::Private::moveCursorsByToken(int direction,
	bool keepAnchor) {
	if (!ready || lines <= 0 || direction == 0) {
		return;
	}

	const ITextNavigationStrategy& strategy = navigationStrategy();
	const auto moveOne = [this, &strategy, direction, keepAnchor](
		const PagedCursorState& cursor) {
		PagedCursorState result = cursor;

		// Ctrl+Left/Right без Shift сначала сворачивает выделение к его краю.
		if (cursorHasSelection(cursor) && !keepAnchor) {
			int startLine = 0;
			int startColumn = 0;
			int endLine = 0;
			int endColumn = 0;
			normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
			result.line = direction < 0 ? startLine : endLine;
			result.column = direction < 0 ? startColumn : endColumn;
			result.anchorLine = result.line;
			result.anchorColumn = result.column;
			return result;
		}

		const QString line = lineAt(cursor.line);
		int column = strategy.columnAfterMove(line, cursor.column, direction);
		int lineNumber = cursor.line;
		if (column == cursor.column) {
			// Дальше в этой строке двигаться некуда — переходим на соседнюю.
			if (direction < 0 && cursor.line > 0) {
				lineNumber--;
				column = lineAt(lineNumber).size();
			}
			else if (direction > 0 && cursor.line + 1 < lines) {
				lineNumber++;
				column = 0;
			}
		}

		result.line = lineNumber;
		result.column = column;
		if (!keepAnchor) {
			result.anchorLine = lineNumber;
			result.anchorColumn = column;
		}
		else if (!cursorHasSelection(cursor)) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<PagedCursorState> cursors;
	cursors.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		cursors.append(moveOne(cursor));
	}
	cursors.append(moveOne(primaryState()));

	clearBlockState();
	applyCursorSet(cursors);
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::deleteByToken(int direction) {
	if (!canEdit() || lines <= 0 || direction == 0) {
		return;
	}

	const ITextNavigationStrategy& strategy = navigationStrategy();
	QVector<EditRange> edits;
	for (const PagedCursorState& cursor : allCursors()) {
		if (cursorHasSelection(cursor)) {
			int startLine = 0;
			int startColumn = 0;
			int endLine = 0;
			int endColumn = 0;
			normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
			edits.append({ startLine, startColumn, endLine, endColumn, QString() });
			continue;
		}

		const QString line = lineAt(cursor.line);
		const int column = qMin(cursor.column, line.size());
		const int target = strategy.columnAfterMove(line, column, direction);
		if (direction < 0) {
			if (target < column) {
				edits.append({ cursor.line, target, cursor.line, column, QString() });
			}
			else if (column == 0 && cursor.line > 0) {
				edits.append({ cursor.line - 1,
					static_cast<int>(lineAt(cursor.line - 1).size()),
					cursor.line, 0, QString() });
			}
		}
		else {
			if (target > column) {
				edits.append({ cursor.line, column, cursor.line, target, QString() });
			}
			else if (column == line.size() && cursor.line + 1 < lines) {
				edits.append({ cursor.line, column, cursor.line + 1, 0, QString() });
			}
		}
	}

	if (!edits.isEmpty()) {
		applyEdits(edits, caretSetForEdits(edits), 0);
	}
}

void PagedTextEditor::Private::insertLineAbove() {
	if (!ready || lines <= 0) {
		return;
	}

	const QVector<PagedCursorState> cursors = allCursors();
	QVector<EditRange> edits;
	QVector<PagedCursorState> carets;
	edits.reserve(cursors.size());
	carets.reserve(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		const int column = qMin(cursor.column, lineAt(cursor.line).size());

		// Новая строка добавляется выше каждой строки с курсором; сам курсор
		// остаётся в своей строке, которая сдвигается вниз на число вставок
		// в строках выше и на собственную вставку.
		int above = 0;
		for (const PagedCursorState& other : cursors) {
			if (other.line < cursor.line) {
				above++;
			}
		}

		edits.append({ cursor.line, 0, cursor.line, 0, QStringLiteral("\n") });
		carets.append({ cursor.line + 1 + above, column,
			cursor.line + 1 + above, column });
	}

	applyEdits(edits, carets, 0);
}

QString PagedTextEditor::Private::lineIndent(int line, int column) const {
	QString text = lineAt(line);
	if (text.trimmed().isEmpty()) {
		// Пустая строка: берём отступ предыдущей непустой.
		for (int previous = line - 1; previous >= 0
			&& previous >= line - 100; previous--) {
			const QString candidate = lineAt(previous);
			if (!candidate.trimmed().isEmpty()) {
				text = candidate;
				break;
			}
		}
	}

	int length = 0;
	while (length < text.size()
		&& (text.at(length) == QLatin1Char(' ')
			|| text.at(length) == QLatin1Char('\t'))) {
		length++;
	}
	QString indent = text.left(length);
	if (text.trimmed().isEmpty()) {
		return indent;
	}

	const QString before = text.left(qBound(0, column, text.size())).trimmed();
	bool addLevel = false;
	const QString mode = highlighter.language()
		? highlighter.language()->info.foldMode.toLower() : QString();
	const QString id = highlighter.language()
		? highlighter.language()->id().toLower() : QString();

	if (mode.contains(QLatin1String("brackets")) || id == QLatin1String("json")) {
		addLevel = before.endsWith(QLatin1Char('{'))
			|| before.endsWith(QLatin1Char('['))
			|| before.endsWith(QLatin1Char('('));
	}
	else if (mode.contains(QLatin1String("indent")) || id == QLatin1String("yaml")) {
		addLevel = before.endsWith(QLatin1Char(':'));
	}
	else if (mode.contains(QLatin1String("xml")) || id == QLatin1String("xml")
		|| id == QLatin1String("html")) {
		static const QRegularExpression openingTag(
			QStringLiteral(R"(<\s*[A-Za-z_][\w:.-]*(?:\s+[^>]*)?>\s*$)"));
		const auto match = openingTag.match(before);
		addLevel = match.hasMatch() && !before.endsWith(QLatin1String("/>"));
	}

	if (addLevel) {
		indent += Extensions::TextEdit::indentText(tabWidth, tabMode);
	}
	return indent;
}

void PagedTextEditor::Private::insertNewLineWithIndent() {
	if (!canEdit()) {
		return;
	}

	QVector<QString> texts;
	texts.reserve(allCursors().size());
	for (const PagedCursorState& cursor : allCursors()) {
		texts.append(QStringLiteral("\n") + lineIndent(cursor.line, cursor.column));
	}
	applyInsertionForCursors(texts);
}

void PagedTextEditor::Private::scrollViewportByLine(int delta) {
	auto* vertical = q->verticalScrollBar();
	if (!vertical || delta == 0) {
		return;
	}

	const int value = qBound(vertical->minimum(), vertical->value() + delta,
		vertical->maximum());
	if (value != vertical->value()) {
		vertical->setValue(value);
	}
	q->viewport()->update();
}

void PagedTextEditor::Private::selectMatch(int index) {
	if (index < 0 || index >= searchMatches.size()) {
		return;
	}

	clearExtraCursors();
	clearBlockState();
	searchCurrent = index;
	searchSelectionActive = true;
	const auto& match = searchMatches.at(index);
	// Если совпадение в ещё не загруженном куске длинной строки — догружаем.
	chunks.ensureLimit(match.line, match.start + match.length,
		wrapLines, maxLineLength);
	cursorLine = match.line;
	cursorColumn = match.start;
	anchorLine = match.line;
	anchorColumn = match.start + match.length;
	ensureCursorVisible();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
	emit q->searchCurrentChanged(searchCurrent, searchTotal);
}

void PagedTextEditor::Private::updateCurrentForCursor() {
	if (searchMatches.isEmpty()) {
		if (searchCurrent != -1) {
			searchCurrent = -1;
			emit q->searchCurrentChanged(-1, 0);
		}
		return;
	}

	int index = -1;
	for (int i = 0; i < searchMatches.size(); i++) {
		const auto& match = searchMatches.at(i);
		// Курсор внутри совпадения или перед ним — это текущее совпадение.
		if (match.line > cursorLine
			|| (match.line == cursorLine
				&& match.start + match.length > cursorColumn)) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		index = 0;
	}

	if (searchCurrent != index) {
		searchCurrent = index;
		emit q->searchCurrentChanged(searchCurrent, searchTotal);
	}
}

void PagedTextEditor::Private::updateScrollBars() {
	if (!q) {
		return;
	}

	const int lineHeight = qMax(1, q->fontMetrics().height());
	const int pageStep = qMax(1, q->viewport()->height() / lineHeight);

	auto* vertical = q->verticalScrollBar();
	const int visibleLines = foldingEnabled ? displayLineCount() : lines;
	vertical->setRange(0, qMax(0, visibleLines - 1));
	vertical->setPageStep(pageStep);
	vertical->setSingleStep(1);

	const int charWidth = qMax(1, q->fontMetrics().horizontalAdvance(QLatin1Char('W')));
	const qint64 contentWidth = static_cast<qint64>(
		qMin(maxLineLength, maxLineLimit())) * charWidth + kHorizontalMarginPx;
	const int availableWidth = qMax(1, q->viewport()->width() - gutterWidth());
	const int maxHorizontal = static_cast<int>(qMin<qint64>(
		qMax<qint64>(0, contentWidth - availableWidth),
		std::numeric_limits<int>::max()));
	auto* horizontal = q->horizontalScrollBar();
	if (wrapLines) {
		horizontal->setRange(0, 0);
		horizontal->setPageStep(0);
		return;
	}
	horizontal->setRange(0, maxHorizontal);
	horizontal->setPageStep(q->viewport()->width());
	horizontal->setSingleStep(qMax(1, charWidth));
}

bool PagedTextEditor::Private::canWrite() const {
	// Собственный буфер всегда доступен для записи; общий — только писателю.
	return !source || source->hasWriteAccess(q);
}

bool PagedTextEditor::Private::canEdit() const {
	return ready && !indexing && !readOnly && !frozen && canWrite();
}

void PagedTextEditor::Private::resetEditState() {
	if (modified) {
		modified = false;
		emit q->modifiedChanged(false);
	}
	resetHistoryFlags();
}

void PagedTextEditor::Private::resetHistoryFlags() {
	if (undoAvailable) {
		undoAvailable = false;
		emit q->undoAvailableChanged(false);
	}
	if (redoAvailable) {
		redoAvailable = false;
		emit q->redoAvailableChanged(false);
	}
}

void PagedTextEditor::Private::materializeHistory() {
	PagedDocumentBuffer* model = buffer;
	if (!model) {
		return;
	}

	history.materializeSnapshots([model](int page, const PagedPageSnapshot&) {
		return model->originalPageSnapshot(page);
	});
}

void PagedTextEditor::Private::syncSpillState() {
	const int spilled = buffer->spilledPageCount();
	if (spilled == spilledPages) {
		return;
	}
	spilledPages = spilled;
	emit q->bufferSpilled(spilled);
}

PagedCursorState PagedTextEditor::Private::primaryState() const {
	return { cursorLine, cursorColumn, anchorLine, anchorColumn };
}

void PagedTextEditor::Private::setPrimaryState(const PagedCursorState& state) {
	cursorLine = state.line;
	cursorColumn = state.column;
	anchorLine = state.anchorLine;
	anchorColumn = state.anchorColumn;
}

bool PagedTextEditor::Private::cursorHasSelection(
	const PagedCursorState& cursor) const {
	return cursor.line != cursor.anchorLine || cursor.column != cursor.anchorColumn;
}

QVector<PagedCursorState> PagedTextEditor::Private::allCursors() const {
	QVector<PagedCursorState> result = extraCursors;
	result.append(primaryState());
	return result;
}

QVector<PagedCursorState> PagedTextEditor::Private::orderedCursors() const {
	QVector<PagedCursorState> result = allCursors();
	std::sort(result.begin(), result.end(),
		[](const PagedCursorState& left, const PagedCursorState& right) {
			if (left.line != right.line) {
				return left.line < right.line;
			}
			return left.column < right.column;
		});
	return result;
}

bool PagedTextEditor::Private::anySelection() const {
	for (const PagedCursorState& cursor : extraCursors) {
		if (cursorHasSelection(cursor)) {
			return true;
		}
	}
	return cursorHasSelection(primaryState());
}

void PagedTextEditor::Private::clearExtraCursors() {
	extraCursors.clear();
}

void PagedTextEditor::Private::normalizedCursor(const PagedCursorState& cursor,
	int& startLine, int& startColumn, int& endLine, int& endColumn) const {
	if (cursor.line < cursor.anchorLine
		|| (cursor.line == cursor.anchorLine && cursor.column < cursor.anchorColumn)) {
		startLine = cursor.line;
		startColumn = cursor.column;
		endLine = cursor.anchorLine;
		endColumn = cursor.anchorColumn;
		return;
	}

	startLine = cursor.anchorLine;
	startColumn = cursor.anchorColumn;
	endLine = cursor.line;
	endColumn = cursor.column;
}

QString PagedTextEditor::Private::selectionText(
	const PagedCursorState& cursor) const {
	if (!cursorHasSelection(cursor)) {
		return QString();
	}

	int startLine = 0;
	int startColumn = 0;
	int endLine = 0;
	int endColumn = 0;
	normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);

	QString result;
	for (int line = startLine; line <= endLine; line++) {
		const QString text = lineAt(line);
		const int from = line == startLine ? startColumn : 0;
		const int to = line == endLine ? endColumn : text.size();
		result += text.mid(from, qMax(0, to - from));
		if (line < endLine) {
			result += QLatin1Char('\n');
		}
	}
	return result;
}

void PagedTextEditor::Private::applyCursorSet(
	const QVector<PagedCursorState>& cursors) {
	if (!ready || cursors.isEmpty()) {
		return;
	}

	const int total = qMax(1, buffer->lineCount());
	const auto sanitize = [this, total](PagedCursorState cursor) {
		cursor.line = qBound(0, cursor.line, total - 1);
		cursor.column = qBound(0, cursor.column, lineAt(cursor.line).size());
		cursor.anchorLine = qBound(0, cursor.anchorLine, total - 1);
		cursor.anchorColumn = qBound(0, cursor.anchorColumn,
			lineAt(cursor.anchorLine).size());
		return cursor;
	};

	// Последний курсор набора — основной; на каждой строке остаётся только
	// один курсор (этого требует и редактирование по строкам).
	const PagedCursorState primary = sanitize(cursors.last());
	QSet<int> usedLines;
	usedLines.insert(primary.line);
	QVector<PagedCursorState> extras;
	for (int i = cursors.size() - 2; i >= 0; i--) {
		PagedCursorState cursor = sanitize(cursors.at(i));
		if (usedLines.contains(cursor.line)) {
			continue;
		}
		usedLines.insert(cursor.line);
		extras.prepend(cursor);
	}

	setPrimaryState(primary);
	extraCursors = extras;
	searchSelectionActive = false;
}

void PagedTextEditor::Private::toggleCursorAt(int line, int column) {
	if (!ready || lines <= 0) {
		return;
	}

	line = qBound(0, line, qMax(0, lines - 1));
	column = qBound(0, column, lineAt(line).size());

	// На строке уже есть курсор — Alt+клик его убирает.
	for (int i = extraCursors.size() - 1; i >= 0; i--) {
		if (extraCursors.at(i).line == line) {
			extraCursors.removeAt(i);
			clearBlockState();
			ensureCursorVisible();
			updateCurrentForCursor();
			q->viewport()->update();
			emit q->cursorPositionChanged(cursorLine, cursorColumn);
			return;
		}
	}

	if (cursorLine == line) {
		// Убираем основной: основным становится последний дополнительный,
		// а если курсоров больше нет — остаётся клик.
		if (extraCursors.isEmpty()) {
			setPrimaryState({ line, column, line, column });
		}
		else {
			setPrimaryState(extraCursors.takeLast());
		}
		clearBlockState();
		ensureCursorVisible();
		updateCurrentForCursor();
		q->viewport()->update();
		emit q->cursorPositionChanged(cursorLine, cursorColumn);
		return;
	}

	// Новый курсор становится основным, прежний уходит в дополнительные.
	extraCursors.append(primaryState());
	setPrimaryState({ line, column, line, column });
	clearBlockState();
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

int PagedTextEditor::Private::lineDeltaAbove(
	const QVector<EditRange>& edits, int index) const {
	// Правки ниже на координаты не влияют; правка, начинающаяся там же,
	// считается «выше», только если стоит раньше по колонке.
	const EditRange& edit = edits.at(index);
	int deltaAbove = 0;
	for (int i = 0; i < edits.size(); i++) {
		if (i == index) {
			continue;
		}
		const EditRange& other = edits.at(i);
		const bool above = other.startLine < edit.startLine
			|| (other.startLine == edit.startLine
				&& other.startColumn < edit.startColumn);
		if (!above) {
			continue;
		}
		deltaAbove += other.text.count(QLatin1Char('\n'))
			- (other.endLine - other.startLine);
	}

	return deltaAbove;
}

void PagedTextEditor::Private::mapCaretAfterEdit(
	const QVector<EditRange>& edits, int index, int& line, int& column) const {
	const EditRange& edit = edits.at(index);
	const int deltaAbove = lineDeltaAbove(edits, index);

	if (edit.text.isEmpty()) {
		line = edit.startLine + deltaAbove;
		column = edit.startColumn;
		return;
	}

	const QStringList parts = edit.text.split(QLatin1Char('\n'));
	line = edit.startLine + deltaAbove + parts.size() - 1;
	column = parts.size() == 1
		? edit.startColumn + edit.text.size()
		: parts.last().size();
}

QVector<PagedCursorState> PagedTextEditor::Private::caretSetForEdits(
	const QVector<EditRange>& edits) const {
	QVector<PagedCursorState> carets;
	carets.reserve(edits.size());
	for (int i = 0; i < edits.size(); i++) {
		int line = 0;
		int column = 0;
		mapCaretAfterEdit(edits, i, line, column);
		carets.append({ line, column, line, column });
	}
	return carets;
}

QVector<PagedCursorState> PagedTextEditor::Private::selectionSetForEdits(
	const QVector<EditRange>& edits,
	const QVector<QPair<int, int>>& selectionStarts) const {
	// Нет начал выделений (правки не про копию) — остаются обычные каретки.
	if (selectionStarts.size() != edits.size()) {
		return caretSetForEdits(edits);
	}

	QVector<PagedCursorState> cursors;
	cursors.reserve(edits.size());
	for (int i = 0; i < edits.size(); i++) {
		int endLine = 0;
		int endColumn = 0;
		mapCaretAfterEdit(edits, i, endLine, endColumn);

		// Начало копии задано в координатах до правки: к нему добавляется
		// сдвиг от правок выше, собственная вставка его уже не сдвигает.
		const int anchorLine = selectionStarts.at(i).first
			+ lineDeltaAbove(edits, i);
		const int anchorColumn = selectionStarts.at(i).second;
		cursors.append({ endLine, endColumn, anchorLine, anchorColumn });
	}

	return cursors;
}

bool PagedTextEditor::Private::applyEdits(const QVector<EditRange>& sourceEdits,
	const QVector<PagedCursorState>& caretsAfter, int mergeKind) {
	if (!canEdit()) {
		return false;
	}

	QVector<EditRange> edits;
	edits.reserve(sourceEdits.size());
	for (const EditRange& edit : sourceEdits) {
		if (edit.startLine == edit.endLine && edit.startColumn == edit.endColumn
			&& edit.text.isEmpty()) {
			continue;
		}
		edits.append(edit);
	}
	if (edits.isEmpty()) {
		return false;
	}

	const int oldLineCount = lines;

	// Курсоры не пересекаются по построению (на строке — один курсор), но
	// нестандартное выделение может дать перекрывающиеся диапазоны. Такие
	// правки объединяются (если это удаления) или отбрасываются, чтобы не
	// удалить один и тот же текст дважды.
	{
		const auto lessPosition = [](int leftLine, int leftColumn,
			int rightLine, int rightColumn) {
			return leftLine < rightLine
				|| (leftLine == rightLine && leftColumn < rightColumn);
		};
		QVector<int> sorted(edits.size());
		for (int i = 0; i < edits.size(); i++) {
			sorted[i] = i;
		}
		std::sort(sorted.begin(), sorted.end(), [&edits](int left, int right) {
			const EditRange& a = edits.at(left);
			const EditRange& b = edits.at(right);
			if (a.startLine != b.startLine) {
				return a.startLine < b.startLine;
			}
			return a.startColumn < b.startColumn;
		});

		QVector<EditRange> accepted;
		for (const int index : sorted) {
			const EditRange& edit = edits.at(index);
			if (accepted.isEmpty()) {
				accepted.append(edit);
				continue;
			}

			EditRange& last = accepted.last();
			if (!lessPosition(edit.startLine, edit.startColumn,
				last.endLine, last.endColumn)) {
				accepted.append(edit);
				continue;
			}

			// Пересечение: удаления можно объединить, вставки — нет.
			if (edit.text.isEmpty() && last.text.isEmpty()) {
				if (lessPosition(last.endLine, last.endColumn,
					edit.endLine, edit.endColumn)) {
					last.endLine = edit.endLine;
					last.endColumn = edit.endColumn;
				}
			}
		}
		edits = accepted;
	}

	// Страницы, которых касаются правки: снимки берутся один раз на страницу.
	QVector<int> pages;
	QSet<int> seenPages;
	for (const EditRange& edit : edits) {
		for (const int page : buffer->pagesForLines(edit.startLine, edit.endLine)) {
			if (seenPages.contains(page)) {
				continue;
			}
			seenPages.insert(page);
			pages.append(page);
		}
	}
	std::sort(pages.begin(), pages.end());

	PagedEditRecord record;
	record.before.reserve(pages.size());
	for (const int page : pages) {
		record.before.append({ page, buffer->pageSnapshot(page) });
	}
	record.cursorBefore = primaryState();
	record.extraCursorsBefore = extraCursors;

	// Правки применяются снизу вверх: координаты верхних от нижних не зависят.
	QVector<int> order(edits.size());
	for (int i = 0; i < edits.size(); i++) {
		order[i] = i;
	}
	std::sort(order.begin(), order.end(), [&edits](int left, int right) {
		const EditRange& a = edits.at(left);
		const EditRange& b = edits.at(right);
		if (a.startLine != b.startLine) {
			return a.startLine > b.startLine;
		}
		return a.startColumn > b.startColumn;
	});
	for (const int index : order) {
		const EditRange& edit = edits.at(index);
		buffer->replace(edit.startLine, edit.startColumn, edit.endLine,
			edit.endColumn, edit.text);
	}

	record.after.reserve(pages.size());
	for (const int page : pages) {
		record.after.append({ page, buffer->pageSnapshot(page) });
	}

	// Набор курсоров: последний — основной.
	applyCursorSet(caretsAfter);
	record.cursorAfter = primaryState();
	record.extraCursorsAfter = extraCursors;
	record.mergeKind = mergeKind;
	record.stamp = QDateTime::currentMSecsSinceEpoch();
	history.push(record, mergeKind != 0 && extraCursors.isEmpty()
		&& caretsAfter.size() == 1);

	bool structureChanged = false;
	int firstChangedLine = edits.first().startLine;
	for (const EditRange& edit : edits) {
		firstChangedLine = qMin(firstChangedLine, edit.startLine);
		if (edit.text.contains(QLatin1Char('\n'))
			|| edit.startLine != edit.endLine) {
			structureChanged = true;
		}
	}
	if (structureChanged) {
		chunks.clear();
	}
	highlighter.invalidateFrom(firstChangedLine);

	if (foldingEnabled) {
		// Запоминаем окрестность правки: следующий скан начнётся с
		// контрольной точки перед ней, а не с начала файла.
		foldEditLine = foldEditLine < 0
			? firstChangedLine : qMin(foldEditLine, firstChangedLine);
		foldLineDelta += buffer->lineCount() - oldLineCount;
	}

	clearBlockState();
	afterEdit();
	return true;
}

bool PagedTextEditor::Private::applyInsertionText(const QString& text,
	int mergeKind) {
	if (!canEdit() || text.isEmpty()) {
		return false;
	}

	if (extraCursors.isEmpty()) {
		int startLine = cursorLine;
		int startColumn = cursorColumn;
		int endLine = cursorLine;
		int endColumn = cursorColumn;
		if (hasSelection()) {
			normalizedSelection(startLine, startColumn, endLine, endColumn);
		}
		return replaceRange(startLine, startColumn, endLine, endColumn,
			text, mergeKind);
	}

	QVector<EditRange> edits;
	for (const PagedCursorState& cursor : allCursors()) {
		int startLine = cursor.line;
		int startColumn = cursor.column;
		int endLine = cursor.line;
		int endColumn = cursor.column;
		if (cursorHasSelection(cursor)) {
			normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
		}
		edits.append({ startLine, startColumn, endLine, endColumn, text });
	}

	return applyEdits(edits, caretSetForEdits(edits), mergeKind);
}

void PagedTextEditor::Private::applyInsertionForCursors(
	const QVector<QString>& texts) {
	const QVector<PagedCursorState> cursors = allCursors();
	if (texts.size() != cursors.size()) {
		return;
	}

	QVector<EditRange> edits;
	edits.reserve(texts.size());
	for (int i = 0; i < cursors.size(); i++) {
		const PagedCursorState& cursor = cursors.at(i);
		int startLine = cursor.line;
		int startColumn = cursor.column;
		int endLine = cursor.line;
		int endColumn = cursor.column;
		if (cursorHasSelection(cursor)) {
			normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
		}
		edits.append({ startLine, startColumn, endLine, endColumn, texts.at(i) });
	}

	applyEdits(edits, caretSetForEdits(edits), 0);
}

bool PagedTextEditor::Private::lineDeleteRange(int line, int& startLine,
	int& startColumn, int& endLine, int& endColumn) const {
	const int lineLength = lineAt(line).size();
	if (line + 1 < lines) {
		startLine = line;
		startColumn = 0;
		endLine = line + 1;
		endColumn = 0;
		return true;
	}

	if (line > 0) {
		startLine = line - 1;
		startColumn = lineAt(line - 1).size();
		endLine = line;
		endColumn = lineLength;
		return true;
	}

	startLine = 0;
	startColumn = 0;
	endLine = 0;
	endColumn = lineLength;
	return lineLength > 0;
}

void PagedTextEditor::Private::cutContent() {
	if (!canEdit()) {
		return;
	}

	// В буфер попадают выделения, а при их отсутствии — строки целиком.
	const QVector<PagedCursorState> ordered = orderedCursors();
	QStringList clipboardParts;
	for (const PagedCursorState& cursor : ordered) {
		clipboardParts.append(cursorHasSelection(cursor)
			? selectionText(cursor) : lineAt(cursor.line));
	}
	QGuiApplication::clipboard()->setText(clipboardParts.join(QLatin1Char('\n')));

	const auto lessOrEqual = [](int leftLine, int leftColumn,
		int rightLine, int rightColumn) {
		return leftLine < rightLine
			|| (leftLine == rightLine && leftColumn <= rightColumn);
	};

	QVector<EditRange> ranges;
	QVector<QPair<int, int>> removalStarts;
	for (const PagedCursorState& cursor : allCursors()) {
		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		if (cursorHasSelection(cursor)) {
			normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
		}
		else if (!lineDeleteRange(cursor.line, startLine, startColumn,
			endLine, endColumn)) {
			continue;
		}

		ranges.append({ startLine, startColumn, endLine, endColumn, QString() });
		removalStarts.append({ startLine, startColumn });
	}
	if (ranges.isEmpty()) {
		return;
	}

	// Пересекающиеся диапазоны (например, вырезание соседних последних
	// строк) объединяются, чтобы не удалить один и тот же текст дважды.
	std::sort(ranges.begin(), ranges.end(), [](const EditRange& left,
		const EditRange& right) {
		if (left.startLine != right.startLine) {
			return left.startLine < right.startLine;
		}
		return left.startColumn < right.startColumn;
	});
	QVector<EditRange> merged;
	for (const EditRange& range : ranges) {
		if (merged.isEmpty()) {
			merged.append(range);
			continue;
		}

		EditRange& last = merged.last();
		if (lessOrEqual(range.startLine, range.startColumn,
			last.endLine, last.endColumn)) {
			if (!lessOrEqual(range.endLine, range.endColumn,
				last.endLine, last.endColumn)) {
				last.endLine = range.endLine;
				last.endColumn = range.endColumn;
			}
			continue;
		}
		merged.append(range);
	}

	// Каретка каждого курсора встаёт в начало его удаления (с поправкой на
	// удалённые выше строки).
	applyEdits(merged, caretsAtRemovalStarts(merged, removalStarts), 0);
}

QVector<PagedCursorState> PagedTextEditor::Private::caretsAtRemovalStarts(
	const QVector<EditRange>& merged,
	const QVector<QPair<int, int>>& starts) const {
	const auto lessOrEqual = [](int leftLine, int leftColumn, int rightLine,
		int rightColumn) {
		return leftLine < rightLine
			|| (leftLine == rightLine && leftColumn <= rightColumn);
	};

	QVector<PagedCursorState> carets;
	carets.reserve(starts.size());
	for (const auto& start : starts) {
		int removedLines = 0;
		int line = start.first;
		int column = start.second;
		bool inside = false;
		for (const EditRange& range : merged) {
			if (lessOrEqual(line, column, range.startLine, range.startColumn)) {
				break;
			}
			if (lessOrEqual(line, column, range.endLine, range.endColumn)) {
				line = range.startLine - removedLines;
				column = range.startColumn;
				inside = true;
				break;
			}
			removedLines += range.endLine - range.startLine;
		}
		if (!inside) {
			line -= removedLines;
		}
		carets.append({ line, column, line, column });
	}

	return carets;
}

QVector<int> PagedTextEditor::Private::cursorLines() const {
	QVector<int> result;
	if (lines <= 0) {
		return result;
	}

	const int total = qMax(1, lines);
	for (const PagedCursorState& cursor : allCursors()) {
		int first = qBound(0, qMin(cursor.line, cursor.anchorLine), total - 1);
		int last = qBound(0, qMax(cursor.line, cursor.anchorLine), total - 1);
		if (last < first) {
			last = first;
		}

		for (int line = first; line <= last; line++) {
			if (!result.contains(line)) {
				result.append(line);
			}
		}
	}

	std::sort(result.begin(), result.end());
	return result;
}

QVector<QPair<int, int>> PagedTextEditor::Private::cursorLineRuns() const {
	QVector<QPair<int, int>> runs;
	const QVector<int> lines = cursorLines();
	for (int i = 0; i < lines.size(); i++) {
		if (!runs.isEmpty() && lines.at(i) == runs.last().second + 1) {
			runs.last().second = lines.at(i);
			continue;
		}
		runs.append({ lines.at(i), lines.at(i) });
	}

	return runs;
}

bool PagedTextEditor::Private::fullySelectedLines(
	const PagedCursorState& cursor, int& firstLine, int& lastLine) const {
	firstLine = -1;
	lastLine = -1;
	if (!cursorHasSelection(cursor)) {
		return false;
	}

	int startLine = 0;
	int startColumn = 0;
	int endLine = 0;
	int endColumn = 0;
	normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);

	bool found = false;
	for (int line = startLine; line <= endLine; line++) {
		const int length = lineAt(line).size();
		const int from = line == startLine ? startColumn : 0;
		const int to = line == endLine ? endColumn : length;
		if (from == 0 && to >= length) {
			if (!found) {
				firstLine = line;
				found = true;
			}
			lastLine = line;
			continue;
		}

		if (found) {
			// Полные строки закрыты подряд от начала выделения: дальше разрыв.
			break;
		}
	}

	return found;
}

bool PagedTextEditor::Private::hasLineWiseSelection() const {
	for (const PagedCursorState& cursor : allCursors()) {
		int firstLine = 0;
		int lastLine = 0;
		if (fullySelectedLines(cursor, firstLine, lastLine)) {
			return true;
		}
	}

	return false;
}

void PagedTextEditor::Private::indentLines(bool unindent) {
	if (!canEdit()) {
		return;
	}

	const QVector<int> affected = cursorLines();
	if (affected.isEmpty()) {
		return;
	}

	// Отступ добавляется в начало каждой строки под курсорами. При деинденте
	// снимается уже стоящий '\t' либо ровно tabWidth пробелов в начале строки:
	// табы и пробелы дальше по строке не трогаются.
	QVector<EditRange> edits;
	QHash<int, int> shifts;
	edits.reserve(affected.size());
	for (const int line : affected) {
		if (unindent) {
			int removed = 0;
			const QString text = lineAt(line);
			if (text.startsWith(QLatin1Char('\t'))) {
				removed = 1;
			}
			else {
				// Пробельный отступ: убираем ширину табуляции, если в начале
				// строки не меньше стольких пробелов.
				const int width = qMax(1, tabWidth);
				int spaces = 0;
				while (spaces < text.size() && spaces < width
					&& text.at(spaces) == QLatin1Char(' ')) {
					spaces++;
				}
				if (spaces < width) {
					continue;
				}
				removed = width;
			}

			edits.append({ line, 0, line, removed, QString() });
			shifts.insert(line, -removed);
			continue;
		}

		edits.append({ line, 0, line, 0, QStringLiteral("\t") });
		shifts.insert(line, 1);
	}
	if (edits.isEmpty()) {
		return;
	}

	// Выделение сдвигается вместе со своими символами. При деинденте позиции
	// уходят влево на число удалённых символов строки, при инденте — вправо на
	// символ; начало выделения на нулевой колонке остаётся на месте
	// (добавленный '\t' входит в выделение).
	const auto shifted = [this, &shifts](PagedCursorState cursor) {
		const bool selected = cursorHasSelection(cursor);
		const auto adjust = [&shifts, selected](int line, int column) {
			const auto it = shifts.constFind(line);
			if (it == shifts.constEnd()) {
				return column;
			}

			const int shift = *it;
			if (shift < 0) {
				return qMax(0, column + shift);
			}
			if (column == 0 && selected) {
				return 0;
			}
			return column + shift;
		};

		cursor.column = adjust(cursor.line, cursor.column);
		cursor.anchorColumn = adjust(cursor.anchorLine, cursor.anchorColumn);
		return cursor;
	};

	QVector<PagedCursorState> carets;
	carets.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		carets.append(shifted(cursor));
	}
	carets.append(shifted(primaryState()));

	applyEdits(edits, carets, 0);
	ensureCursorVisible();
}

void PagedTextEditor::Private::moveLinesBy(int delta) {
	if (!canEdit() || delta == 0) {
		return;
	}

	const QVector<QPair<int, int>> runs = cursorLineRuns();
	if (runs.isEmpty()) {
		return;
	}

	// Каждый непрерывный блок строк переставляется с соседней строкой:
	// замена диапазона сдвигает блок целиком, а строки внутри него не
	// меняются — поэтому выделение остаётся на тех же символах.
	QVector<EditRange> edits;
	QVector<QPair<int, int>> movedRuns;
	for (const auto& run : runs) {
		const int first = run.first;
		const int last = run.second;
		QStringList block;
		for (int line = first; line <= last; line++) {
			block.append(lineAt(line));
		}

		if (delta < 0) {
			if (first <= 0) {
				continue;
			}
			const QString joined = block.join(QLatin1Char('\n'))
				+ QLatin1Char('\n') + lineAt(first - 1);
			edits.append({ first - 1, 0, last,
				static_cast<int>(lineAt(last).size()), joined });
		}
		else {
			if (last + 1 >= lines) {
				continue;
			}
			const QString joined = lineAt(last + 1) + QLatin1Char('\n')
				+ block.join(QLatin1Char('\n'));
			edits.append({ first, 0, last + 1,
				static_cast<int>(lineAt(last + 1).size()), joined });
		}

		movedRuns.append({ first, last });
	}
	if (edits.isEmpty()) {
		return;
	}

	const auto shifted = [delta, &movedRuns](PagedCursorState cursor) {
		const auto adjust = [delta, &movedRuns](int line) {
			for (const auto& run : movedRuns) {
				if (line >= run.first && line <= run.second) {
					return line + delta;
				}
			}
			return line;
		};

		cursor.line = adjust(cursor.line);
		cursor.anchorLine = adjust(cursor.anchorLine);
		return cursor;
	};

	QVector<PagedCursorState> carets;
	carets.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		carets.append(shifted(cursor));
	}
	carets.append(shifted(primaryState()));

	applyEdits(edits, carets, 0);
	clearBlockState();
	ensureCursorVisible();
}

void PagedTextEditor::Private::deleteLines() {
	if (!canEdit() || lines <= 0) {
		return;
	}

	// Строки курсора (или строки его выделения) удаляются целиком: вместе
	// с завершающим переводом строки, а у последней строки — с предыдущим.
	const auto lessOrEqual = [](int leftLine, int leftColumn, int rightLine,
		int rightColumn) {
		return leftLine < rightLine
			|| (leftLine == rightLine && leftColumn <= rightColumn);
	};

	QVector<EditRange> ranges;
	QVector<QPair<int, int>> removalStarts;
	for (const PagedCursorState& cursor : allCursors()) {
		const int first = qBound(0, qMin(cursor.line, cursor.anchorLine), lines - 1);
		const int last = qBound(0, qMax(cursor.line, cursor.anchorLine), lines - 1);

		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		if (last + 1 < lines) {
			startLine = first;
			startColumn = 0;
			endLine = last + 1;
			endColumn = 0;
		}
		else if (first > 0) {
			startLine = first - 1;
			startColumn = lineAt(first - 1).size();
			endLine = last;
			endColumn = lineAt(last).size();
		}
		else {
			startLine = 0;
			startColumn = 0;
			endLine = last;
			endColumn = lineAt(last).size();
		}

		if (startLine == endLine && startColumn == endColumn) {
			continue;
		}
		ranges.append({ startLine, startColumn, endLine, endColumn, QString() });
		removalStarts.append({ startLine, startColumn });
	}
	if (ranges.isEmpty()) {
		return;
	}

	std::sort(ranges.begin(), ranges.end(), [](const EditRange& left,
		const EditRange& right) {
		if (left.startLine != right.startLine) {
			return left.startLine < right.startLine;
		}
		return left.startColumn < right.startColumn;
	});
	QVector<EditRange> merged;
	for (const EditRange& range : ranges) {
		if (merged.isEmpty()) {
			merged.append(range);
			continue;
		}

		EditRange& last = merged.last();
		if (lessOrEqual(range.startLine, range.startColumn,
			last.endLine, last.endColumn)) {
			if (!lessOrEqual(range.endLine, range.endColumn,
				last.endLine, last.endColumn)) {
				last.endLine = range.endLine;
				last.endColumn = range.endColumn;
			}
			continue;
		}
		merged.append(range);
	}

	applyEdits(merged, caretsAtRemovalStarts(merged, removalStarts), 0);
	ensureCursorVisible();
}

void PagedTextEditor::Private::duplicateSelection() {
	if (!canEdit()) {
		return;
	}

	const QVector<PagedCursorState> cursors = allCursors();

	// Один курсор, выделены целые строки: копия блока строк ниже выделения.
	if (cursors.size() == 1) {
		int firstLine = 0;
		int lastLine = 0;
		if (fullySelectedLines(cursors.first(), firstLine, lastLine)) {
			QStringList block;
			block.reserve(lastLine - firstLine + 1);
			for (int line = firstLine; line <= lastLine; line++) {
				block.append(lineAt(line));
			}

			const int lastLength = static_cast<int>(lineAt(lastLine).size());
			QVector<EditRange> edits{ { lastLine, lastLength, lastLine, lastLength,
				QStringLiteral("\n") + block.join(QLatin1Char('\n')) } };
			// Выделяется сама копия: с начала следующей строки, без
			// разделительного перевода строки.
			const QVector<QPair<int, int>> starts{ { lastLine + 1, 0 } };
			applyEdits(edits, selectionSetForEdits(edits, starts), 0);
			ensureCursorVisible();
			return;
		}
	}

	// Иначе — копия выделения справа от него для каждого курсора. Курсор
	// без выделения дублирует строку ниже: копировать нечего.
	QVector<EditRange> edits;
	QVector<QPair<int, int>> selectionStarts;
	edits.reserve(cursors.size());
	selectionStarts.reserve(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		if (!cursorHasSelection(cursor)) {
			const QString line = lineAt(cursor.line);
			const int lastColumn = static_cast<int>(line.size());
			edits.append({ cursor.line, lastColumn, cursor.line, lastColumn,
				QStringLiteral("\n") + line });
			selectionStarts.append({ cursor.line + 1, 0 });
			continue;
		}

		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
		edits.append({ endLine, endColumn, endLine, endColumn, selectionText(cursor) });
		selectionStarts.append({ endLine, endColumn });
	}
	if (edits.isEmpty()) {
		return;
	}

	// После вставки выделена вся копия: следующее нажатие Ctrl+D дублирует
	// уже её, а ввод заменяет копию, а не исходный текст.
	applyEdits(edits, selectionSetForEdits(edits, selectionStarts), 0);
	ensureCursorVisible();
}

void PagedTextEditor::Private::pasteAtCursors(const QString& text) {
	if (!canEdit() || text.isEmpty()) {
		return;
	}

	if (extraCursors.isEmpty()) {
		q->insertText(text);
		return;
	}

	QString normalized = text;
	normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
	const QStringList lines = normalized.split(QLatin1Char('\n'));

	// Строки буфера распределяются по курсорам в текстовом порядке: если
	// строк меньше, лишние курсоры получают строки по кругу; если больше —
	// лишние строки не вставляются.
	const QVector<PagedCursorState> ordered = orderedCursors();
	QHash<int, int> rankByLine;
	for (int i = 0; i < ordered.size(); i++) {
		rankByLine.insert(ordered.at(i).line, i);
	}

	QVector<QString> texts;
	const QVector<PagedCursorState> cursors = allCursors();
	texts.reserve(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		const int rank = rankByLine.value(cursor.line, 0);
		texts.append(rank < lines.size()
			? lines.at(rank) : lines.at(rank % lines.size()));
	}

	applyInsertionForCursors(texts);
}

void PagedTextEditor::Private::moveAllCursorsByLine(int delta, bool keepAnchor,
	bool pageStep) {
	if (!ready) {
		return;
	}

	clearBlockState();
	const int step = pageStep
		? qMax(1, q->viewport()->height() / qMax(1, lineHeight()) - 1) : 1;
	const auto moveOne = [this, delta, step, keepAnchor](
		const PagedCursorState& cursor) {
		PagedCursorState result = cursor;
		const int newLine = qBound(0, cursor.line + delta * step,
			qMax(0, lines - 1));
		const int newColumn = qMin(cursor.column, lineAt(newLine).size());
		result.line = newLine;
		result.column = newColumn;
		if (!keepAnchor) {
			result.anchorLine = newLine;
			result.anchorColumn = newColumn;
		}
		else if (!cursorHasSelection(cursor)) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<PagedCursorState> cursors;
	cursors.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		cursors.append(moveOne(cursor));
	}
	cursors.append(moveOne(primaryState()));

	applyCursorSet(cursors);
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::moveAllCursorsByColumn(int delta,
	bool keepAnchor) {
	if (!ready) {
		return;
	}

	clearBlockState();
	const auto moveOne = [this, delta, keepAnchor](
		const PagedCursorState& cursor) {
		PagedCursorState result = cursor;
		if (delta > 0) {
			if (cursor.column < lineAt(cursor.line).size()) {
				result.column = cursor.column + 1;
			}
			else if (cursor.line + 1 < lines) {
				result.line = cursor.line + 1;
				result.column = 0;
			}
		}
		else if (cursor.column > 0) {
			result.column = cursor.column - 1;
		}
		else if (cursor.line > 0) {
			result.line = cursor.line - 1;
			result.column = lineAt(result.line).size();
		}

		if (!keepAnchor) {
			result.anchorLine = result.line;
			result.anchorColumn = result.column;
		}
		else if (!cursorHasSelection(cursor)) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<PagedCursorState> cursors;
	cursors.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		cursors.append(moveOne(cursor));
	}
	cursors.append(moveOne(primaryState()));

	applyCursorSet(cursors);
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::moveAllCursorsToColumn(bool toEnd,
	bool keepAnchor) {
	if (!ready) {
		return;
	}

	clearBlockState();
	const auto moveOne = [this, toEnd, keepAnchor](
		const PagedCursorState& cursor) {
		PagedCursorState result = cursor;
		result.column = toEnd ? lineAt(cursor.line).size() : 0;
		if (!keepAnchor) {
			result.anchorLine = result.line;
			result.anchorColumn = result.column;
		}
		else if (!cursorHasSelection(cursor)) {
			result.anchorLine = cursor.line;
			result.anchorColumn = cursor.column;
		}
		return result;
	};

	QVector<PagedCursorState> cursors;
	cursors.reserve(extraCursors.size() + 1);
	for (const PagedCursorState& cursor : extraCursors) {
		cursors.append(moveOne(cursor));
	}
	cursors.append(moveOne(primaryState()));

	applyCursorSet(cursors);
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::beginBlockSelection(int line, int column) {
	if (!ready || lines <= 0) {
		return;
	}

	// Начало области — верхний курсор (если курсоров несколько).
	const QVector<PagedCursorState> ordered = orderedCursors();
	const PagedCursorState anchor = ordered.isEmpty()
		? primaryState() : ordered.first();
	blockAnchorLine = anchor.line;
	blockAnchorColumn = anchor.column;
	blockActive = true;
	blockSelecting = true;
	blockActiveLine = anchor.line;
	blockActiveColumn = anchor.column;
	updateBlockSelection(line, column);
}

void PagedTextEditor::Private::updateBlockSelection(int line, int column) {
	if (!ready || !blockActive || lines <= 0) {
		return;
	}

	line = qBound(0, line, qMax(0, lines - 1));
	// Колонка активной точки хранится как целевая: у вертикальной линии
	// строка может быть короче, и курсоры на неё просто не ставятся.
	blockActiveLine = line;
	blockActiveColumn = column;

	const int firstLine = qMin(blockAnchorLine, line);
	const int lastLine = qMax(blockAnchorLine, line);
	const int minColumn = qMin(blockAnchorColumn, column);
	const int maxColumn = qMax(blockAnchorColumn, column);
	// Область нулевой ширины — вертикальная линия: курсоры ставятся на всех
	// строках, которые до этой колонки дотягиваются, даже без выделения.
	const bool verticalLine = blockAnchorColumn == column;

	QVector<PagedCursorState> cursors;
	cursors.reserve(lastLine - firstLine + 1);
	int activeCursorIndex = -1;
	for (int current = firstLine; current <= lastLine; current++) {
		const int lineLength = lineAt(current).size();
		if (verticalLine) {
			// Строка короче линии — в неё курсор не попадает.
			if (lineLength < column) {
				continue;
			}
			if (current == line) {
				activeCursorIndex = cursors.size();
			}
			cursors.append({ current, column, current, column });
			continue;
		}

		const int from = qMin(minColumn, lineLength);
		const int to = qMin(maxColumn, lineLength);
		if (from >= to) {
			// Строка короче выделенной области: курсор на неё не ставится.
			continue;
		}

		if (current == line) {
			activeCursorIndex = cursors.size();
			cursors.append({ current, qBound(0, column, lineLength),
				current, qBound(0, blockAnchorColumn, lineLength) });
			continue;
		}
		cursors.append({ current, to, current, from });
	}

	if (cursors.isEmpty()) {
		// Область не попала ни на одну строку: оставляем один курсор там,
		// где была активная точка (без выделения).
		const int lineLength = lineAt(line).size();
		cursors.append({ line, qBound(0, column, lineLength),
			line, qBound(0, column, lineLength) });
	}
	else if (activeCursorIndex >= 0
		&& activeCursorIndex != cursors.size() - 1) {
		// Активная строка — основной курсор, поэтому ставим её в конец набора.
		cursors.append(cursors.takeAt(activeCursorIndex));
	}

	applyCursorSet(cursors);
	ensureCursorVisible();
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::selectionLineBounds(int& top, int& bottom) const {
	const int total = qMax(1, lines);
	top = total - 1;
	bottom = 0;
	// Границы считаются по выделению каждого курсора целиком (якорь и
	// каретка), а не только по строке каретки.
	for (const PagedCursorState& cursor : allCursors()) {
		const int first = qBound(0, qMin(cursor.line, cursor.anchorLine), total - 1);
		const int last = qBound(0, qMax(cursor.line, cursor.anchorLine), total - 1);
		top = qMin(top, first);
		bottom = qMax(bottom, last);
	}

	if (top > bottom) {
		top = 0;
		bottom = 0;
	}
}

void PagedTextEditor::Private::beginGutterSelection(int line, bool extend,
	bool addCursor) {
	if (!ready || lines <= 0) {
		return;
	}

	line = qBound(0, line, lines - 1);
	selecting = false;
	clearBlockState();
	searchSelectionActive = false;
	gutterSelecting = true;
	gutterCursors.clear();

	if (extend) {
		// Shift: граница, до которой не дотянулись, остаётся на месте.
		// Щелчок ниже верхней строки выделения не меняет её — двигается
		// только низ; щелчок выше верхней строки делает верхней строку
		// щелчка, а низ остаётся прежним, пока не щёлкнут ниже него.
		int top = 0;
		int bottom = 0;
		selectionLineBounds(top, bottom);
		gutterAnchorLine = line >= top ? top : bottom;
		clearExtraCursors();
	}
	else if (addCursor) {
		// Ctrl: строка добавляется к остальному выделению. Курсоры на других
		// строках остаются, а строка под мышью получает свой курсор с
		// выделением целиком.
		gutterAnchorLine = line;
		for (const PagedCursorState& cursor : allCursors()) {
			if (cursor.line != line) {
				gutterCursors.append(cursor);
			}
		}
	}
	else {
		gutterAnchorLine = line;
		clearExtraCursors();
	}

	applyGutterCursor(line);
}

void PagedTextEditor::Private::applyGutterCursor(int line) {
	if (!ready || lines <= 0) {
		return;
	}

	line = qBound(0, line, lines - 1);
	const int anchorLine = qBound(0, gutterAnchorLine, lines - 1);

	// Активный курсор закрывает строки целиком: якорь стоит в начале своей
	// строки при движении вниз и в её конце при движении вверх, поэтому в
	// выделение входят все строки между закреплённой границей и мышью.
	PagedCursorState cursor;
	if (line >= anchorLine) {
		cursor = { line, static_cast<int>(lineAt(line).size()), anchorLine, 0 };
	}
	else {
		cursor = { line, 0, anchorLine,
			static_cast<int>(lineAt(anchorLine).size()) };
	}

	QVector<PagedCursorState> cursors = gutterCursors;
	cursors.append(cursor);
	applyCursorSet(cursors);
	// Без автопрокрутки вид остаётся на месте: встроенный редактор не
	// должен уезжать под рукой, пока выделение ведёт владелец.
	if (selectionAutoScrollEnabled) {
		ensureCursorVisible();
	}
	updateCurrentForCursor();
	q->viewport()->update();
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
}

void PagedTextEditor::Private::updateGutterSelection(int line) {
	if (!gutterSelecting) {
		return;
	}

	applyGutterCursor(line);
}

void PagedTextEditor::Private::clearBlockState() {
	blockActive = false;
	blockSelecting = false;
}

bool PagedTextEditor::Private::handleBlockKey(int key, int pageStep) {
	if (!ready || lines <= 0) {
		return false;
	}

	int line = blockActiveLine;
	int column = blockActiveColumn;
	bool started = blockActive;
	if (!started) {
		// Начало области — текущий (верхний) курсор, активная точка — он же.
		const QVector<PagedCursorState> ordered = orderedCursors();
		const PagedCursorState anchor = ordered.isEmpty()
			? primaryState() : ordered.first();
		blockAnchorLine = anchor.line;
		blockAnchorColumn = anchor.column;
		line = anchor.line;
		column = anchor.column;
	}

	switch (key) {
	case Qt::Key_Up:
		line--;
		break;
	case Qt::Key_Down:
		line++;
		break;
	case Qt::Key_Left:
		if (column > 0) {
			column--;
		}
		else if (line > 0) {
			line--;
			column = lineAt(line).size();
		}
		break;
	case Qt::Key_Right:
		if (column < lineAt(line).size()) {
			column++;
		}
		else if (line + 1 < lines) {
			line++;
			column = 0;
		}
		break;
	case Qt::Key_Home:
		column = 0;
		break;
	case Qt::Key_End:
		column = lineAt(line).size();
		break;
	case Qt::Key_PageUp:
		line -= pageStep;
		break;
	case Qt::Key_PageDown:
		line += pageStep;
		break;
	default:
		return false;
	}

	line = qBound(0, line, qMax(0, lines - 1));
	// По вертикали колонка — целевая колонка линии выделения: строка может
	// быть короче, и обрезать колонку нельзя, иначе вертикальная линия
	// превращается в прямоугольник. Горизонтальные клавиши двигают колонку
	// по текущей строке и ограничиваются её длиной.
	const bool horizontal = key == Qt::Key_Left || key == Qt::Key_Right
		|| key == Qt::Key_Home || key == Qt::Key_End;
	if (horizontal) {
		column = qBound(0, column, lineAt(line).size());
	}
	blockActive = true;
	blockActiveLine = line;
	blockActiveColumn = column;
	updateBlockSelection(line, column);
	return true;
}

void PagedTextEditor::Private::paintCursors(PagedTextPaintModel& model) const {
	const auto addCursor = [this, &model](const PagedCursorState& cursor) {
		model.carets.append({ cursor.line, cursor.column });
		int startLine = 0;
		int startColumn = 0;
		int endLine = 0;
		int endColumn = 0;
		normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
		if (startLine != endLine || startColumn != endColumn) {
			model.selections.append({ startLine, startColumn, endLine, endColumn });
		}
	};

	for (const PagedCursorState& cursor : extraCursors) {
		addCursor(cursor);
	}
	addCursor(primaryState());
}

void PagedTextEditor::Private::syncModel() {
	const int newLines = buffer->lineCount();
	const bool lineCountChanged = newLines != lines;
	lines = newLines;
	maxLineLength = buffer->maxLineLength();
	highlighter.setLineCount(lines);
	if (lineCountChanged) {
		chunks.clear();
	}

	updateScrollBars();
	q->viewport()->update();
	if (lineCountChanged) {
		emit q->lineCountChanged(lines);
	}

	const bool newModified = q->isModified();
	if (newModified != modified) {
		modified = newModified;
		emit q->modifiedChanged(modified);
	}

	const bool newUndo = history.canUndo();
	if (newUndo != undoAvailable) {
		undoAvailable = newUndo;
		emit q->undoAvailableChanged(newUndo);
	}

	const bool newRedo = history.canRedo();
	if (newRedo != redoAvailable) {
		redoAvailable = newRedo;
		emit q->redoAvailableChanged(newRedo);
	}

	syncSpillState();
}

void PagedTextEditor::Private::afterEdit() {
	// Первая же правка после программной загрузки — уже изменение документа.
	contentSaved = false;
	// Общий буфер узнаёт о правке до пересчёта состояния: у буфера без
	// файла именно его ревизия задаёт признак «есть несохранённые изменения».
	notifySourceChanged();
	syncModel();
	ensureCursorVisible();
	// Диапазоны блоков могли сдвинуться: до фонового пересчёта не показываем
	// кнопки и не скрываем строки по устаревшим диапазонам.
	if (foldingEnabled && !foldBlocks.isEmpty()) {
		foldBlocks.clear();
		foldedStarts.clear();
		updateScrollBars();
	}
	emit q->cursorPositionChanged(cursorLine, cursorColumn);
	emit q->contentChanged();
	scheduleSearchRefresh();
	scheduleFoldScan();
}

void PagedTextEditor::Private::applyHistoryState(const PagedCursorState& cursor,
	const QVector<PagedCursorState>& extras) {
	// После отмены/повтора проще пересчитать блоки целиком: правка истории
	// может менять несколько разнесённых участков.
	foldEditLine = -1;
	foldLineDelta = 0;
	// Отмена и повтор — это правки пользователя, а не программная загрузка.
	contentSaved = false;
	// Ревизия общего буфера должна стать текущей до пересчёта состояния.
	notifySourceChanged();
	const int previousLines = lines;
	lines = buffer->lineCount();
	maxLineLength = buffer->maxLineLength();
	chunks.clear();
	highlighter.setLineCount(lines);
	highlighter.invalidateAll();

	QVector<PagedCursorState> cursors = extras;
	cursors.append(cursor);
	applyCursorSet(cursors);
	clearBlockState();

	updateScrollBars();
	ensureCursorVisible();
	q->viewport()->update();

	if (lines != previousLines) {
		emit q->lineCountChanged(lines);
	}

	const bool newModified = q->isModified();
	if (newModified != modified) {
		modified = newModified;
		emit q->modifiedChanged(modified);
	}

	const bool newUndo = history.canUndo();
	if (newUndo != undoAvailable) {
		undoAvailable = newUndo;
		emit q->undoAvailableChanged(newUndo);
	}

	const bool newRedo = history.canRedo();
	if (newRedo != redoAvailable) {
		redoAvailable = newRedo;
		emit q->redoAvailableChanged(newRedo);
	}

	emit q->cursorPositionChanged(cursorLine, cursorColumn);
	emit q->contentChanged();
	syncSpillState();
	scheduleSearchRefresh();
	if (foldingEnabled && !foldBlocks.isEmpty()) {
		foldBlocks.clear();
		foldedStarts.clear();
		updateScrollBars();
	}
	scheduleFoldScan();
}

bool PagedTextEditor::Private::replaceRange(int startLine, int startColumn,
	int endLine, int endColumn, const QString& text, int mergeKind) {
	if (!canEdit()) {
		return false;
	}

	if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
		std::swap(startLine, endLine);
		std::swap(startColumn, endColumn);
	}

	const QVector<int> pages = buffer->pagesForLines(startLine, endLine);
	if (pages.isEmpty()) {
		return false;
	}

	PagedEditRecord record;
	record.before.reserve(pages.size());
	for (const int page : pages) {
		record.before.append({ page, buffer->pageSnapshot(page) });
	}
	record.cursorBefore = { cursorLine, cursorColumn, anchorLine, anchorColumn };

	if (!buffer->replace(startLine, startColumn, endLine, endColumn, text)) {
		return false;
	}
	highlighter.invalidateFrom(startLine);

	record.after.reserve(pages.size());
	for (const int page : pages) {
		record.after.append({ page, buffer->pageSnapshot(page) });
	}

	// Курсор встаёт сразу за вставленным текстом.
	const QStringList inserted = text.isEmpty()
		? QStringList{ QString() } : text.split(QLatin1Char('\n'));
	const int parts = inserted.size();
	cursorLine = qBound(0, startLine + parts - 1, qMax(0, buffer->lineCount() - 1));
	const int newColumn = parts == 1
		? startColumn + inserted.first().size() : inserted.last().size();
	cursorColumn = qBound(0, newColumn, buffer->lineAt(cursorLine).size());
	anchorLine = cursorLine;
	anchorColumn = cursorColumn;
	searchSelectionActive = false;

	record.cursorAfter = { cursorLine, cursorColumn, anchorLine, anchorColumn };
	record.mergeKind = mergeKind;
	record.stamp = QDateTime::currentMSecsSinceEpoch();

	// Склейка нужна только для набора текста и посимвольного удаления.
	history.push(record, mergeKind != 0);

	if (text.contains(QLatin1Char('\n')) || startLine != endLine) {
		chunks.clear();
	}

	afterEdit();
	return true;
}

void PagedTextEditor::Private::backspace() {
	if (!canEdit()) {
		return;
	}

	if (!extraCursors.isEmpty()) {
		if (hasSelection()) {
			q->deleteSelection();
			return;
		}

		QVector<EditRange> edits;
		for (const PagedCursorState& cursor : allCursors()) {
			if (cursor.column > 0) {
				edits.append({ cursor.line, cursor.column - 1, cursor.line,
					cursor.column, QString() });
			}
			else if (cursor.line > 0) {
				edits.append({ cursor.line - 1,
					static_cast<int>(lineAt(cursor.line - 1).size()),
					cursor.line, 0, QString() });
			}
		}
		if (!edits.isEmpty()) {
			applyEdits(edits, caretSetForEdits(edits), kMergeBackspace);
		}
		return;
	}

	if (hasSelection()) {
		q->deleteSelection();
		return;
	}

	if (cursorColumn > 0) {
		replaceRange(cursorLine, cursorColumn - 1, cursorLine, cursorColumn,
			QString(), kMergeBackspace);
		return;
	}

	if (cursorLine > 0) {
		const int previousLength = lineAt(cursorLine - 1).size();
		replaceRange(cursorLine - 1, previousLength, cursorLine, 0,
			QString(), kMergeBackspace);
	}
}

void PagedTextEditor::Private::deleteForward() {
	if (!canEdit()) {
		return;
	}

	if (!extraCursors.isEmpty()) {
		if (hasSelection()) {
			q->deleteSelection();
			return;
		}

		QVector<EditRange> edits;
		for (const PagedCursorState& cursor : allCursors()) {
			const int lineLength = lineAt(cursor.line).size();
			if (cursor.column < lineLength) {
				edits.append({ cursor.line, cursor.column, cursor.line,
					cursor.column + 1, QString() });
			}
			else if (cursor.line + 1 < lines) {
				edits.append({ cursor.line, cursor.column, cursor.line + 1,
					0, QString() });
			}
		}
		if (!edits.isEmpty()) {
			applyEdits(edits, caretSetForEdits(edits), kMergeDelete);
		}
		return;
	}

	if (hasSelection()) {
		q->deleteSelection();
		return;
	}

	const int lineLength = lineAt(cursorLine).size();
	if (cursorColumn < lineLength) {
		replaceRange(cursorLine, cursorColumn, cursorLine, cursorColumn + 1,
			QString(), kMergeDelete);
		return;
	}

	if (cursorLine + 1 < lines) {
		replaceRange(cursorLine, cursorColumn, cursorLine + 1, 0,
			QString(), kMergeDelete);
	}
}

void PagedTextEditor::Private::scheduleSearchRefresh() {
	if (searchText.isEmpty() || !searchRefreshTimer) {
		return;
	}
	searchRefreshTimer->start();
}

QVector<PagedFoldRange> PagedTextEditor::Private::activeFoldRanges() const {
	QVector<PagedFoldRange> ranges;
	for (const PagedFoldRange& block : foldBlocks) {
		if (foldedStarts.contains(block.startLine)) {
			ranges.append(block);
		}
	}
	// Свёрнутые вложенные блоки не должны учитываться дважды: внешний
	// диапазон уже скрывает внутренние строки.
	return collapseNestedRanges(std::move(ranges));
}

int PagedTextEditor::Private::displayLineCount() const {
	int hidden = 0;
	for (const PagedFoldRange& range : activeFoldRanges()) {
		hidden += range.endLine - range.startLine;
	}
	return qMax(1, lines - hidden);
}

int PagedTextEditor::Private::hiddenLinesBefore(int line) const {
	int hidden = 0;
	for (const PagedFoldRange& range : activeFoldRanges()) {
		if (line <= range.startLine + 1) {
			break;
		}
		hidden += qMin(line - 1, range.endLine) - range.startLine;
	}
	return hidden;
}

int PagedTextEditor::Private::logicalForDisplay(int display) const {
	const int bounded = qBound(0, display, qMax(0, displayLineCount() - 1));
	int logical = bounded;
	int removed = 0;
	for (const PagedFoldRange& range : activeFoldRanges()) {
		const int displayStart = range.startLine - removed;
		if (bounded <= displayStart) {
			break;
		}
		const int hidden = range.endLine - range.startLine;
		logical += hidden;
		removed += hidden;
	}
	return qBound(0, logical, qMax(0, lines - 1));
}

int PagedTextEditor::Private::displayForLogical(int line) const {
	const int bounded = qBound(0, line, qMax(0, lines - 1));
	int removed = 0;
	for (const PagedFoldRange& range : activeFoldRanges()) {
		if (bounded <= range.startLine) {
			break;
		}
		// Строка внутри свёрнутого блока показывается на его первой строке.
		if (bounded <= range.endLine) {
			return range.startLine - removed;
		}
		removed += range.endLine - range.startLine;
	}
	return qMax(0, bounded - removed);
}

int PagedTextEditor::Private::nextVisibleLine(int line) const {
	for (const PagedFoldRange& range : activeFoldRanges()) {
		if (line >= range.startLine && line < range.endLine) {
			return range.endLine + 1;
		}
	}
	return line + 1;
}

bool PagedTextEditor::Private::isHidden(int line) const {
	for (const PagedFoldRange& range : activeFoldRanges()) {
		if (line > range.startLine && line <= range.endLine) {
			return true;
		}
	}
	return false;
}

bool PagedTextEditor::Private::foldRangeAtStart(int line,
	PagedFoldRange& range) const {
	for (const PagedFoldRange& block : foldBlocks) {
		if (block.startLine == line) {
			range = block;
			return true;
		}
	}
	return false;
}

int PagedTextEditor::Private::foldGutterWidth() const {
	return kFoldGutterWidth;
}

int PagedTextEditor::Private::markStripLeft() const {
	return lineNumberWidth();
}

int PagedTextEditor::Private::foldGutterLeft() const {
	return lineNumberWidth() + kMarkStripWidth;
}

bool PagedTextEditor::Private::foldButtonAt(int x, int y) const {
	const int width = foldGutterWidth();
	const int left = foldGutterLeft();
	if (width <= 0 || x < left || x >= left + width) {
		return false;
	}
	const int relative = x - left;

	const int line = logicalLineAtY(y);
	const int half = width / 2;
	PagedFoldRange range;
	if (foldRangeAtStart(line, range)) {
		// У свёрнутого блока обе кнопки остаются: меню слева, разворот справа.
		return true;
	}

	return relative >= half && std::any_of(foldBlocks.cbegin(), foldBlocks.cend(),
		[line](const PagedFoldRange& block) { return block.endLine == line; });
}

void PagedTextEditor::Private::startFoldScan() {
	foldGeneration++;
	if (foldCancel) {
		foldCancel->store(true);
	}

	foldBlocks.clear();
	foldedStarts.clear();

	const HighlightLanguage* language = highlighter.language();
	if (!foldingEnabled || !ready || !language) {
		updateScrollBars();
		q->viewport()->update();
		return;
	}

	PagedFoldConfig config;
	config.embedded = embeddedFolding;
	const auto modes = language->info.foldMode.toLower().split(
		QLatin1Char('+'), Qt::SkipEmptyParts);
	for (const QString& mode : modes) {
		if (mode == QLatin1String("rules")) {
			config.rules = true;
		}
		else if (mode == QLatin1String("brackets")) {
			config.brackets = true;
		}
		else if (mode == QLatin1String("indent")) {
			config.indent = true;
		}
		else if (mode == QLatin1String("xml")) {
			config.xml = true;
		}
		else if (mode == QLatin1String("fences")) {
			config.fences = true;
		}
	}

	if (config.rules && language->rules) {
		for (const HighlightRule& rule : language->rules->rules()) {
			if (rule.kind == HighlightRule::Kind::Block && rule.isValid()
				&& rule.fold) {
				config.rulePatterns.append({ rule.start, rule.end });
			}
		}
		if (config.rulePatterns.isEmpty()) {
			config.rules = false;
		}
	}
	else {
		config.rules = false;
	}

	if (!config.rules && !config.brackets && !config.indent
		&& !config.xml && !config.fences) {
		updateScrollBars();
		q->viewport()->update();
		return;
	}

	auto cancel = std::make_shared<std::atomic_bool>(false);
	foldCancel = cancel;
	const PagedDocumentBuffer snapshot = *buffer;
	const int count = lines;
	const int editLine = foldEditLine;
	const int lineDelta = foldLineDelta;
	const PagedFoldIndex previous = foldIndex;
	foldEditLine = -1;
	foldLineDelta = 0;
	foldResultGeneration = foldGeneration;
	if (editLine >= 0 && !previous.checkpoints.isEmpty()
		&& !previous.ranges.isEmpty()) {
		foldWatcher->setFuture(QtConcurrent::run(
			[snapshot, config, count, previous, editLine, lineDelta, cancel] {
				return updateFoldIndex(snapshot, config, count, previous,
					editLine, lineDelta, cancel);
			}));
		return;
	}

	foldWatcher->setFuture(QtConcurrent::run(
		[snapshot, config, count, cancel] {
			return buildFoldIndex(snapshot, config, count, cancel);
		}));
}

void PagedTextEditor::Private::scheduleFoldScan() {
	if (!foldingEnabled || !foldRefreshTimer) {
		return;
	}
	foldRefreshTimer->start();
}

void PagedTextEditor::Private::startSearch(const QString& query, bool jump) {
	searchText = query;
	searchJumpOnFinish = jump;
	searchGeneration++;
	if (searchRefreshTimer) {
		searchRefreshTimer->stop();
	}
	if (searchCancel) {
		searchCancel->store(true);
	}
	searching = false;
	searchMatches.clear();
	searchTotal = 0;
	searchCurrent = -1;
	emit q->searchCurrentChanged(-1, 0);
	q->viewport()->update();

	if (!ready || query.isEmpty()) {
		endBackgroundTask(searchTaskId());
		emit q->searchCountChanged(0);
		return;
	}

	emit q->searchCountChanged(-1);
	beginBackgroundTask(searchTaskId(), searchTaskLabel(query));
	auto cancel = std::make_shared<std::atomic_bool>(false);
	searchCancel = cancel;
	searchActiveGeneration = searchGeneration;
	searching = true;

	// Снимок буфера: изменённые страницы берутся из памяти, неизменённые
	// по-прежнему читаются с диска. Копия разделяет строки (copy-on-write),
	// поэтому стоит недорого.
	const PagedDocumentBuffer snapshot = *buffer;
	const Qt::CaseSensitivity caseSensitivity = searchCaseSensitive
		? Qt::CaseSensitive : Qt::CaseInsensitive;
	PagedTextEditor* widget = q;
	searchWatcher->setFuture(QtConcurrent::run(
		[snapshot, query, caseSensitivity, cancel, widget,
			generation = searchGeneration] {
			return runPagedLineSearch(snapshot, query, caseSensitivity, cancel,
				[widget, generation](int total) {
					QMetaObject::invokeMethod(widget,
						[widget, generation, total] {
							if (widget->d
								&& generation == widget->d->searchGeneration) {
								emit widget->searchProgressChanged(total);
							}
						}, Qt::QueuedConnection);
				});
		}));
}

bool PagedTextEditor::attachBuffer(const std::shared_ptr<IPagedTextBuffer>& buffer,
	bool requestWriteAccess) {
	if (!buffer || !buffer->document()) {
		return false;
	}

	detachBuffer();

	d->endFileTasks();
	d->cancelFormatting();
	if (d->cancelFlag) {
		d->cancelFlag->store(true);
	}
	if (d->searchCancel) {
		d->searchCancel->store(true);
	}
	d->generation++;
	d->searchGeneration++;

	d->source = buffer;
	d->buffer = buffer->document();
	d->sourceRevision = buffer->revision();
	d->savedRevision = buffer->revision();

	d->indexing = false;
	d->ready = true;
	d->error.clear();
	d->lineStarts.clear();
	d->path = buffer->path();
	d->encodingName = buffer->encoding();
	if (d->encodingName.isEmpty()) {
		d->encodingName = QStringLiteral("UTF-8");
	}
	d->codec = QTextCodec::codecForName(d->encodingName.toLatin1());
	if (!d->codec) {
		d->codec = QTextCodec::codecForName("UTF-8");
	}
	d->fileSize = buffer->fileSize();

	d->chunks.clear();
	d->history.clear();
	d->foldedStarts.clear();
	d->foldBlocks.clear();
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	d->lines = 0;
	d->maxLineLength = 0;
	d->highlighter.setLineCount(0);
	d->highlighter.invalidateAll();
	d->cursorLine = 0;
	d->cursorColumn = 0;
	d->anchorLine = 0;
	d->anchorColumn = 0;
	d->extraCursors.clear();
	d->searchSelectionActive = false;
	d->rowOffsetPx = 0;
	d->restoreLine = -1;
	d->restoreCursorLine = -1;
	d->restoreCursorColumn = 0;
	d->searchMatches.clear();
	d->searchTotal = 0;
	d->searchCurrent = -1;
	d->searching = false;
	if (d->searchRefreshTimer) {
		d->searchRefreshTimer->stop();
	}

	// Язык берётся по пути файла; у буфера без файла (общий буфер редактора
	// документа) путь пуст, и `languageForFile("")` снял бы язык, который
	// запросила переменная `language`. Язык без файла не трогаем.
	if (d->languageService && !d->path.isEmpty()) {
		setHighlightingLanguage(d->languageService->languageForFile(d->path));
	}

	d->resetEditState();
	buffer->addObserver(this);
	if (requestWriteAccess) {
		buffer->requestWriteAccess(this);
	}

	d->syncModel();
	d->updateScrollBars();
	d->ensureCursorVisible();
	viewport()->update();
	emit searchCountChanged(0);
	emit searchCurrentChanged(-1, 0);
	emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
	d->updateAccessState();
	return true;
}

void PagedTextEditor::detachBuffer(bool keepHistory) {
	if (!d->source) {
		return;
	}

	d->source->removeObserver(this);
	d->source->releaseWriteAccess(this);
	d->source.reset();
	d->buffer = &d->ownedBuffer;
	d->sourceRevision = 0;
	d->savedRevision = 0;
	d->lastWriteAccess = true;

	// Возвращаемся к пустому собственному документу: иначе вид сохранил бы
	// строки общего буфера, а модель уже была бы другой.
	d->ownedBuffer.resetEmpty(d->encodingName.toLatin1());
	d->path.clear();
	d->lines = d->ownedBuffer.lineCount();
	d->maxLineLength = 0;
	d->fileSize = 0;
	d->chunks.clear();
	if (!keepHistory) {
		d->history.clear();
	}
	d->highlighter.setLineCount(d->lines);
	d->highlighter.invalidateAll();
	d->cursorLine = 0;
	d->cursorColumn = 0;
	d->anchorLine = 0;
	d->anchorColumn = 0;
	d->extraCursors.clear();
	d->rowOffsetPx = 0;
	d->restoreLine = -1;
	d->restoreCursorLine = -1;
	d->restoreCursorColumn = 0;
	d->resetEditState();
	d->updateScrollBars();
	viewport()->update();
	emit lineCountChanged(d->lines);
	emit cursorPositionChanged(0, 0);
	emit bufferWriteAccessChanged(true);
}

void PagedTextEditor::detachBufferToFile(const QString& path,
	const QString& encoding) {
	// Раскладка страниц и история относятся к записанному файлу: открытие
	// файла собственным буфером должно принять её за исходную.
	if (d->source && d->buffer) {
		d->pendingHistoryLines = d->buffer->lineCount();
	}
	detachBuffer(/*keepHistory*/ true);
	openFile(path, encoding, /*keepHistory*/ true);
}

bool PagedTextEditor::hasAttachedBuffer() const {
	return d->source != nullptr;
}

bool PagedTextEditor::hasBufferWriteAccess() const {
	return d->canWrite();
}

bool PagedTextEditor::requestBufferWriteAccess() {
	if (!d->source) {
		return true;
	}

	if (!d->source->requestWriteAccess(this)) {
		return false;
	}

	d->updateAccessState();
	viewport()->update();
	return true;
}

bool PagedTextEditor::releaseBufferWriteAccess() {
	if (!d->source) {
		return false;
	}

	if (!d->source->releaseWriteAccess(this)) {
		return false;
	}

	d->updateAccessState();
	viewport()->update();
	return true;
}

bool PagedTextEditor::copyToBuffer(IPagedTextBuffer& target) {
	if (!d->buffer || !target.document()) {
		return false;
	}

	if (target.document() == d->buffer) {
		return true;
	}

	// Получатель может быть занят своим писателем: копия не должна
	// обходить модель доступа.
	if (!target.requestWriteAccess(this)) {
		return false;
	}

	*target.document() = *d->buffer;
	target.notifyChanged();
	target.releaseWriteAccess(this);
	return true;
}

void PagedTextEditor::pagedTextBufferChanged() {
	if (!d->source) {
		return;
	}

	// Уведомление может прийти из потока команды: обновляем виджет в его
	// собственном потоке.
	if (QThread::currentThread() != thread()) {
		QMetaObject::invokeMethod(this, [this] {
			pagedTextBufferChanged();
		}, Qt::QueuedConnection);
		return;
	}

	const quint64 revision = d->source->revision();
	if (revision == d->sourceRevision) {
		return;
	}
	d->sourceRevision = revision;

	// Правку писателя редактор уже отразил в syncModel(): повторная
	// перестройка вида не нужна. Но модель берём заново: реализация буфера
	// могла её заменить.
	d->buffer = d->source->document();
	if (d->source->hasWriteAccess(this)) {
		return;
	}

	d->refreshFromSource();
}

void PagedTextEditor::pagedTextBufferAccessChanged() {
	if (!d->source) {
		return;
	}

	if (QThread::currentThread() != thread()) {
		QMetaObject::invokeMethod(this, [this] {
			pagedTextBufferAccessChanged();
		}, Qt::QueuedConnection);
		return;
	}

	d->updateAccessState();
}

void PagedTextEditor::Private::notifySourceChanged() {
	if (!source) {
		return;
	}

	source->notifyChanged();
	sourceRevision = source->revision();
}

void PagedTextEditor::Private::updateAccessState() {
	const bool writable = canWrite();
	if (writable != lastWriteAccess) {
		lastWriteAccess = writable;
		emit q->bufferWriteAccessChanged(writable);
	}

	// Смена роли меняет и признак изменённости: читатель не владеет правками.
	const bool newModified = q->isModified();
	if (newModified != modified) {
		modified = newModified;
		emit q->modifiedChanged(modified);
	}

	q->viewport()->update();
}

void PagedTextEditor::Private::refreshFromSource() {
	if (!source) {
		return;
	}

	// Реализация буфера могла заменить модель: указатель берём заново.
	buffer = source->document();
	if (!buffer) {
		return;
	}

	const int previousLines = lines;
	lines = buffer->lineCount();
	maxLineLength = buffer->maxLineLength();
	fileSize = source->fileSize();
	chunks.clear();
	highlighter.setLineCount(lines);
	highlighter.invalidateAll();
	history.clear();
	contentSaved = false;

	// Курсоры могли оказаться за концом изменившегося текста.
	applyCursorSet(allCursors());
	searchSelectionActive = false;
	updateScrollBars();
	ensureCursorVisible();
	q->viewport()->update();

	if (lines != previousLines) {
		emit q->lineCountChanged(lines);
	}

	const bool newModified = q->isModified();
	if (newModified != modified) {
		modified = newModified;
		emit q->modifiedChanged(modified);
	}

	if (undoAvailable) {
		undoAvailable = false;
		emit q->undoAvailableChanged(false);
	}
	if (redoAvailable) {
		redoAvailable = false;
		emit q->redoAvailableChanged(false);
	}

	emit q->cursorPositionChanged(cursorLine, cursorColumn);
	syncSpillState();
	scheduleSearchRefresh();
	scheduleFoldScan();
}

bool PagedTextEditor::Private::replaceAllText(const QString& text) {
	if (!buffer || !canWrite()) {
		return false;
	}

	// Полная замена содержимого — это правка: точка «загружено без правок»
	// снимается, а вызывающая сторона может выставить её снова (setText).
	contentSaved = false;

	const int total = buffer->lineCount();
	if (total <= 0) {
		return false;
	}

	if (!buffer->replace(0, 0, total - 1, buffer->lineAt(total - 1).size(), text)) {
		return false;
	}

	chunks.clear();
	highlighter.invalidateAll();
	// Общий буфер узнаёт о правке до пересчёта состояния (см. afterEdit).
	notifySourceChanged();
	syncModel();
	applyCursorSet(allCursors());
	ensureCursorVisible();
	return true;
}

PagedTextEditor::PagedTextEditor(QWidget* parent)
	: QAbstractScrollArea(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;

	// Идентификаторы фоновых задач постоянны на время жизни виджета:
	// вычисляем их один раз, а не на каждый beginTask()/endTask().
	const quintptr widgetId = quintptr(this);
	d->indexId = QStringLiteral("paged-index:%1").arg(widgetId, 0, 16);
	d->searchId = QStringLiteral("paged-search:%1").arg(widgetId, 0, 16);
	d->formatId = QStringLiteral("paged-format:%1").arg(widgetId, 0, 16);

	setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	// Шрифт может быть задан в пикселях (pointSize == -1): тогда за точку
	// отсчёта берём типичный размер, а не 1 пункт.
	d->baseFontPointSize = font().pointSize() > 0 ? font().pointSize() : 10;
	d->highlighter.setFontScale(1.0);
	setFocusPolicy(Qt::StrongFocus);
	setFrameShape(QFrame::NoFrame);
	viewport()->setAttribute(Qt::WA_OpaquePaintEvent, true);
	// Как в обычном текстовом редакторе: над текстом — «палочка» ввода.
	viewport()->setCursor(Qt::IBeamCursor);
	// Нужен hover без нажатой кнопки: над кнопками блоков курсор меняется
	// на указатель.
	viewport()->setMouseTracking(true);
	d->highlighter.setLineSource([this](int line) { return d->lineAt(line); });

	d->watcher = new QFutureWatcher<PagedIndexResult>(this);
	connect(d->watcher, &QFutureWatcher<PagedIndexResult>::finished, this, [this] {
		if (!d) {
			return;
		}

		d->endBackgroundTask(d->indexTaskId());
		d->indexing = false;
		const PagedIndexResult result = d->watcher->result();
		if (d->activeGeneration != d->generation) {
			return;
		}

		if (!result.ok || result.cancelled) {
			d->ready = false;
			d->error = result.cancelled ? QString() : result.error;
			viewport()->update();
			if (!result.cancelled) {
				emit indexingFinished(false, d->error);
			}
			return;
		}

		d->lineStarts = result.lineStarts;
		d->lines = result.lineStarts.size();
		d->maxLineLength = result.maxLineLength;
		d->fileSize = result.fileSize;
		d->highlighter.setLineCount(d->lines);
		d->highlighter.invalidateAll();
		d->buffer->reset(d->path, d->encodingName.toLatin1(),
			d->lineStarts, d->fileSize, d->maxLineLength);

		// Раскладка страниц изменилась — номера страниц в истории правок
		// теперь означают другое. Такая история отменяла бы чужой текст,
		// поэтому она выбрасывается целиком.
		if (d->historyLinesBefore >= 0
			&& d->lines != d->historyLinesBefore) {
			d->history.clear();
		}
		else if (d->historyLinesBefore >= 0) {
			// Сохранённый файл совпадает с концом истории: «после» верхней
			// записи снова читается из файла.
			d->history.markCurrentClean();
		}
		d->historyLinesBefore = -1;

		d->ready = true;
		d->error.clear();
		d->chunks.clear();
		d->updateScrollBars();
		verticalScrollBar()->setValue(d->restoreLine >= 0
			? qMin(d->restoreLine, qMax(0, d->lines - 1)) : 0);
		d->restoreLine = -1;
		if (d->restoreCursorLine >= 0) {
			d->cursorLine = qBound(0, d->restoreCursorLine, qMax(0, d->lines - 1));
			d->cursorColumn = qBound(0, d->restoreCursorColumn,
				d->lineAt(d->cursorLine).size());
			d->anchorLine = d->cursorLine;
			d->anchorColumn = d->cursorColumn;
			d->restoreCursorLine = -1;
			d->restoreCursorColumn = 0;
		}
		else {
			d->cursorLine = 0;
			d->cursorColumn = 0;
			d->anchorLine = 0;
			d->anchorColumn = 0;
		}
		viewport()->update();
		emit lineCountChanged(d->lines);
		emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
		d->scheduleFoldScan();
		emit indexingFinished(true, QString());
	});

	d->searchWatcher = new QFutureWatcher<PagedSearchOutcome>(this);
	connect(d->searchWatcher, &QFutureWatcher<PagedSearchOutcome>::finished, this, [this] {
		if (!d) {
			return;
		}
		d->endBackgroundTask(d->searchTaskId());
		d->searching = false;
		const PagedSearchOutcome outcome = d->searchWatcher->result();
		if (d->searchActiveGeneration != d->searchGeneration || outcome.cancelled) {
			return;
		}

		d->searchMatches = outcome.matches;
		d->searchTotal = outcome.total;
		d->searchCurrent = -1;
		if (!d->searchMatches.isEmpty()) {
			if (d->searchJumpOnFinish) {
				int index = 0;
				for (int i = 0; i < d->searchMatches.size(); i++) {
					const auto& match = d->searchMatches.at(i);
					if (match.line > d->cursorLine
						|| (match.line == d->cursorLine && match.start >= d->cursorColumn)) {
						index = i;
						break;
					}
				}
				d->selectMatch(index);
			}
			else {
				// Поиск перезапущен после правки: курсор не переводим.
				d->updateCurrentForCursor();
			}
		}

		viewport()->update();
		emit searchCountChanged(d->searchTotal);
	});

	d->searchRefreshTimer = new QTimer(this);
	d->searchRefreshTimer->setSingleShot(true);
	d->searchRefreshTimer->setInterval(kSearchRefreshDelayMs);
	connect(d->searchRefreshTimer, &QTimer::timeout, this, [this] {
		if (!d || d->searchText.isEmpty()) {
			return;
		}
		d->startSearch(d->searchText, false);
	});

	// Сворачиваемые блоки: пересчёт в фоне, чтобы не читать весь файл на
	// каждое нажатие клавиши.
	d->foldWatcher = new QFutureWatcher<PagedFoldIndex>(this);
	connect(d->foldWatcher, &QFutureWatcher<PagedFoldIndex>::finished, this,
		[this] {
			if (!d) {
				return;
			}

			if (d->foldResultGeneration != d->foldGeneration) {
				return;
			}
			const PagedFoldIndex result = d->foldWatcher->result();
			d->foldIndex = result;
			d->foldBlocks = d->nestedFolding
				? result.ranges : collapseNestedRanges(result.ranges);
			// Свёрнутыми остаются только блоки, которые ещё существуют.
			QSet<int> starts;
			for (const PagedFoldRange& block : d->foldBlocks) {
				if (d->foldedStarts.contains(block.startLine)) {
					starts.insert(block.startLine);
				}
			}
			d->foldedStarts = starts;
			d->updateScrollBars();
			viewport()->update();
		});

	d->foldRefreshTimer = new QTimer(this);
	d->foldRefreshTimer->setSingleShot(true);
	d->foldRefreshTimer->setInterval(kFoldRefreshDelayMs);
	connect(d->foldRefreshTimer, &QTimer::timeout, this, [this] {
		if (d) {
			d->startFoldScan();
		}
	});

	connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
		d->rowOffsetPx = 0;
	});
	connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
		d->maybeLoadMoreHorizontally();
	});

	d->updateScrollBars();

	// Редактор сразу пригоден для работы без файла: у документа «Без имени»
	// есть одна пустая строка, и в неё можно печатать или вставлять текст.
	newDocument();
}

PagedTextEditor::~PagedTextEditor() {
	if (d->foldCancel) {
		d->foldCancel->store(true);
	}
	if (d->source) {
		d->source->removeObserver(this);
		d->source->releaseWriteAccess(this);
		d->source.reset();
	}
	d->endFileTasks();
	d->cancelFormatting();
	if (d->cancelFlag) {
		d->cancelFlag->store(true);
	}
	if (d->searchCancel) {
		d->searchCancel->store(true);
	}
	if (d->watcher) {
		d->watcher->waitForFinished();
	}
	if (d->searchWatcher) {
		d->searchWatcher->waitForFinished();
	}
	if (d->foldWatcher) {
		d->foldWatcher->waitForFinished();
	}
}

void PagedTextEditor::openFile(const QString& path, const QString& encoding) {
	openFile(path, encoding, false);
}

void PagedTextEditor::openFile(const QString& path, const QString& encoding,
	bool keepHistory) {
	// Раскладка страниц нужна до detachBuffer(): он подменяет модель.
	const int linesBefore = d->buffer ? d->buffer->lineCount() : -1;
	// Открытие файла снова переводит редактор на собственный буфер.
	detachBuffer();
	d->contentSaved = false;
	d->endFileTasks();
	d->cancelFormatting();	if (d->cancelFlag) {
		d->cancelFlag->store(true);
	}
	d->generation++;
	d->clearPages();
	d->chunks.clear();
	// Сохранение переиндексирует тот же файл: история правок остаётся, но
	// снимки чистых страниц уже зафиксированы текстом до записи файла.
	if (!keepHistory) {
		d->history.clear();
		// Без истории сохранённый файл неотменяем: флаги снимаются сразу.
		d->resetHistoryFlags();
	}
	else {
		// Для перехода с общего буфера (detachBufferToFile()) раскладка
		// известна точнее, чем по пустому собственному буферу.
		d->historyLinesBefore = d->pendingHistoryLines >= 0
			? d->pendingHistoryLines : linesBefore;
		d->pendingHistoryLines = -1;
	}
	d->foldGeneration++;
	if (d->foldRefreshTimer) {
		d->foldRefreshTimer->stop();
	}
	if (d->foldCancel) {
		d->foldCancel->store(true);
	}
	d->foldBlocks.clear();
	d->foldedStarts.clear();
	d->ready = false;
	d->indexing = false;
	d->error.clear();
	d->lines = 0;
	d->maxLineLength = 0;
	d->fileSize = 0;
	d->lineStarts.clear();
	d->highlighter.setLineCount(0);
	d->highlighter.invalidateAll();
	d->rowOffsetPx = 0;
	d->restoreLine = -1;
	d->restoreCursorLine = -1;
	d->restoreCursorColumn = 0;
	if (d->searchRefreshTimer) {
		d->searchRefreshTimer->stop();
	}
	d->path = path;
	d->encodingName = encoding;
	d->codec = QTextCodec::codecForName(encoding.toLatin1());
	if (!d->codec) {
		d->codec = QTextCodec::codecForName("UTF-8");
	}
	if (d->languageService) {
		setHighlightingLanguage(d->languageService->languageForFile(path));
	}
	d->resetEditState();
	// История пережила сохранение: флаги отмены/повтора остаются в силе,
	// хотя сама модель сейчас пуста — страницы приедут индексацией.
	if (keepHistory) {
		d->undoAvailable = d->history.canUndo();
		d->redoAvailable = d->history.canRedo();
	}
	d->syncSpillState();
	d->searchGeneration++;
	if (d->searchCancel) {
		d->searchCancel->store(true);
	}
	d->searchMatches.clear();
	d->searchTotal = 0;
	d->searchCurrent = -1;
	emit searchCountChanged(0);

	d->updateScrollBars();
	viewport()->update();
	emit lineCountChanged(0);

	const bool multibyte = encoding.startsWith(QStringLiteral("UTF-16"))
		|| encoding.startsWith(QStringLiteral("UTF-32"));
	if (multibyte) {
		const QString message = tr("Прототип поддерживает UTF-8 и однобайтовые "
			"кодировки; UTF-16/UTF-32 пока не поддержан");
		d->error = message;
		viewport()->update();
		emit indexingFinished(false, message);
		return;
	}

	if (path.isEmpty() || !QFile::exists(path)) {
		const QString message = tr("Файл не найден: %1").arg(path);
		d->error = message;
		viewport()->update();
		emit indexingFinished(false, message);
		return;
	}

	auto cancel = std::make_shared<std::atomic_bool>(false);
	d->cancelFlag = cancel;
	d->activeGeneration = d->generation;
	d->indexing = true;
	d->beginBackgroundTask(d->indexTaskId(), tr("Индексация файла"));
	viewport()->update();

	d->watcher->setFuture(QtConcurrent::run(
		[path, cancel] {
			return indexPagedFile(path, cancel);
		}));
}

void PagedTextEditor::closeFile() {
	detachBuffer();
	d->endFileTasks();
	d->cancelFormatting();
	d->contentSaved = false;
	if (d->cancelFlag) {
		d->cancelFlag->store(true);
	}
	d->generation++;
	d->clearPages();
	d->chunks.clear();
	d->history.clear();
	d->foldGeneration++;
	if (d->foldRefreshTimer) {
		d->foldRefreshTimer->stop();
	}
	if (d->foldCancel) {
		d->foldCancel->store(true);
	}
	d->foldBlocks.clear();
	d->foldedStarts.clear();
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	d->ready = false;
	d->indexing = false;
	d->path.clear();
	d->lineStarts.clear();
	d->lines = 0;
	d->maxLineLength = 0;
	d->fileSize = 0;
	if (d->searchRefreshTimer) {
		d->searchRefreshTimer->stop();
	}
	d->resetEditState();
	d->syncSpillState();
	d->updateScrollBars();
	viewport()->update();
	emit lineCountChanged(0);
}

void PagedTextEditor::newDocument() {
	detachBuffer();
	d->endFileTasks();
	d->cancelFormatting();
	d->contentSaved = false;
	if (d->cancelFlag) {
		d->cancelFlag->store(true);
	}
	d->generation++;
	d->chunks.clear();
	d->history.clear();
	d->foldGeneration++;
	if (d->foldRefreshTimer) {
		d->foldRefreshTimer->stop();
	}
	if (d->foldCancel) {
		d->foldCancel->store(true);
	}
	d->foldBlocks.clear();
	d->foldedStarts.clear();
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	d->searchGeneration++;
	if (d->searchRefreshTimer) {
		d->searchRefreshTimer->stop();
	}
	if (d->searchCancel) {
		d->searchCancel->store(true);
	}
	d->searching = false;
	d->searchMatches.clear();
	d->searchTotal = 0;
	d->searchCurrent = -1;
	d->buffer->resetEmpty(d->encodingName.toLatin1());
	d->path.clear();
	d->lineStarts = { 0 };
	d->fileSize = 0;
	d->lines = d->buffer->lineCount();
	d->maxLineLength = 0;
	d->indexing = false;
	d->ready = true;
	d->error.clear();
	d->highlighter.setLineCount(d->lines);
	d->highlighter.invalidateAll();
	d->cursorLine = 0;
	d->cursorColumn = 0;
	d->anchorLine = 0;
	d->anchorColumn = 0;
	d->rowOffsetPx = 0;
	d->restoreLine = -1;
	d->restoreCursorLine = -1;
	d->resetEditState();
	d->updateScrollBars();
	viewport()->update();
	emit lineCountChanged(d->lines);
	emit searchCountChanged(0);
	emit searchCurrentChanged(-1, 0);
	emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
	d->syncSpillState();
}

QString PagedTextEditor::filePath() const {
	return d->path;
}

bool PagedTextEditor::isIndexing() const {
	return d->indexing;
}

int PagedTextEditor::lineCount() const {
	return d->lines;
}

int PagedTextEditor::maxLineLength() const {
	return d->maxLineLength;
}

int PagedTextEditor::firstVisibleLine() const {
	return verticalScrollBar()->value();
}

QString PagedTextEditor::lineText(int line) const {
	return d->lineAt(line);
}

int PagedTextEditor::contentHeightForWidth(int width) const {
	if (!d->ready || d->indexing) {
		return d->ready ? d->lineHeight() : 0;
	}

	// Встроенный редактор считает высоту до первой раскладки, поэтому
	// берём те отступы, которые будут применены, а не уже применённые.
	const QMargins margins = d->marginsForWidth(qMax(1, width));

	// Раскладка повторяет проверку попадания мыши: та же ширина текста и
	// та же сетка экранных строк.
	const int layoutWidth = qMax(1, qMax(1, width)
		- margins.left() - margins.right()
		- d->gutterWidth() - 8);

	int total = 0;
	const int lines = d->lines;
	for (int line = 0; line < lines; line = d->nextVisibleLine(line)) {
		TextLayout layout = d->layoutForLine(line, layoutWidth);
		const int count = qMax(1, layout.lineCount());
		for (int visual = 0; visual < count; visual++) {
			const QTextLine textLine = layout.lineAt(visual);
			total += textLine.isValid()
				? qMax(1, qCeil(textLine.height())) : d->lineHeight();
		}
	}

	// Верхний и нижний отступы — тоже высота: без них блок отрезает
	// первую и последнюю строку, а карточка получает заниженную высоту.
	return qMax(d->lineHeight(), total) + margins.top() + margins.bottom();
}

bool PagedTextEditor::setText(const QString& text) {
	// Встроенному редактору документ могут не открывать: пустой создаётся
	// сам, как кнопкой «Новый файл».
	if (!d->ready || d->indexing) {
		newDocument();
	}
	if (!d->ready || !d->canWrite()) {
		return false;
	}

	if (!d->replaceAllText(text)) {
		return false;
	}

	// Замена содержимого становится точкой отсчёта: отменять её не нужно.
	d->clearExtraCursors();
	d->clearBlockState();
	d->setPrimaryState({ 0, 0, 0, 0 });
	d->searchSelectionActive = false;
	d->history.clear();
	d->foldedStarts.clear();
	d->foldBlocks.clear();
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	if (d->undoAvailable) {
		d->undoAvailable = false;
		emit undoAvailableChanged(false);
	}
	if (d->redoAvailable) {
		d->redoAvailable = false;
		emit redoAvailableChanged(false);
	}

	// Загруженный текст — исходное содержимое, а не правка пользователя.
	markContentSaved();

	d->chunks.clear();
	d->highlighter.invalidateAll();
	d->updateScrollBars();
	d->ensureCursorVisible();
	d->scheduleFoldScan();
	viewport()->update();
	emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
	return true;
}

QString PagedTextEditor::text() const {
	if (!d->ready || d->lines <= 0) {
		return QString();
	}

	QString result;
	for (int line = 0; line < d->lines; line++) {
		if (line > 0) {
			result += QLatin1Char('\n');
		}
		result += d->lineAt(line);
	}

	return result;
}

void PagedTextEditor::setPlaceholderText(const QString& text) {
	if (d->placeholder == text) {
		return;
	}

	d->placeholder = text;
	viewport()->update();
}

QString PagedTextEditor::placeholderText() const {
	return d->placeholder;
}

bool PagedTextEditor::setContentType(const QString& contentType) {
	if (!d->languageService) {
		return false;
	}

	// `application/json; charset=utf-8` — язык ищется по самому типу.
	const auto types = contentType.split(QLatin1Char(';'), Qt::SkipEmptyParts);
	for (const QString& type : types) {
		const auto* language = d->languageService->languageForMimeType(
			type.trimmed().toLower());
		if (!language) {
			continue;
		}

		setHighlightingLanguage(language);
		setHighlightingEnabled(true);
		return true;
	}

	return false;
}

QString PagedTextEditor::contentType() const {
	const HighlightLanguage* language = highlightingLanguage();
	if (!language) {
		return {};
	}
	if (!language->info.mimeType.isEmpty()) {
		return language->info.mimeType;
	}
	return language->info.mimeTypes.value(0);
}

int PagedTextEditor::cursorLine() const {
	return d->cursorLine;
}

int PagedTextEditor::cursorColumn() const {
	return d->cursorColumn;
}

bool PagedTextEditor::hasSelection() const {
	return d->hasSelection();
}

QString PagedTextEditor::displayedLineText(int line) const {
	return d->visibleText(line);
}

int PagedTextEditor::cursorVisualRow() const {
	if (!d->ready || d->cursorLine < 0 || d->cursorLine >= d->lines) {
		return 0;
	}

	const QString text = d->visibleText(d->cursorLine);
	const int column = qMin(d->cursorColumn, text.size());
	const int layoutWidth = qMax(1, viewport()->width() - d->gutterWidth() - 8);
	TextLayout layout = d->layoutForLine(d->cursorLine, layoutWidth);
	return layout.visualRowForColumn(column);
}

bool PagedTextEditor::isCursorVisible() const {
	if (!d->ready) {
		return false;
	}

	int cursorY = 0;
	int cursorHeight = 0;
	if (!d->cursorRowGeometry(d->cursorLine, cursorY, cursorHeight)) {
		return false;
	}

	int visibleY = -d->rowOffsetPx + cursorY;
	const int layoutWidth = qMax(1, viewport()->width() - d->gutterWidth() - 8);
	for (int i = verticalScrollBar()->value(); i < d->cursorLine; i++) {
		TextLayout layout = d->layoutForLine(i, layoutWidth);
		for (int visual = 0; visual < layout.lineCount(); visual++) {
			visibleY += qMax(1, qCeil(layout.lineAt(visual).height()));
		}
	}

	return visibleY >= 0
		&& visibleY + cursorHeight <= viewport()->height();
}

void PagedTextEditor::setCursorPosition(int line, int column, bool keepAnchor) {
	if (!d->ready) {
		return;
	}

	line = qBound(0, line, qMax(0, d->lines - 1));
	const int lineLength = d->lineAt(line).size();
	column = qBound(0, column, lineLength);

	d->clearExtraCursors();
	d->clearBlockState();
	d->cursorLine = line;
	d->cursorColumn = column;
	d->searchSelectionActive = false;
	if (!keepAnchor) {
		d->anchorLine = line;
		d->anchorColumn = column;
	}

	d->ensureCursorVisible();
	d->updateCurrentForCursor();
	viewport()->update();
	emit cursorPositionChanged(line, column);
}

void PagedTextEditor::selectAll() {
	if (!d->ready) {
		return;
	}

	// Курсор уходит в конец выделения (так выделение и ориентировано), но вид
	// при этом не прокручивается: иначе после Ctrl+A документ прыгает в самый
	// низ, и пользователь теряет место, на котором читал. Прокрутка и
	// подстрочный сдвиг остаются такими же, как до выделения.
	const int scrollValue = verticalScrollBar()->value();
	const int rowOffset = d->rowOffsetPx;

	d->clearExtraCursors();
	d->clearBlockState();
	d->anchorLine = 0;
	d->anchorColumn = 0;
	d->cursorLine = qMax(0, d->lines - 1);
	d->cursorColumn = d->lineAt(d->cursorLine).size();
	d->searchSelectionActive = false;
	verticalScrollBar()->setValue(scrollValue);
	d->rowOffsetPx = rowOffset;
	d->updateCurrentForCursor();
	viewport()->update();
	emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
}

int PagedTextEditor::cursorCount() const {
	return 1 + d->extraCursors.size();
}

QList<QPoint> PagedTextEditor::cursorPositions() const {
	QList<QPoint> result;
	const QVector<PagedCursorState> cursors = d->orderedCursors();
	result.reserve(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		// QPoint(line, column): так позиция читается как «строка:колонка».
		result.append(QPoint(cursor.line, cursor.column));
	}
	return result;
}

void PagedTextEditor::addCursorAt(int line, int column) {
	if (!d->ready || d->lines <= 0) {
		return;
	}

	line = qBound(0, line, qMax(0, d->lines - 1));
	column = qBound(0, column, d->lineAt(line).size());
	if (line == d->cursorLine) {
		return;
	}
	for (const PagedCursorState& cursor : d->extraCursors) {
		if (cursor.line == line) {
			return;
		}
	}

	d->extraCursors.append({ line, column, line, column });
	d->clearBlockState();
	viewport()->update();
}

void PagedTextEditor::clearExtraCursors() {
	if (d->extraCursors.isEmpty()) {
		return;
	}

	d->extraCursors.clear();
	d->clearBlockState();
	viewport()->update();
}

QString PagedTextEditor::selectedText() const {
	if (!d->ready) {
		return QString();
	}
	return d->selectionText(d->primaryState());
}

QString PagedTextEditor::encoding() const {
	return d->encodingName;
}

bool PagedTextEditor::setEncoding(const QString& encoding) {
	if (encoding.isEmpty() || encoding == d->encodingName) {
		return false;
	}

	// Кодировка общего буфера принадлежит его источнику: менять её из
	// редактора нельзя, иначе изменится представление для всех владельцев.
	if (d->source) {
		return false;
	}

	if (!d->ready) {
		return false;
	}

	const int oldLine = verticalScrollBar()->value();
	const int oldCursorLine = d->cursorLine;
	const int oldCursorColumn = d->cursorColumn;

	// Документ с файлом и без правок перечитывается целиком: кодировка
	// применяется к исходным байтам файла без потерь.
	if (!d->path.isEmpty() && !d->buffer->hasChanges()) {
		openFile(d->path, encoding);
		d->restoreLine = oldLine;
		d->restoreCursorLine = oldCursorLine;
		d->restoreCursorColumn = oldCursorColumn;
		return true;
	}

	// Несохранённый документ: новых байтов взять неоткуда, поэтому меняется
	// кодировка самой модели. Неизменённые страницы при следующем обращении
	// декодируются из файла уже новой кодировкой, а изменённые страницы
	// остаются текстом в памяти — он не искажается, и его закодирует новая
	// кодировка при сохранении.
	d->encodingName = encoding;
	d->codec = QTextCodec::codecForName(encoding.toLatin1());
	if (!d->codec) {
		d->codec = QTextCodec::codecForName("UTF-8");
	}
	d->buffer->setEncodingName(encoding.toLatin1());
	d->chunks.clear();
	d->highlighter.invalidateAll();
	d->syncModel();

	d->applyCursorSet(d->allCursors());
	d->ensureCursorVisible();
	verticalScrollBar()->setValue(qMin(oldLine, verticalScrollBar()->maximum()));
	d->scheduleSearchRefresh();
	emit cursorPositionChanged(d->cursorLine, d->cursorColumn);
	viewport()->update();
	return true;
}

bool PagedTextEditor::isReadOnly() const {
	// Явный режим «только чтение», заморозка либо общий буфер занят другим
	// писателем.
	return d->readOnly || d->frozen || !d->canWrite();
}

void PagedTextEditor::setReadOnly(bool readOnly) {
	d->readOnly = readOnly;
}

bool PagedTextEditor::isFrozen() const {
	return d->frozen;
}

void PagedTextEditor::setFrozen(bool frozen) {
	if (d->frozen == frozen) {
		return;
	}

	d->frozen = frozen;
}

bool PagedTextEditor::isMouseSelectionEnabled() const {
	return d->mouseSelectionEnabled;
}

void PagedTextEditor::setMouseSelectionEnabled(bool enabled) {
	if (d->mouseSelectionEnabled == enabled) {
		return;
	}

	d->mouseSelectionEnabled = enabled;
	if (!enabled) {
		// Начатый жест не должен продолжиться после выключения.
		d->selecting = false;
		d->blockSelecting = false;
		d->gutterSelecting = false;
	}
}

bool PagedTextEditor::isSelectionAutoScrollEnabled() const {
	return d->selectionAutoScrollEnabled;
}

void PagedTextEditor::setSelectionAutoScrollEnabled(bool enabled) {
	d->selectionAutoScrollEnabled = enabled;
}

int PagedTextEditor::offsetAt(const QPoint& point) const {
	if (!d->ready) {
		return 0;
	}

	// Точка выше или ниже текста не даёт позиции: тогда место — его начало
	// или конец. Так протяжка за край области выделяет всё до конца, не
	// теряя выделение на непришедшей раскладке.
	if (d->lines <= 0) {
		return 0;
	}

	int line = 0;
	int column = 0;
	if (d->positionAt(point.x(), point.y(), line, column)) {
		return d->offsetOf(line, column);
	}

	return point.y() < 0
		? 0 : d->offsetOf(d->lines - 1, d->lineAt(d->lines - 1).size());
}

void PagedTextEditor::setSelectionOffsets(int from, int to) {
	if (!d->ready) {
		return;
	}

	if (from > to) {
		qSwap(from, to);
	}

	// Длину берём без сборки всего текста: карточка зовёт этот метод на
	// каждом движении мыши, а блок кода бывает очень длинным.
	const int length = d->lines > 0
		? d->offsetOf(d->lines - 1, d->lineAt(d->lines - 1).size()) : 0;
	from = qBound(0, from, length);
	to = qBound(0, to, length);

	int startLine = 0;
	int startColumn = 0;
	d->lineColumnAt(from, startLine, startColumn);
	int endLine = 0;
	int endColumn = 0;
	d->lineColumnAt(to, endLine, endColumn);

	// Прокрутку не трогаем: выделение задаёт владелец, и сдвиг вида под
	// его рукой выглядел бы причудой. Курсор остаётся в конце диапазона,
	// поэтому `selectedText()` и копирование работают как обычно.
	d->clearExtraCursors();
	d->clearBlockState();
	d->anchorLine = startLine;
	d->anchorColumn = startColumn;
	d->cursorLine = endLine;
	d->cursorColumn = endColumn;
	d->searchSelectionActive = false;
	d->updateCurrentForCursor();
	viewport()->update();
}

QByteArray PagedTextEditor::exportBufferState() const {
	return d->buffer ? d->buffer->exportState() : QByteArray();
}

QByteArray PagedTextEditor::exportHistoryState() const {
	return d->history.exportState();
}

bool PagedTextEditor::restoreCachedState(const QByteArray& bufferState,
	const QByteArray& historyState, QString* error) {
	if (!d->buffer || bufferState.isEmpty()) {
		return false;
	}

	if (!d->buffer->importState(bufferState, error)) {
		return false;
	}

	d->history.clear();
	if (!historyState.isEmpty()
		&& !d->history.importState(historyState, error)) {
		return false;
	}

	d->path = d->buffer->path();
	d->encodingName = QString::fromLatin1(d->buffer->encodingName());
	d->codec = QTextCodec::codecForName(d->encodingName.toLatin1());
	if (!d->codec) {
		d->codec = QTextCodec::codecForName("UTF-8");
	}
	d->fileSize = d->buffer->sourceFileSize();
	d->contentSaved = false;
	d->ready = true;
	d->indexing = false;
	d->error.clear();
	d->chunks.clear();
	d->foldGeneration++;
	d->foldBlocks.clear();
	d->foldedStarts.clear();
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	d->highlighter.setLineCount(d->buffer->lineCount());
	d->highlighter.invalidateAll();
	d->syncModel();
	d->updateScrollBars();
	d->ensureCursorVisible();
	viewport()->update();
	d->scheduleFoldScan();
	return true;
}

bool PagedTextEditor::isModified() const {
	if (!d->source) {
		if (d->contentSaved) {
			return false;
		}
		return d->buffer->hasChanges();
	}

	// Читатель не владеет правками: чужие изменения не делают его документ
	// «несохранённым».
	if (!d->source->hasWriteAccess(this)) {
		return false;
	}

	// Буфер без файла: точкой сохранения служит ревизия, зафиксированная
	// «сохранением в буфер».
	if (d->source->path().isEmpty()) {
		return d->source->revision() != d->savedRevision;
	}

	return d->buffer->hasChanges();
}

void PagedTextEditor::markContentSaved() {
	if (!d->source) {
		// Собственный буфер: изменённые страницы теперь — исходное
		// содержимое документа, а не правки пользователя.
		d->contentSaved = true;
		if (d->modified) {
			d->modified = false;
			emit modifiedChanged(false);
		}
		return;
	}

	if (!d->source->path().isEmpty()) {
		return;
	}

	d->savedRevision = d->source->revision();
	if (d->modified) {
		d->modified = false;
		emit modifiedChanged(false);
	}
}

int PagedTextEditor::modifiedPageCount() const {
	return d->buffer->dirtyPageCount();
}

void PagedTextEditor::setMemoryBudget(qint64 bytes) {
	d->buffer->setMemoryBudget(bytes);
	d->syncSpillState();
}

qint64 PagedTextEditor::memoryBudget() const {
	return d->buffer->memoryBudget();
}

qint64 PagedTextEditor::bufferedBytes() const {
	return d->buffer->bufferedBytes();
}

int PagedTextEditor::spilledPageCount() const {
	return d->buffer->spilledPageCount();
}

void PagedTextEditor::setSpillStore(
	const std::shared_ptr<IPagedSpillStore>& store) {
	if (d->buffer) {
		d->buffer->setSpillStore(store);
	}
	if (d->source && d->source->document()) {
		d->source->document()->setSpillStore(store);
	}
}

QString PagedTextEditor::spillFilePath() const {
	return d->buffer->spillFilePath();
}

bool PagedTextEditor::save() {
	if (d->path.isEmpty()) {
		emit saved(QString(), false, tr("Документ не имеет пути для сохранения"));
		return false;
	}
	return saveAs(d->path);
}

bool PagedTextEditor::saveAs(const QString& path) {
	if (path.isEmpty()) {
		emit saved(path, false, tr("Не задан путь для сохранения"));
		return false;
	}
	if (!d->ready || d->indexing) {
		emit saved(path, false, tr("Файл ещё не прочитан"));
		return false;
	}
	if (!d->canWrite()) {
		emit saved(path, false, tr(
			"Общий буфер занят другим писателем: сохранение недоступно"));
		return false;
	}

	QString error;
	std::function<QString(const QString&)> lineTransform;
	if (d->saveTabMode == Extensions::TextEdit::TabMode::Spaces) {
		const int width = d->tabWidth;
		lineTransform = [width](const QString& line) {
			return Extensions::TextEdit::convertLeadingTabsToSpaces(line, width);
		};
	}

	if (d->source) {
		// Общий буфер записывает и переиндексирует его реализация: редактор
		// не владеет моделью и не должен подменять её своей.
		//
		// История правок перед записью фиксирует снимки чистых страниц:
		// после записи «читать из файла» вернуло бы уже сохранённый текст.
		d->materializeHistory();
		const int linesBeforeSave = d->buffer ? d->buffer->lineCount() : -1;
		if (!d->source->saveTo(path, &error, lineTransform)) {
			emit saved(path, false, error);
			return false;
		}

		d->path = path;
		d->sourceRevision = d->source->revision();
		d->savedRevision = d->source->revision();
		d->fileSize = d->source->fileSize();
		d->lines = d->buffer->lineCount();
		d->maxLineLength = d->buffer->maxLineLength();
		d->chunks.clear();
		d->highlighter.setLineCount(d->lines);
		d->highlighter.invalidateAll();
		// Записанное состояние — точка сохранения: «после» верхней записи
		// снова читается из файла, а сама история сохраняется.
		if (linesBeforeSave >= 0 && d->lines != linesBeforeSave) {
			// Запись изменила число строк (замена табов, дописанный перевод
			// строки): раскладка страниц другая, снимки истории не ложатся.
			d->history.clear();
			d->resetHistoryFlags();
		}
		else {
			d->history.markCurrentClean();
		}
		d->applyCursorSet(d->allCursors());
		d->updateScrollBars();
		d->syncSpillState();

		if (d->modified) {
			d->modified = false;
			emit modifiedChanged(false);
		}

		viewport()->update();
		emit saved(path, true, QString());
		return true;
	}

	d->materializeHistory();
	if (!d->buffer->saveTo(path, &error, lineTransform)) {
		emit saved(path, false, error);
		return false;
	}

	// После записи файл переиндексируется: индекс строк и страницы строятся
	// заново, а курсор и прокрутка сохраняются. История правок при этом
	// сохраняется: openFile() её не трогает, а снимки чистых страниц уже
	// зафиксированы текстом до записи файла.
	const int oldLine = verticalScrollBar()->value();
	const int oldCursorLine = d->cursorLine;
	const int oldCursorColumn = d->cursorColumn;
	if (d->searchRefreshTimer) {
		d->searchRefreshTimer->stop();
	}
	openFile(path, d->encodingName, /*keepHistory*/ true);
	d->restoreLine = oldLine;
	d->restoreCursorLine = oldCursorLine;
	d->restoreCursorColumn = oldCursorColumn;
	emit saved(path, true, QString());
	return true;
}

bool PagedTextEditor::canUndo() const {
	return d->history.canUndo();
}

bool PagedTextEditor::canRedo() const {
	return d->history.canRedo();
}

bool PagedTextEditor::undo() {
	if (!d->canEdit()) {
		return false;
	}

	PagedEditRecord record;
	if (!d->history.takeUndo(record)) {
		return false;
	}

	for (const auto& entry : record.before) {
		d->buffer->restorePage(entry.first, entry.second);
	}
	// Восстановленные страницы снова занимают память: держим её в пределе.
	d->buffer->enforceMemoryBudget();
	d->applyHistoryState(record.cursorBefore, record.extraCursorsBefore);
	return true;
}

bool PagedTextEditor::redo() {
	if (!d->canEdit()) {
		return false;
	}

	PagedEditRecord record;
	if (!d->history.takeRedo(record)) {
		return false;
	}

	for (const auto& entry : record.after) {
		d->buffer->restorePage(entry.first, entry.second);
	}
	d->buffer->enforceMemoryBudget();
	d->applyHistoryState(record.cursorAfter, record.extraCursorsAfter);
	return true;
}

bool PagedTextEditor::insertText(const QString& text) {
	if (text.isEmpty() || !d->canEdit()) {
		return false;
	}

	QString normalized = text;
	normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
	normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));

	// Один печатный символ склеивается с предыдущим набором в один шаг отмены.
	const int mergeKind = normalized.size() == 1 && normalized != QStringLiteral("\n")
		? kMergeInsert : 0;
	return d->applyInsertionText(normalized, mergeKind);
}

bool PagedTextEditor::deleteSelection() {
	if (!d->canEdit()) {
		return false;
	}

	if (!d->extraCursors.isEmpty()) {
		if (d->anySelection()) {
			QVector<Private::EditRange> edits;
			for (const PagedCursorState& cursor : d->allCursors()) {
				if (!d->cursorHasSelection(cursor)) {
					continue;
				}
				int startLine = 0;
				int startColumn = 0;
				int endLine = 0;
				int endColumn = 0;
				d->normalizedCursor(cursor, startLine, startColumn, endLine, endColumn);
				edits.append({ startLine, startColumn, endLine, endColumn, QString() });
			}
			return d->applyEdits(edits, d->caretSetForEdits(edits), 0);
		}

		// Нет выделения — удаляем символ справа у каждого курсора.
		d->deleteForward();
		return true;
	}

	int startLine = d->cursorLine;
	int startColumn = d->cursorColumn;
	int endLine = d->cursorLine;
	int endColumn = d->cursorColumn;
	if (d->hasSelection()) {
		d->normalizedSelection(startLine, startColumn, endLine, endColumn);
	}
	return d->replaceRange(startLine, startColumn, endLine, endColumn,
		QString(), 0);
}

void PagedTextEditor::copy() {
	if (!d->ready) {
		return;
	}

	// Копируются выделения; если у курсора выделения нет — его строка
	// целиком (так Ctrl+C на строке копирует строку).
	QStringList parts;
	const QVector<PagedCursorState> cursors = d->orderedCursors();
	parts.reserve(cursors.size());
	for (const PagedCursorState& cursor : cursors) {
		parts.append(d->cursorHasSelection(cursor)
			? d->selectionText(cursor) : d->lineAt(cursor.line));
	}
	QGuiApplication::clipboard()->setText(parts.join(QLatin1Char('\n')));
}

void PagedTextEditor::cut() {
	if (!d->canEdit()) {
		return;
	}
	d->cutContent();
}

void PagedTextEditor::paste() {
	if (!d->canEdit()) {
		return;
	}

	const QString text = QGuiApplication::clipboard()->text();
	if (!text.isEmpty()) {
		d->pasteAtCursors(text);
	}
}

void PagedTextEditor::setLanguageService(const LanguageService* service) {
	d->languageService = service;
	d->highlighter.setLanguageService(service);
	if (service && !d->path.isEmpty()) {
		setHighlightingLanguage(service->languageForFile(d->path));
	}
}

void PagedTextEditor::setFormatterManager(FormatterPluginManager* manager) {
	d->formatterManager = manager;
}

void PagedTextEditor::setBackgroundTaskRegistry(BackgroundTaskRegistry* registry) {
	if (d->tasks == registry) {
		return;
	}

	// При смене реестра снимаем задачи в прежнем: иначе они остались бы
	// висеть в его индикаторе.
	if (d->tasks) {
		d->endFileTasks();
		d->endBackgroundTask(d->formatTaskId());
	}

	d->tasks = registry;
	if (!d->tasks) {
		return;
	}

	// Реестр может подключиться, когда задачи уже идут: документ получает
	// контекст и передаёт реестр, даже если файл уже открывается.
	if (d->indexing) {
		d->beginBackgroundTask(d->indexTaskId(), tr("Индексация файла"));
	}
	if (d->searching) {
		d->beginBackgroundTask(d->searchTaskId(), searchTaskLabel(d->searchText));
	}
	if (d->currentFormatter) {
		d->beginBackgroundTask(d->formatTaskId(), tr("Форматирование файла"));
	}
}

bool PagedTextEditor::setHighlightingLanguage(const HighlightLanguage* language) {
	if (d->highlighter.language() == language) {
		return false;
	}

	d->highlighter.setLanguage(language);
	// Прежние блоки относились к другому языку: индекс нужно строить заново.
	d->foldIndex = PagedFoldIndex();
	d->foldEditLine = -1;
	d->foldLineDelta = 0;
	const bool enabled = language != nullptr;
	if (d->highlightingEnabled != enabled) {
		d->highlightingEnabled = enabled;
		emit highlightingEnabledChanged(enabled);
	}
	// Набор блоков start/end зависит от языка: пересчитать в фоне.
	d->scheduleFoldScan();
	viewport()->update();
	emit highlightingChanged();
	return true;
}

const HighlightLanguage* PagedTextEditor::highlightingLanguage() const {
	return d->highlighter.language();
}

bool PagedTextEditor::isHighlightingEnabled() const {
	return d->highlightingEnabled && d->highlighter.language() != nullptr;
}

void PagedTextEditor::setHighlightingEnabled(bool enabled) {
	if (d->highlightingEnabled == enabled) {
		return;
	}
	d->highlightingEnabled = enabled;
	viewport()->update();
	emit highlightingEnabledChanged(enabled);
}

bool PagedTextEditor::canFormat() const {
	if (!d->ready || d->currentFormatter || !d->formatterManager) {
		return false;
	}
	const auto* language = d->highlighter.language();
	return language != nullptr
		&& d->formatterManager->formatter(language->info) != nullptr;
}

bool PagedTextEditor::isFormatting() const {
	return d->currentFormatter != nullptr;
}

bool PagedTextEditor::formatDocument() {
	if (!canFormat()) {
		return false;
	}

	if (!d->canWrite()) {
		emit formattingFailed(tr("Общий буфер занят другим писателем"));
		return false;
	}

	// Содержимое для форматирования готовится заранее: у сохранённого
	// документа без правок это его файл, у несохранённого — временный файл
	// с копией текущего содержимого.
	QString source;
	bool inMemory = false;
	QString sourceError;
	if (!d->prepareFormatSource(source, inMemory, sourceError)) {
		emit formattingFailed(sourceError);
		return false;
	}

	QTextCodec* codec = d->codec ? d->codec : QTextCodec::codecForName("UTF-8");
	auto* formatter = d->formatterManager->formatter(
		d->highlighter.language()->info);
	if (!formatter) {
		d->clearFormatTemp();
		return false;
	}

	d->currentFormatter = formatter;
	d->formatSource = source;
	d->beginBackgroundTask(d->formatTaskId(), tr("Форматирование файла"));

	connect(formatter, &FormatterPlugin::formattingFinished, this,
		[this, formatter, codec, inMemory](const QString& formattedText) {
			if (d->currentFormatter != formatter) {
				return;
			}
			d->currentFormatter = nullptr;
			formatter->disconnect(this);
			d->endBackgroundTask(d->formatTaskId());
			d->clearFormatTemp();

			// Перевод строки результата приводится к тому, что был в тексте:
			// внешние форматтеры (prettier) всегда отвечают '\n'.
			QString output = formattedText;
			if (d->formatSource.contains(QStringLiteral("\r\n"))) {
				output.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
				output.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
			}

			const bool changed = output != d->formatSource;
			if (!changed) {
				emit formattingFinished(false);
				return;
			}

			// Модель редактора хранит строки без переводов строки: в страницы
			// текст подставляется с '\n', а перевод строки документа
			// сохраняется при записи файла.
			QString modelText = formattedText;
			modelText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
			modelText.replace(QLatin1Char('\r'), QLatin1Char('\n'));

			const int oldLine = verticalScrollBar()->value();
			const int oldCursorLine = d->cursorLine;
			const int oldCursorColumn = d->cursorColumn;

			if (inMemory) {
				// Несохранённый документ: результат форматирования остаётся
				// в памяти, а исходный файл (если он есть) не меняется —
				// сохранить его пользователь может сам.
				if (!d->canWrite()) {
					emit formattingFailed(tr(
						"Общий буфер занят другим писателем"));
					return;
				}

				d->history.clear();
				if (!d->replaceAllText(modelText)) {
					emit formattingFailed(d->source
						? tr("Не удалось обновить общий буфер")
						: tr("Не удалось обновить документ"));
					return;
				}

				setCursorPosition(oldCursorLine, oldCursorColumn);
				verticalScrollBar()->setValue(
					qMin(oldLine, verticalScrollBar()->maximum()));
				emit formattingFinished(true);
				return;
			}

			if (d->source) {
				// Общий буфер: результат форматирования остаётся в общей
				// модели, а затем записывается тем же путём, что и save().
				if (!d->replaceAllText(modelText)) {
					emit formattingFailed(tr("Не удалось обновить общий буфер"));
					return;
				}

				QString bufferError;
				if (!d->source->saveTo(d->path, &bufferError, { })) {
					emit formattingFailed(bufferError);
					return;
				}

				d->sourceRevision = d->source->revision();
				d->savedRevision = d->source->revision();
				d->fileSize = d->source->fileSize();
				d->lines = d->buffer->lineCount();
				d->maxLineLength = d->buffer->maxLineLength();
				d->chunks.clear();
				d->highlighter.setLineCount(d->lines);
				d->highlighter.invalidateAll();
				d->history.clear();
				d->applyCursorSet(d->allCursors());
				d->updateScrollBars();
				d->syncSpillState();
				if (d->modified) {
					d->modified = false;
					emit modifiedChanged(false);
				}
				if (d->undoAvailable) {
					d->undoAvailable = false;
					emit undoAvailableChanged(false);
				}
				if (d->redoAvailable) {
					d->redoAvailable = false;
					emit redoAvailableChanged(false);
				}
				viewport()->update();

				emit formattingFinished(true);
				return;
			}

			QSaveFile save(d->path);
			if (!save.open(QIODevice::WriteOnly)
				|| save.write(codec ? codec->fromUnicode(output)
					: output.toUtf8()) < 0
				|| !save.commit()) {
				emit formattingFailed(tr("Не удалось записать файл: %1").arg(d->path));
				return;
			}

			openFile(d->path, d->encodingName);
			d->restoreLine = oldLine;
			d->restoreCursorLine = oldCursorLine;
			d->restoreCursorColumn = oldCursorColumn;

			emit formattingFinished(true);
		});

	connect(formatter, &FormatterPlugin::formattingFailed, this,
		[this, formatter](const QString& errorMessage) {
			if (d->currentFormatter != formatter) {
				return;
			}
			d->currentFormatter = nullptr;
			formatter->disconnect(this);
			d->endBackgroundTask(d->formatTaskId());
			d->clearFormatTemp();
			emit formattingFailed(errorMessage);
		});

	emit formattingStarted();
	formatter->formatAsync(source);
	return true;
}

qint64 PagedTextEditor::fileSize() const {
	return d->fileSize;
}

int PagedTextEditor::fontSize() const {
	const int pointSize = font().pointSize();
	return pointSize > 0 ? pointSize : 10;
}

void PagedTextEditor::setFontSize(int size) {
	// Замороженный редактор размер шрифта не меняет: величина задаётся
	// владельцем до заморозки, и жест колеса или параметр её не трогают.
	if (d->frozen) {
		return;
	}

	if (size <= 0 || size == font().pointSize()) {
		return;
	}

	const int first = verticalScrollBar()->value();
	QFont current = font();
	current.setPointSize(size);
	setFont(current);
	// Форматы подсветки с явным pointSize (заголовки Markdown) растут и
	// уменьшаются вместе с остальным текстом.
	const int base = qMax(1, d->baseFontPointSize);
	d->highlighter.setFontScale(qreal(size) / base);
	d->rowOffsetPx = 0;
	d->updateScrollBars();
	verticalScrollBar()->setValue(qMin(first, verticalScrollBar()->maximum()));
	viewport()->update();
	emit fontSizeChanged(size);
}

bool PagedTextEditor::wordWrap() const {
	return d->wrapLines;
}

void PagedTextEditor::setWordWrap(bool enabled) {
	if (d->wrapLines == enabled) {
		return;
	}

	const int first = verticalScrollBar()->value();
	d->wrapLines = enabled;
	d->rowOffsetPx = 0;
	setHorizontalScrollBarPolicy(enabled ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
	d->updateScrollBars();
	verticalScrollBar()->setValue(qMin(first, verticalScrollBar()->maximum()));
	viewport()->update();
	emit wordWrapChanged(enabled);
}

QMargins PagedTextEditor::contentMargins() const {
	return d->contentMargins;
}

void PagedTextEditor::setContentMargins(const QMargins& margins) {
	if (d->contentMargins == margins) {
		return;
	}

	d->contentMargins = margins;
	updateViewportMargins();
}

int PagedTextEditor::contentMaxWidth() const {
	return d->contentMaxWidth;
}

void PagedTextEditor::setContentMaxWidth(int width) {
	const int bounded = qMax(0, width);
	if (d->contentMaxWidth == bounded) {
		return;
	}

	d->contentMaxWidth = bounded;
	updateViewportMargins();
}

bool PagedTextEditor::isFoldingEnabled() const {
	return d->foldingEnabled;
}

void PagedTextEditor::setFoldingEnabled(bool enabled) {
	if (d->foldingEnabled == enabled) {
		return;
	}

	d->foldingEnabled = enabled;
	if (!enabled) {
		d->foldGeneration++;
		if (d->foldCancel) {
			d->foldCancel->store(true);
		}
		d->foldBlocks.clear();
		d->foldedStarts.clear();
		d->foldIndex = PagedFoldIndex();
		d->foldEditLine = -1;
		d->foldLineDelta = 0;
	}
	else {
		d->scheduleFoldScan();
	}

	d->updateScrollBars();
	viewport()->update();
	emit foldingEnabledChanged(enabled);
}

bool PagedTextEditor::isNestedFoldingEnabled() const {
	return d->nestedFolding;
}

bool PagedTextEditor::isEmbeddedFoldingEnabled() const {
	return d->embeddedFolding;
}

void PagedTextEditor::setEmbeddedFoldingEnabled(bool enabled) {
	if (d->embeddedFolding == enabled) {
		return;
	}
	d->embeddedFolding = enabled;
	if (d->foldingEnabled) {
		d->startFoldScan();
	}
}

bool PagedTextEditor::isBlockHighlightEnabled() const {
	return d->blockHighlight;
}

void PagedTextEditor::setBlockHighlightEnabled(bool enabled) {
	if (d->blockHighlight == enabled) {
		return;
	}
	d->blockHighlight = enabled;
	viewport()->update();
}

void PagedTextEditor::setFoldTheme(const FoldTheme& theme) {
	d->foldTheme = theme;
	viewport()->update();
}

void PagedTextEditor::setNestedFoldingEnabled(bool enabled) {
	if (d->nestedFolding == enabled) {
		return;
	}

	d->nestedFolding = enabled;
	if (d->foldingEnabled) {
		d->foldBlocks = enabled
			? d->foldIndex.ranges : collapseNestedRanges(d->foldIndex.ranges);
		QSet<int> starts;
		for (const PagedFoldRange& block : d->foldBlocks) {
			if (d->foldedStarts.contains(block.startLine)) {
				starts.insert(block.startLine);
			}
		}
		d->foldedStarts = starts;
		d->updateScrollBars();
		viewport()->update();
	}
}

QVector<QPair<int, int>> PagedTextEditor::foldableBlocks() const {
	QVector<QPair<int, int>> result;
	for (const PagedFoldRange& block : d->foldBlocks) {
		result.append(qMakePair(block.startLine, block.endLine));
	}
	return result;
}

QString PagedTextEditor::blockLanguage(int startLine) const {
	for (const PagedFoldRange& block : d->foldBlocks) {
		if (block.startLine == startLine) {
			return block.language;
		}
	}
	return QString();
}

bool PagedTextEditor::toggleFold(int startLine, bool anchorBottom) {
	PagedFoldRange range;
	if (!d->foldRangeAtStart(startLine, range)) {
		return false;
	}

	// Сворачивание меняет число видимых строк, а полоса прокрутки хранит
	// номер экранной строки. Для кнопки на начале блока держим верхнюю
	// строку, для кнопки на закрывающем блоке — нижнюю часть текста.
	const int topLogical = d->logicalForDisplay(verticalScrollBar()->value());
	const int topOffset = d->rowOffsetPx;
	// Для нижней кнопки важно положение закрывающей строки на экране, а не
	// разница логических номеров: выше могли быть свёрнуты другие блоки.
	const int anchorRow = anchorBottom
		? qMax(0, d->displayForLogical(range.endLine)
			- verticalScrollBar()->value())
		: 0;

	if (d->foldedStarts.contains(startLine)) {
		d->foldedStarts.remove(startLine);
	}
	else {
		d->foldedStarts.insert(startLine);
		// Курсор не должен остаться в скрытой части блока.
		if (d->isHidden(d->cursorLine)) {
			setCursorPosition(range.startLine, d->cursorColumn, false);
		}
		for (int index = d->extraCursors.size() - 1; index >= 0; index--) {
			if (d->isHidden(d->extraCursors.at(index).line)) {
				d->extraCursors.removeAt(index);
			}
		}
	}

	d->updateScrollBars();
	{
		const QSignalBlocker blocker(verticalScrollBar());
		const int target = anchorBottom
			? qMax(0, d->displayForLogical(range.startLine) - anchorRow)
			: d->displayForLogical(topLogical);
		verticalScrollBar()->setValue(target);
		d->rowOffsetPx = topOffset;
	}
	// Курсор намеренно не «подтягиваем»: иначе прокрутка ушла бы к нему,
	// хотя пользователь нажимал кнопку в другой части видимой области.
	viewport()->update();
	return true;
}

bool PagedTextEditor::unfoldAll() {
	if (d->foldedStarts.isEmpty()) {
		return false;
	}

	const int topLogical = d->logicalForDisplay(verticalScrollBar()->value());
	const int topOffset = d->rowOffsetPx;
	d->foldedStarts.clear();
	d->updateScrollBars();
	{
		const QSignalBlocker blocker(verticalScrollBar());
		verticalScrollBar()->setValue(d->displayForLogical(topLogical));
		d->rowOffsetPx = topOffset;
	}
	viewport()->update();
	return true;
}

void PagedTextEditor::showBlockMenu(int startLine, int endLine) {
	QMenu menu(this);
	auto* open = menu.addMenu(tr("Редактировать блок"));
	auto* withMarkers = open->addAction(tr("Весь блок"));
	auto* withoutMarkers = open->addAction(tr("Только вложение"));
	connect(withMarkers, &QAction::triggered, this,
		[this, startLine, endLine] {
			emit openBlockRequested(startLine, endLine, true);
		});
	connect(withoutMarkers, &QAction::triggered, this,
		[this, startLine, endLine] {
			emit openBlockRequested(startLine, endLine, false);
		});

	auto* copy = menu.addMenu(tr("Копировать в буфер обмена"));
	auto* copyWithMarkers = copy->addAction(tr("Весь блок"));
	copyWithMarkers->setObjectName(QStringLiteral("PagedBlockCopyAllAction"));
	auto* copyWithoutMarkers = copy->addAction(tr("Только вложение"));
	copyWithoutMarkers->setObjectName(QStringLiteral("PagedBlockCopyInnerAction"));
	const auto copyBlock = [this, startLine, endLine](bool includeMarkers) {
		const int first = includeMarkers ? startLine : startLine + 1;
		const int last = includeMarkers ? endLine : endLine - 1;
		if (first > last) {
			return;
		}
		QStringList lines;
		for (int line = first; line <= last; line++) {
			lines.append(d->lineAt(line));
		}
		QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
	};
	connect(copyWithMarkers, &QAction::triggered, this,
		[copyBlock] { copyBlock(true); });
	connect(copyWithoutMarkers, &QAction::triggered, this,
		[copyBlock] { copyBlock(false); });
	menu.exec(QCursor::pos());
}

bool PagedTextEditor::lineNumbersVisible() const {
	return d->showLineNumbers;
}

void PagedTextEditor::setLineNumbersVisible(bool visible) {
	if (d->showLineNumbers == visible) {
		return;
	}

	const int first = verticalScrollBar()->value();
	d->showLineNumbers = visible;
	d->updateScrollBars();
	verticalScrollBar()->setValue(qMin(first, verticalScrollBar()->maximum()));
	viewport()->update();
	emit lineNumbersVisibleChanged(visible);
}

bool PagedTextEditor::isCursorLineHighlightEnabled() const {
	return d->cursorLineHighlightEnabled;
}

void PagedTextEditor::setCursorLineHighlightEnabled(bool enabled) {
	if (d->cursorLineHighlightEnabled == enabled) {
		return;
	}

	d->cursorLineHighlightEnabled = enabled;
	viewport()->update();
	emit cursorLineHighlightEnabledChanged(enabled);
}

int PagedTextEditor::tabWidth() const {
	return d->tabWidth;
}

void PagedTextEditor::setTabWidth(int spaces) {
	const int width = Extensions::TextEdit::normalizedTabWidth(spaces);
	if (d->tabWidth == width) {
		return;
	}

	d->tabWidth = width;
	d->updateScrollBars();
	viewport()->update();
}

Extensions::TextEdit::TabMode PagedTextEditor::tabMode() const {
	return d->tabMode;
}

void PagedTextEditor::setTabMode(Extensions::TextEdit::TabMode mode) {
	d->tabMode = mode;
}

Extensions::TextEdit::TabMode PagedTextEditor::saveTabMode() const {
	return d->saveTabMode;
}

void PagedTextEditor::setSaveTabMode(Extensions::TextEdit::TabMode mode) {
	d->saveTabMode = mode;
}

const ITextNavigationStrategy* PagedTextEditor::navigationStrategy() const {
	return d->navigation;
}

void PagedTextEditor::setNavigationStrategy(const ITextNavigationStrategy* strategy) {
	d->navigation = strategy;
}

void PagedTextEditor::setSearchQuery(const QString& query) {
	d->startSearch(query, true);
}

void PagedTextEditor::setSearchCaseSensitive(bool enabled) {
	if (d->searchCaseSensitive == enabled) {
		return;
	}

	d->searchCaseSensitive = enabled;
	if (!d->searchText.isEmpty()) {
		d->startSearch(d->searchText, true);
	}
}

bool PagedTextEditor::searchCaseSensitive() const {
	return d->searchCaseSensitive;
}

QString PagedTextEditor::searchQuery() const {
	return d->searchText;
}

int PagedTextEditor::searchMatchCount() const {
	return d->searchTotal;
}

int PagedTextEditor::currentSearchIndex() const {
	return d->searchCurrent;
}

bool PagedTextEditor::isSearching() const {
	return d->searching;
}

const QVector<PagedSearchMatch>& PagedTextEditor::searchMatches() const {
	return d->searchMatches;
}

bool PagedTextEditor::activateSearchMatch(int index) {
	if (index < 0 || index >= d->searchMatches.size()) {
		return false;
	}

	d->selectMatch(index);
	return true;
}

bool PagedTextEditor::replaceSearchMatch(int index, const QString& replacement) {
	if (!d->canWrite() || index < 0 || index >= d->searchMatches.size()) {
		return false;
	}

	const PagedSearchMatch match = d->searchMatches.at(index);
	if (match.line < 0 || match.start < 0 || match.length <= 0) {
		return false;
	}

	return d->replaceRange(match.line, match.start, match.line,
		match.start + match.length, replacement, 0);
}

int PagedTextEditor::replaceAllSearchMatches(const QString& query,
	const QString& replacement) {
	if (!d->canWrite() || query.isEmpty() || d->searchText != query) {
		return 0;
	}

	// Снимок совпадений: правка очищает и пересчитывает список поиска.
	const QVector<PagedSearchMatch> matches = d->searchMatches;
	QVector<PagedTextEditor::Private::EditRange> edits;
	edits.reserve(matches.size());
	for (const PagedSearchMatch& match : matches) {
		if (match.line < 0 || match.start < 0 || match.length <= 0) {
			continue;
		}
		edits.append({ match.line, match.start, match.line,
			match.start + match.length, replacement });
	}
	if (edits.isEmpty()) {
		return 0;
	}

	// Вся замена — одна запись истории: applyEdits() снимает страницы один
	// раз и применяет все диапазоны за один проход. Иначе undo отменял бы
	// замену по одному совпадению.
	const PagedSearchMatch& first = matches.first();
	int caretLine = first.line;
	int caretColumn = first.start;
	for (const QChar ch : replacement) {
		if (ch == QLatin1Char('\n')) {
			caretLine++;
			caretColumn = 0;
		}
		else {
			caretColumn++;
		}
	}
	PagedCursorState caret;
	caret.line = caretLine;
	caret.column = caretColumn;
	caret.anchorLine = caretLine;
	caret.anchorColumn = caretColumn;

	const int replaced = edits.size();
	if (!d->applyEdits(edits, { caret }, 0)) {
		return 0;
	}

	d->startSearch(query, false);
	return replaced;
}

void PagedTextEditor::searchNext() {
	if (d->searchMatches.isEmpty()) {
		return;
	}

	int index = -1;
	const auto isInsideCurrent = [this] {
		if (!d->searchSelectionActive
			|| d->searchCurrent < 0 || d->searchCurrent >= d->searchMatches.size()) {
			return false;
		}
		const auto& match = d->searchMatches.at(d->searchCurrent);
		return d->cursorLine == match.line
			&& d->cursorColumn >= match.start
			&& d->cursorColumn < match.start + match.length;
	};

	if (isInsideCurrent()) {
		index = (d->searchCurrent + 1) % d->searchMatches.size();
	}
	else {
		for (int i = 0; i < d->searchMatches.size(); i++) {
			const auto& match = d->searchMatches.at(i);
			if (match.line > d->cursorLine
				|| (match.line == d->cursorLine
					&& match.start >= d->cursorColumn)) {
				index = i;
				break;
			}
		}
		if (index < 0) {
			index = 0;
		}
	}

	d->selectMatch(index);
}

void PagedTextEditor::searchPrevious() {
	if (d->searchMatches.isEmpty()) {
		return;
	}

	int index = -1;
	const auto isInsideCurrent = [this] {
		if (!d->searchSelectionActive
			|| d->searchCurrent < 0 || d->searchCurrent >= d->searchMatches.size()) {
			return false;
		}
		const auto& match = d->searchMatches.at(d->searchCurrent);
		return d->cursorLine == match.line
			&& d->cursorColumn >= match.start
			&& d->cursorColumn < match.start + match.length;
	};

	if (isInsideCurrent()) {
		index = (d->searchCurrent - 1 + d->searchMatches.size())
			% d->searchMatches.size();
	}
	else {
		for (int i = 0; i < d->searchMatches.size(); i++) {
			const auto& match = d->searchMatches.at(i);
			if (match.line < d->cursorLine
				|| (match.line == d->cursorLine
					&& match.start < d->cursorColumn)) {
				index = i;
			}
			else {
				break;
			}
		}
		if (index < 0) {
			index = d->searchMatches.size() - 1;
		}
	}

	d->selectMatch(index);
}

bool PagedTextEditor::event(QEvent* event) {
	// Tab и Shift+Tab не должны уводить фокус на другой виджет: это отступ в
	// тексте. QWidget::event() сам обрабатывает Tab/Backtab сменой фокуса и до
	// keyPressEvent не доходит, поэтому клавишу перехватываем здесь. Shift+Tab
	// приходит как Key_Backtab (иногда без ShiftModifier).
	if (event->type() == QEvent::KeyPress && d->ready && !d->readOnly) {
		auto* key = static_cast<QKeyEvent*>(event);
		const bool tab = key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab;
		if (tab && (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier
				| Qt::MetaModifier)) == 0) {
			keyPressEvent(key);
			return true;
		}
	}

	return QAbstractScrollArea::event(event);
}

void PagedTextEditor::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	QPainter painter(viewport());
	if (d->indexing) {
		painter.fillRect(viewport()->rect(), palette().base());
		painter.setPen(palette().text().color());
		painter.drawText(viewport()->rect(), Qt::AlignCenter,
			tr("Индексация файла…"));
		return;
	}

	if (!d->ready) {
		painter.fillRect(viewport()->rect(), palette().base());
		painter.setPen(palette().placeholderText().color());
		painter.drawText(viewport()->rect().adjusted(8, 8, -8, -8),
			Qt::AlignLeft | Qt::AlignTop, d->error);
		return;
	}

	PagedTextPaintModel model;
	model.viewport = viewport()->rect();
	model.palette = palette();
	model.font = font();
	model.firstLine = d->logicalForDisplay(verticalScrollBar()->value());
	model.lineCount = d->lines;
	model.horizontalScroll = d->wrapLines ? 0 : horizontalScrollBar()->value();
	model.rowOffsetPx = d->rowOffsetPx;
	model.gutterWidth = d->gutterWidth();
	model.foldGutterWidth = d->foldGutterWidth();
	model.foldGutterOffset = d->foldGutterLeft();
	model.markStripWidth = kMarkStripWidth;
	model.markStripLeft = d->markStripLeft();
	model.tabWidth = d->tabWidth;
	model.wrapped = d->wrapLines;
	model.lineNumbers = d->showLineNumbers;
	model.hasFocus = hasFocus();
	model.highlightCursorLines = d->cursorLineHighlightEnabled;
	model.foldTheme = d->foldTheme;
	model.placeholder = d->placeholder;
	if (d->blockHighlight && d->foldingEnabled && d->extraCursors.isEmpty()) {
		int bestStart = -1;
		int bestEnd = -1;
		for (const PagedFoldRange& block : d->foldBlocks) {
			if (d->cursorLine < block.startLine || d->cursorLine > block.endLine) {
				continue;
			}
			if (block.startLine > bestStart
				|| (block.startLine == bestStart && block.endLine < bestEnd)) {
				bestStart = block.startLine;
				bestEnd = block.endLine;
			}
		}
		model.blockHighlightStart = bestStart;
		model.blockHighlightEnd = bestEnd;
	}
	d->paintCursors(model);
	model.token = d->selectedToken();
	model.searchMatches = &d->searchMatches;
	model.currentSearch = d->searchCurrent;
	model.rawLine = [this](int line) { return d->lineAt(line); };
	model.displayLine = [this](int line) { return d->visibleText(line); };
	model.highlightSpans = [this](int line) {
		if (!d->highlightingEnabled) {
			return QVector<PagedTextSpan>();
		}
		return d->highlighter.spansForLine(line, d->visibleText(line));
	};
	model.nextLine = [this](int line) { return d->nextVisibleLine(line); };
	model.foldMarker = [this](int line) {
		PagedFoldMarker marker;
		if (!d->foldingEnabled) {
			return marker;
		}

		PagedFoldRange range;
		if (d->foldRangeAtStart(line, range)) {
			marker.valid = true;
			marker.start = true;
			marker.folded = d->foldedStarts.contains(line);
		}
		for (const PagedFoldRange& block : d->foldBlocks) {
			if (block.endLine == line) {
				marker.valid = true;
				marker.end = true;
				break;
			}
		}
		return marker;
	};

	PagedTextRenderer::paint(painter, model);
}

void PagedTextEditor::resizeEvent(QResizeEvent* event) {
	QAbstractScrollArea::resizeEvent(event);
	updateViewportMargins();
	d->updateScrollBars();
}

void PagedTextEditor::updateViewportMargins() {
	if (d->applyingViewportMargins) {
		return;
	}

	const QMargins margins = d->marginsForWidth(width());
	if (margins == d->appliedViewportMargins) {
		return;
	}

	d->appliedViewportMargins = margins;
	d->applyingViewportMargins = true;
	setViewportMargins(margins.left(), margins.top(), margins.right(), margins.bottom());
	d->applyingViewportMargins = false;
	d->updateScrollBars();
	viewport()->update();
}

void PagedTextEditor::scrollContentsBy(int dx, int dy) {
	Q_UNUSED(dx);
	Q_UNUSED(dy);
	viewport()->update();
}

void PagedTextEditor::wheelEvent(QWheelEvent* event) {
	// Заморозка: ни масштаба, ни собственной прокрутки. Событие остаётся
	// необработанным, и Qt передаёт его родителю — прокручивается то, во
	// что вложен редактор (лента, карточка).
	if (d->frozen) {
		event->ignore();
		return;
	}

	if (event->modifiers() & Qt::ControlModifier) {
		const int delta = event->angleDelta().y();
		if (delta != 0) {
			setFontSize(qMax(1, fontSize() + (delta > 0 ? 1 : -1)));
		}
		event->accept();
		return;
	}

	QAbstractScrollArea::wheelEvent(event);
}

void PagedTextEditor::mousePressEvent(QMouseEvent* event) {
	// Выделение мышью выключено (встроенный редактор): щелчок не ставит
	// курсор и не забирает фокус — событие уходит владельцу, в ленте жест
	// ведёт карточка.
	if (!d->mouseSelectionEnabled) {
		event->ignore();
		return;
	}

	if (event->button() != Qt::LeftButton || !d->ready) {
		QAbstractScrollArea::mousePressEvent(event);
		return;
	}

	setFocus(Qt::MouseFocusReason);
	const int gutter = d->gutterWidth();
	const int clickX = int(event->position().x());
	const int clickY = int(event->position().y());
	const bool alt = (event->modifiers() & Qt::AltModifier) != 0;

	// Отдельная линейка кнопок блоков правее номеров строк.
	const int foldWidth = d->foldGutterWidth();
	const int foldLeft = d->foldGutterLeft();
	if (foldWidth > 0 && clickX >= foldLeft && clickX < foldLeft + foldWidth) {
		const int relative = clickX - foldLeft;
		const int line = d->logicalLineAtY(clickY);
		PagedFoldRange range;
		if (d->foldRangeAtStart(line, range)) {
			if (relative >= foldWidth / 2) {
				toggleFold(line);
				event->accept();
				return;
			}
			// Меню доступно и у свёрнутого блока: его также можно открыть
			// в отдельном редакторе и исправить.
			showBlockMenu(range.startLine, range.endLine);
			event->accept();
			return;
		}

		for (const PagedFoldRange& block : d->foldBlocks) {
			if (block.endLine == line && relative >= foldWidth / 2) {
				toggleFold(block.startLine, true);
				event->accept();
				return;
			}
		}
	}
	const bool shift = (event->modifiers() & Qt::ShiftModifier) != 0;
	const bool control = (event->modifiers() & Qt::ControlModifier) != 0;

	// Полоса номеров строк: щелчок выделяет строку целиком, протягивание —
	// диапазон строк; Shift тянет выделение от курсора, Ctrl добавляет строку
	// к набору курсоров.
	if (clickX < gutter && !alt) {
		d->beginGutterSelection(d->logicalLineAtY(clickY), shift, control);
		event->accept();
		return;
	}

	int line = 0;
	int column = 0;
	if (!d->positionAt(clickX, clickY, line, column)) {
		// Щелчок ниже последней строки (пустое место под текстом) ставит
		// курсор в конец последней строки, как в обычном редакторе.
		if (clickY >= 0) {
			const int lastLine = d->logicalLineAtY(clickY);
			setCursorPosition(lastLine, d->lineAt(lastLine).size(), shift);
		}
		event->accept();
		return;
	}

	// Alt+клик добавляет или убирает курсор: на строке не больше одного.
	if (alt && shift) {
		d->beginBlockSelection(line, column);
		event->accept();
		return;
	}
	if (alt) {
		d->selecting = false;
		d->toggleCursorAt(line, column);
		event->accept();
		return;
	}

	if (shift) {
		// Обычное выделение — у основного курсора; дополнительные убираем,
		// чтобы выделения не пересекались.
		d->clearExtraCursors();
		d->clearBlockState();
		setCursorPosition(line, column, true);
	}
	else {
		d->selecting = true;
		setCursorPosition(line, column, false);
	}
	event->accept();
}

void PagedTextEditor::mouseMoveEvent(QMouseEvent* event) {
	// Выделение мышью выключено: событие уходит владельцу.
	if (!d->mouseSelectionEnabled) {
		event->ignore();
		return;
	}

	if (!d->ready) {
		QAbstractScrollArea::mouseMoveEvent(event);
		return;
	}

	// Над нарисованными кнопками блока — указатель, иначе обычная палочка.
	const bool selecting = d->selecting || d->blockSelecting || d->gutterSelecting;
	const bool overFoldButton = !selecting
		&& d->foldButtonAt(int(event->position().x()), int(event->position().y()));
	viewport()->setCursor(overFoldButton
		? Qt::PointingHandCursor : Qt::IBeamCursor);

	// Протягивание по полосе номеров строк: номер строки определяется по Y,
	// горизонтальная координата не важна, поэтому тянем даже за полосу.
	if (d->gutterSelecting) {
		const int y = int(event->position().y());
		if (d->selectionAutoScrollEnabled) {
			if (y < 0 && verticalScrollBar()->value() > 0) {
				verticalScrollBar()->setValue(verticalScrollBar()->value() - 1);
			}
			else if (y > viewport()->height()) {
				verticalScrollBar()->setValue(verticalScrollBar()->value() + 1);
			}
		}

		const int clampedY = qBound(0, y, qMax(0, viewport()->height() - 1));
		d->updateGutterSelection(d->logicalLineAtY(clampedY));
		event->accept();
		return;
	}

	int line = 0;
	int column = 0;
	if (!d->positionAt(int(event->position().x()), int(event->position().y()),
		line, column)) {
		QAbstractScrollArea::mouseMoveEvent(event);
		return;
	}

	// Прямоугольное выделение Shift+Alt тянется мышью.
	if (d->blockSelecting) {
		d->updateBlockSelection(line, column);
		event->accept();
		return;
	}

	if (!d->selecting) {
		QAbstractScrollArea::mouseMoveEvent(event);
		return;
	}

	// Автопрокрутка при протяжке за краем — отдельный режим: встроенному
	// редактору без своей полосы она не нужна и даже вредна, потому что
	// прокручивается вложивший его виджет, а не текст.
	if (d->selectionAutoScrollEnabled) {
		if (event->position().y() < 0 && verticalScrollBar()->value() > 0) {
			verticalScrollBar()->setValue(verticalScrollBar()->value() - 1);
		}
		else if (event->position().y() > viewport()->height()) {
			verticalScrollBar()->setValue(verticalScrollBar()->value() + 1);
		}

		setCursorPosition(line, column, true);
	}
	else {
		// Без автопрокрутки вид остаётся на месте, но курсор уходит
		// туда, куда его ведут: `setCursorPosition` трогает прокрутку
		// через `ensureCursorVisible`, поэтому ставим состояние сами.
		d->cursorLine = line;
		d->cursorColumn = column;
		d->updateCurrentForCursor();
		viewport()->update();
		emit cursorPositionChanged(line, column);
	}

	event->accept();
}

void PagedTextEditor::leaveEvent(QEvent* event) {
	// Указатель над кнопкой не должен «залипать» после выхода из редактора.
	if (viewport()) {
		viewport()->setCursor(Qt::IBeamCursor);
	}
	QAbstractScrollArea::leaveEvent(event);
}

void PagedTextEditor::mouseReleaseEvent(QMouseEvent* event) {
	// Выделения мышью не было — событие отдаём владельцу.
	if (!d->mouseSelectionEnabled) {
		event->ignore();
		return;
	}

	d->selecting = false;
	d->blockSelecting = false;
	d->gutterSelecting = false;
	d->gutterCursors.clear();
	QAbstractScrollArea::mouseReleaseEvent(event);
}

void PagedTextEditor::mouseDoubleClickEvent(QMouseEvent* event) {
	// Выделение мышью выключено — событие уходит владельцу.
	if (!d->mouseSelectionEnabled) {
		event->ignore();
		return;
	}

	if (event->button() != Qt::LeftButton || !d->ready) {
		QAbstractScrollArea::mouseDoubleClickEvent(event);
		return;
	}

	// Двойной щелчок по полосе номеров строк — то же выделение строки(строк),
	// что и одиночный: слово под курсором здесь не ищется.
	if (int(event->position().x()) < d->gutterWidth()) {
		const bool shift = (event->modifiers() & Qt::ShiftModifier) != 0;
		const bool control = (event->modifiers() & Qt::ControlModifier) != 0;
		d->beginGutterSelection(d->logicalLineAtY(int(event->position().y())),
			shift, control);
		event->accept();
		return;
	}

	const auto isWord = [](QChar character) {
		return character.isLetterOrNumber() || character == QLatin1Char('_');
	};

	int line = 0;
	int column = 0;
	if (!d->positionAt(int(event->position().x()), int(event->position().y()),
		line, column)) {
		event->accept();
		return;
	}
	QString text = d->lineAt(line);
	int start = qMin(column, text.size());
	int end = start;

	while (start > 0 && isWord(text.at(start - 1))) {
		start--;
	}
	while (end < text.size() && isWord(text.at(end))) {
		end++;
	}

	if (start != end) {
		d->clearExtraCursors();
		d->clearBlockState();
		d->anchorLine = line;
		d->anchorColumn = end;
		d->cursorLine = line;
		d->cursorColumn = start;
		d->searchSelectionActive = false;
		d->updateCurrentForCursor();
		emit cursorPositionChanged(line, start);
		viewport()->update();
	}
	event->accept();
}

void PagedTextEditor::keyPressEvent(QKeyEvent* event) {
	if (!d->ready) {
		QAbstractScrollArea::keyPressEvent(event);
		return;
	}

	// Заморозка: клавиши не двигают ни курсор, ни прокрутку. Копирование и
	// выделение всего остаются — они состояние не меняют.
	if (d->frozen && !event->matches(QKeySequence::Copy)
		&& !event->matches(QKeySequence::SelectAll)) {
		event->ignore();
		return;
	}

	const bool shift = (event->modifiers() & Qt::ShiftModifier) != 0;
	const bool control = (event->modifiers() & Qt::ControlModifier) != 0;
	const bool alt = (event->modifiers() & Qt::AltModifier) != 0;
	const int lineLength = d->lineAt(d->cursorLine).size();
	const int pageStep = qMax(1,
		viewport()->height() / qMax(1, d->lineHeight()) - 1);

	if (event->matches(QKeySequence::Find)) {
		// Панель поиска принадлежит документу: редактор только сообщает
		// о нажатии, чтобы Ctrl+F работал и без фокуса на ленте.
		emit findRequested();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::Undo)) {
		undo();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::Redo)) {
		redo();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::Cut)) {
		cut();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::Copy)) {
		copy();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::Paste)) {
		paste();
		event->accept();
		return;
	}

	if (event->matches(QKeySequence::SelectAll)) {
		selectAll();
		event->accept();
		return;
	}

	// Ctrl+D — дублировать выделенные строки ниже, а иначе выделение справа.
	// Ctrl+L — удалить строки, не трогая буфер обмена.
	if (control && !alt) {
		if (event->key() == Qt::Key_D) {
			d->duplicateSelection();
			event->accept();
			return;
		}
		if (event->key() == Qt::Key_L) {
			d->deleteLines();
			event->accept();
			return;
		}
	}

	// Alt+Up/Down — перемещение строк под курсорами; Alt+Shift+Up/Down —
	// прямоугольное выделение (ветка ниже).
	if (alt && !shift && !control
		&& (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
		d->moveLinesBy(event->key() == Qt::Key_Up ? -1 : 1);
		event->accept();
		return;
	}

	// Ctrl+Left/Right — переход по токенам, Ctrl+Up/Down — прокрутка на
	// строку без перемещения курсора, Ctrl+Enter — строка выше текущей.
	if (control && !alt) {
		switch (event->key()) {
		case Qt::Key_Left:
			d->moveCursorsByToken(-1, shift);
			event->accept();
			return;
		case Qt::Key_Right:
			d->moveCursorsByToken(1, shift);
			event->accept();
			return;
		case Qt::Key_Backspace:
			d->deleteByToken(-1);
			event->accept();
			return;
		case Qt::Key_Delete:
			d->deleteByToken(1);
			event->accept();
			return;
		case Qt::Key_Up:
			d->scrollViewportByLine(-1);
			event->accept();
			return;
		case Qt::Key_Down:
			d->scrollViewportByLine(1);
			event->accept();
			return;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			d->insertLineAbove();
			event->accept();
			return;
		default:
			break;
		}
	}

	// Shift+Alt + стрелки — прямоугольное выделение от верхнего курсора.
	if (shift && alt) {
		if (d->handleBlockKey(event->key(), pageStep)) {
			event->accept();
			return;
		}
	}

	// Tab / Shift+Tab. Настоящий Shift+Tab приходит как Key_Backtab (на части
	// платформ — без ShiftModifier в модификаторах), поэтому смотрим и клавишу.
	if (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) {
		const bool unindent = shift || event->key() == Qt::Key_Backtab;
		// Строки, выделенные целиком, сдвигаются отступом: Tab добавляет
		// ведущий '\t', Shift+Tab убирает уже стоящий (если он есть).
		if (d->hasLineWiseSelection()) {
			d->indentLines(unindent);
		}
		else if (!unindent) {
			insertText(Extensions::TextEdit::indentText(d->tabWidth, d->tabMode));
		}
		event->accept();
		return;
	}

	switch (event->key()) {
	case Qt::Key_Backspace:
		d->backspace();
		event->accept();
		return;
	case Qt::Key_Delete:
		d->deleteForward();
		event->accept();
		return;
	case Qt::Key_Return:
	case Qt::Key_Enter:
		d->insertNewLineWithIndent();
		event->accept();
		return;
	default:
		break;
	}

	// Обычный ввод текста: раскладка уже преобразовала нажатие в символ.
	const QString typed = event->text();
	if (!typed.isEmpty() && typed.at(0).isPrint()
		&& !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
		insertText(typed);
		event->accept();
		return;
	}

	// Многокурсорный режим: стрелки двигают все курсоры.
	if (!d->extraCursors.isEmpty()) {
		switch (event->key()) {
		case Qt::Key_Up:
			d->moveAllCursorsByLine(-1, shift, false);
			return;
		case Qt::Key_Down:
			d->moveAllCursorsByLine(1, shift, false);
			return;
		case Qt::Key_PageUp:
			d->moveAllCursorsByLine(-1, shift, true);
			return;
		case Qt::Key_PageDown:
			d->moveAllCursorsByLine(1, shift, true);
			return;
		case Qt::Key_Left:
			d->moveAllCursorsByColumn(-1, shift);
			return;
		case Qt::Key_Right:
			d->moveAllCursorsByColumn(1, shift);
			return;
		case Qt::Key_Home:
			d->moveAllCursorsToColumn(false, shift);
			return;
		case Qt::Key_End:
			d->moveAllCursorsToColumn(true, shift);
			return;
		default:
			break;
		}
	}

	switch (event->key()) {
	case Qt::Key_Up:
		d->moveCursorVertically(-1, shift);
		return;
	case Qt::Key_Down:
		d->moveCursorVertically(1, shift);
		return;
	case Qt::Key_PageUp:
		setCursorPosition(d->cursorLine - pageStep, d->cursorColumn, shift);
		return;
	case Qt::Key_PageDown:
		setCursorPosition(d->cursorLine + pageStep, d->cursorColumn, shift);
		return;
	case Qt::Key_Left:
		if (d->cursorColumn > 0) {
			setCursorPosition(d->cursorLine, d->cursorColumn - 1, shift);
		}
		else if (d->cursorLine > 0) {
			const int previous = d->lineAt(d->cursorLine - 1).size();
			setCursorPosition(d->cursorLine - 1, previous, shift);
		}
		return;
	case Qt::Key_Right:
		if (d->cursorColumn < lineLength) {
			setCursorPosition(d->cursorLine, d->cursorColumn + 1, shift);
		}
		else if (d->cursorLine + 1 < d->lines) {
			setCursorPosition(d->cursorLine + 1, 0, shift);
		}
		return;
	case Qt::Key_Home:
		setCursorPosition(control ? 0 : d->cursorLine, 0, shift);
		return;
	case Qt::Key_End:
		setCursorPosition(control ? qMax(0, d->lines - 1) : d->cursorLine,
			control ? d->lineAt(qMax(0, d->lines - 1)).size() : lineLength, shift);
		return;
	default:
		break;
	}

	QAbstractScrollArea::keyPressEvent(event);
}

void PagedTextEditor::inputMethodEvent(QInputMethodEvent* event) {
	if (!d->canEdit() || event->commitString().isEmpty()) {
		QAbstractScrollArea::inputMethodEvent(event);
		return;
	}

	insertText(event->commitString());
	event->accept();
}

void PagedTextEditor::contextMenuEvent(QContextMenuEvent* event) {
	QMenu menu(this);
	QAction* undoAction = menu.addAction(tr("Отменить"));
	undoAction->setEnabled(canUndo() && !isReadOnly());
	QAction* redoAction = menu.addAction(tr("Повторить"));
	redoAction->setEnabled(canRedo() && !isReadOnly());
	menu.addSeparator();
	QAction* cutAction = menu.addAction(tr("Вырезать"));
	cutAction->setEnabled(!isReadOnly() && d->hasSelection());
	QAction* copyAction = menu.addAction(tr("Копировать"));
	copyAction->setEnabled(d->ready);
	QAction* pasteAction = menu.addAction(tr("Вставить"));
	pasteAction->setEnabled(!isReadOnly() && !QGuiApplication::clipboard()->text().isEmpty());
	menu.addSeparator();
	QAction* selectAllAction = menu.addAction(tr("Выделить всё"));
	selectAllAction->setEnabled(d->ready);

	QAction* chosen = menu.exec(event->globalPos());
	if (chosen == undoAction) {
		undo();
	}
	else if (chosen == redoAction) {
		redo();
	}
	else if (chosen == cutAction) {
		cut();
	}
	else if (chosen == copyAction) {
		copy();
	}
	else if (chosen == pasteAction) {
		paste();
	}
	else if (chosen == selectAllAction) {
		selectAll();
	}
	event->accept();
}
