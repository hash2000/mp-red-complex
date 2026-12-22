#pragma once
#include "Libs/DataStream/paged_text/text_layout.h"
#include "Libs/DataStream/paged_text/paged_search.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_highlighter.h"
#include "Libs/BaseWidgets/editor/widgets/fold_theme.h"

#include <QFont>
#include <QHash>
#include <QPalette>
#include <QRect>
#include <QString>
#include <QVector>

#include <functional>

class QPainter;

/// Каретка одного курсора.
struct PagedTextCaret {
	int line = 0;
	int column = 0;
};

/// Выделение одного курсора (нормализованный диапазон).
struct PagedTextSelection {
	int startLine = 0;
	int startColumn = 0;
	int endLine = 0;
	int endColumn = 0;
};

/// Кнопки блока текста в левой колонке.
struct PagedFoldMarker {
	bool valid = false;
	bool folded = false;
	bool start = false;
	bool end = false;
};

/// Всё, что нужно для отрисовки видимой области paged-редактора.
struct PagedTextPaintModel {
	QRect viewport;
	QPalette palette;
	QFont font;
	int firstLine = 0;
	int lineCount = 0;
	int horizontalScroll = 0;
	int rowOffsetPx = 0;
	int gutterWidth = 0;
	/// Ширина левой полосы отметок (курсоры, выделенное слово, поиск).
	int markStripWidth = 0;
	/// Начало полосы отметок внутри gutter: сразу за номерами строк.
	int markStripLeft = 0;
	/// Ширина отдельной колонки кнопок блоков (правее номеров строк).
	int foldGutterWidth = 0;
	/// Начало колонки кнопок блоков внутри gutter (за номерами строк и
	/// полосой отметок).
	int foldGutterOffset = 0;
	int tabWidth = TextLayout::kDefaultTabWidth;
	bool wrapped = false;
	bool lineNumbers = true;
	bool hasFocus = false;
	/// Подсвечивать строки, на которых стоят курсоры.
	bool highlightCursorLines = true;
	/// Цвета блоков и кнопок из темы.
	FoldTheme foldTheme;
	/// Границы блока, в котором стоит единственный курсор; -1 — нет блока.
	int blockHighlightStart = -1;
	int blockHighlightEnd = -1;

	/// Курсоры и выделения многокурсорного режима.
	QVector<PagedTextSelection> selections;
	QVector<PagedTextCaret> carets;

	QString token;
	/// Подсказка пустого документа (встроенный редактор без файла).
	QString placeholder;
	const QVector<PagedSearchMatch>* searchMatches = nullptr;
	int currentSearch = -1;

	std::function<QString(int)> rawLine;
	std::function<QString(int)> displayLine;
	std::function<QVector<PagedTextSpan>(int)> highlightSpans;
	/// Следующая видимая строка (свёрнутые блоки пропускаются).
	std::function<int(int)> nextLine;
	/// Кнопки блока для строки (меню, сворачивание, разворачивание).
	std::function<PagedFoldMarker(int)> foldMarker;
};

/// Отрисовка текста, выделения, поиска и gutter.
/// Не владеет состоянием и не знает о PagedTextEditor.
class PagedTextRenderer {
public:
	static void paint(QPainter& painter, const PagedTextPaintModel& model);
};
