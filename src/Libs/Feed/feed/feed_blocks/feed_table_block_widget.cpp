#include "Libs/Feed/feed/feed_blocks/feed_table_block_widget.h"

#include "Libs/Feed/feed/feed_blocks/feed_block_utils.h"

#include <QFontMetrics>
#include <QHeaderView>
#include <QPainter>
#include <QResizeEvent>
#include <QTableWidget>

namespace Feed {
namespace {

int rowCountOf(const Markdown::TableBlock& content) {
	return 1 + content.rows.size();
}

/// Содержимое строки таблицы: строка 0 — шапка, дальше строки данных.
/// Шапка живёт в `QHeaderView`, поэтому выделение и копирование считают её
/// первой строкой общего текста блока.
QString rowText(const Markdown::TableBlock& content, int row) {
	if (row <= 0) {
		return content.headers.join(QStringLiteral(" | "));
	}

	const int index = row - 1;
	if (index >= content.rows.size()) {
		return QString();
	}

	return content.rows.at(index).join(QStringLiteral(" | "));
}

/// Строка таблицы markdown: `| a | b |`. Шапка — две строки: заголовок и
/// разделитель под ним.
QString rowMarkdown(const Markdown::TableBlock& content, int row) {
	if (row > 0) {
		return QStringLiteral("| %1 |").arg(rowText(content, row));
	}

	int columns = qMax(1, content.headers.size());
	for (const auto& cells : content.rows) {
		columns = qMax(columns, cells.size());
	}

	QStringList separators;
	for (int index = 0; index < columns; index++) {
		separators.append(QStringLiteral("---"));
	}

	return QStringLiteral("| %1 |\n| %2 |")
		.arg(rowText(content, 0), separators.join(QStringLiteral(" | ")));
}

/// Отступ ячейки от края столбца: столько же задаёт стиль шапки, и столько
/// же отдаётся тексту при переносе.
constexpr int kCellPadding = 4;

/// Ячейка строки `row` столбца `column`; пустая строка, если её нет.
/// Строка 0 — шапка, дальше строки данных.
QString cellText(const Markdown::TableBlock& content, int row, int column) {
	QStringList cells = content.headers;
	if (row > 0) {
		if (row - 1 >= content.rows.size()) {
			return QString();
		}

		cells = content.rows.at(row - 1);
	}

	if (column >= cells.size()) {
		return QString();
	}

	return cells.at(column);
}

/// Габариты таблицы при заданной ширине: ширины столбцов, высоты строк и
/// шапки. Считаются здесь, а не `QTableWidget`: тот меряет строки лениво,
/// и `heightForWidth` отдавал бы высоту до переноса текста.
struct Metrics {
	QVector<int> columns;
	QVector<int> rows;
	int header = 0;

	int height() const {
		int total = header;
		for (const int row : rows) {
			total += row;
		}
		return total;
	}
};

/// Таблица, которая сама заливает выделенные строки.
///
/// Стандартная подсветка не подходит: заливки ячеек и курсора здесь нет, а
/// готовый диапазон строк приходит от карточки.
class FeedTable : public QTableWidget {
public:
	using QTableWidget::QTableWidget;

	/// Первая и последняя выделенные строки данных включительно; `-1` —
	/// снять. Шапку подсвечивает отдельный `FeedHeader`.
	void setHighlightedRows(int first, int last, const QColor& color) {
		if (highlightedFirst == first && highlightedLast == last) {
			return;
		}

		highlightedFirst = first;
		highlightedLast = last;
		highlight = color;
		viewport()->update();
	}

protected:
	void paintEvent(QPaintEvent* event) override {
		// Заливка рисуется до ячеек: текст и линии сетки остаются поверх
		// неё, как в обычной таблице.
		if (highlightedFirst >= 0 && highlightedFirst <= highlightedLast) {
			QPainter painter(viewport());
			painter.setPen(Qt::NoPen);
			painter.setBrush(highlight);
			for (int row = highlightedFirst; row <= highlightedLast; row++) {
				painter.drawRect(0, rowViewportPosition(row),
					viewport()->width(), rowHeight(row));
			}
		}

		QTableWidget::paintEvent(event);
	}

private:
	int highlightedFirst = -1;
	int highlightedLast = -1;
	QColor highlight;
};

/// Шапка таблицы, которая умеет заливать себя цветом выделения: шапка — не
/// строка таблицы, а отдельный виджет, и подсветка строк её не задевает.
class FeedHeader : public QHeaderView {
public:
	explicit FeedHeader(QWidget* parent)
		: QHeaderView(Qt::Horizontal, parent) {}

	void setHighlighted(bool highlighted, const QColor& color) {
		if (this->highlighted == highlighted) {
			return;
		}

		this->highlighted = highlighted;
		highlight = color;
		viewport()->update();
	}

protected:
	void paintSection(QPainter* painter, const QRect& rect,
		int logicalIndex) const override {
		if (highlighted) {
			painter->fillRect(rect, highlight);
		}

		QHeaderView::paintSection(painter, rect, logicalIndex);
	}

private:
	bool highlighted = false;
	QColor highlight;
};

} // namespace

TableBlockWidget::TableBlockWidget(const Markdown::Block& block,
	const Markdown::TableBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	auto* grid = new FeedTable(this);
	grid->setObjectName(QStringLiteral("FeedTable"));
	grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
	// Ячейка — часть карточки, а не отдельный список: курсор и подсветка
	// строки выбивались бы из стиля дерева в соседних панелях. Выделение
	// строки рисует сама таблица по диапазону от карточки.
	grid->setSelectionMode(QAbstractItemView::NoSelection);
	grid->setFocusPolicy(Qt::NoFocus);
	grid->setWordWrap(true);
	grid->setAlternatingRowColors(false);
	grid->setFont(context.theme.textFont);
	grid->verticalHeader()->setVisible(false);
	grid->setHorizontalHeader(new FeedHeader(grid));
	grid->horizontalHeader()->setStretchLastSection(false);
	// Ширины столбцов считает блок: `ResizeToContents` тянет замер за собой
	// и расходится с высотой, которую карточка уже разложила.
	grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
	grid->setShowGrid(true);
	grid->setFrameShape(QFrame::NoFrame);
	// Оформление как у дерева: заливки нет, видны только линии сетки и
	// разделители шапки. Цвета берутся из темы ленты.
	grid->setStyleSheet(QStringLiteral(
		"QTableWidget#FeedTable { background:transparent; border:none;"
		" gridline-color:%1; }"
		"QTableWidget#FeedTable::item { background:transparent; border:none;"
		" padding:0px %2px; }"
		"QTableWidget#FeedTable QHeaderView { background:transparent;"
		" border:none; }"
		"QTableWidget#FeedTable QHeaderView::section {"
		" background:transparent; color:%3; border:none;"
		" border-right:1px solid %1; border-bottom:1px solid %1;"
		" padding:0px %2px; }"
		"QTableWidget#FeedTable QTableCornerButton::section {"
		" background:transparent; border:none; }")
		.arg(context.theme.tableGrid.name())
		.arg(kCellPadding)
		.arg(context.theme.mutedText.name()));

	// Число столбцов — максимум по заголовку и строкам: кривая таблица не
	// должна терять ячейки.
	int columns = content.headers.size();
	for (const auto& row : content.rows) {
		columns = qMax(columns, row.size());
	}
	columns = qMax(1, columns);

	grid->setColumnCount(columns);
	grid->setRowCount(content.rows.size());
	QStringList headers = content.headers;
	while (headers.size() < columns) {
		headers.append(QString());
	}
	grid->setHorizontalHeaderLabels(headers);

	for (int row = 0; row < content.rows.size(); row++) {
		const QStringList& cells = content.rows.at(row);
		for (int column = 0; column < columns; column++) {
			auto* item = new QTableWidgetItem(
				column < cells.size() ? cells.at(column) : QString());
			item->setFlags(Qt::ItemIsEnabled);
			item->setFont(context.theme.textFont);
			item->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
			grid->setItem(row, column, item);
		}
	}

	table = grid;
}

QVector<int> TableBlockWidget::columnWidths(int width) const {
	// Ширина столбца — его содержимое, пока сумма влезает; иначе столбцы
	// сжимаются пропорционально, а текст переносится по словам.
	const QFontMetrics metrics(table->font());
	const int count = qMax(1, table->columnCount());
	const int available = qMax(1, width - 2 * kCellPadding * count);

	QVector<int> natural(count, 0);
	for (int column = 0; column < count; column++) {
		int widest = 0;
		for (int row = 0; row < rowCountOf(content); row++) {
			widest = qMax(widest, metrics.horizontalAdvance(
				cellText(content, row, column)));
		}
		natural[column] = qMax(24, widest + 2 * kCellPadding);
	}

	int total = 0;
	for (const int value : natural) {
		total += value;
	}
	if (total <= available) {
		// Свободное место отдаётся последнему столбцу: таблица занимает всю
		// ширину блока и не оставляет полосу пустого места справа.
		natural.last() += available - total;
		return natural;
	}

	QVector<int> widths(count, 0);
	int used = 0;
	const int minimum = 32;
	for (int column = 0; column < count; column++) {
		const int share = qMax(minimum,
			available * natural.at(column) / qMax(1, total + 2 * kCellPadding));
		widths[column] = share;
		used += share;
	}

	// Остаток от округления отдаётся последнему столбцу: сумма ширин должна
	// совпадать с местом под таблицу.
	if (used < available) {
		widths.last() += available - used;
	}
	return widths;
}

int TableBlockWidget::rowHeight(int row, const QVector<int>& widths) const {
	const QFontMetrics metrics(table->font());
	int height = metrics.height();
	for (int column = 0; column < widths.size(); column++) {
		const int textWidth = qMax(8, widths.at(column) - 2 * kCellPadding);
		const QRect bounds = metrics.boundingRect(QRect(0, 0, textWidth, 1 << 20),
			Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
			cellText(content, row, column));
		height = qMax(height, bounds.height());
	}

	return height + 2 * 2;
}

int TableBlockWidget::headerHeight(const QVector<int>& widths) const {
	const QFontMetrics metrics(table->font());
	int height = metrics.height();
	for (int column = 0; column < widths.size() && column < content.headers.size();
		column++) {
		const int textWidth = qMax(8, widths.at(column) - 2 * kCellPadding);
		const QRect bounds = metrics.boundingRect(QRect(0, 0, textWidth, 1 << 20),
			Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
			content.headers.at(column));
		height = qMax(height, bounds.height());
	}

	return height + 2 * 2;
}

int TableBlockWidget::measureHeight(int width) const {
	const QVector<int> widths = columnWidths(width);
	int total = headerHeight(widths);
	for (int row = 0; row < table->rowCount(); row++) {
		total += rowHeight(row, widths);
	}

	return total;
}

int TableBlockWidget::heightForWidth(int width) const {
	return qMax(1, measureHeight(qMax(1, width))) + 2 * kBlockMargin;
}

QTableWidget* TableBlockWidget::grid() const {
	return table;
}

QVector<QWidget*> TableBlockWidget::pointerTargets() const {
	// Мышь приходит в область строк и в шапку: шапка — не строка таблицы, а
	// отдельный виджет, но в общем тексте блока она строка 0, и выделять её
	// надо так же. Сама таблица объявлена только чтением и событий жеста
	// не ждёт.
	return { table->viewport(), table->horizontalHeader()->viewport() };
}

void TableBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);

	// Ширина известна только теперь: от неё зависят ширины столбцов, от них
	// — перенос текста и высоты строк. Раньше этого таблица ещё не могла
	// быть разложена, и карточка получала высоту до переноса.
	const QVector<int> widths = columnWidths(width());
	for (int column = 0; column < widths.size(); column++) {
		table->setColumnWidth(column, widths.at(column));
	}

	const int header = headerHeight(widths);
	table->horizontalHeader()->setFixedHeight(header);
	for (int row = 0; row < table->rowCount(); row++) {
		table->setRowHeight(row, rowHeight(row, widths));
	}

	table->setGeometry(0, kBlockMargin, width(), measureHeight(width()));
}

bool TableBlockWidget::hasSelectableText() const {
	return rowCountOf(content) > 0;
}

QStringList TableBlockWidget::lines() const {
	QStringList result;
	const int count = rowCountOf(content);
	result.reserve(count);
	for (int row = 0; row < count; row++) {
		result.append(rowText(content, row));
	}

	return result;
}

QString TableBlockWidget::selectableText() const {
	return lines().join(QLatin1Char('\n'));
}

int TableBlockWidget::positionAt(const QPoint& point) const {
	const QStringList text = lines();
	if (text.isEmpty()) {
		return 0;
	}

	// Строка под точкой: шапка считается первой строкой и имеет свою
	// высоту, строки данных идут под ней.
	const QVector<int> widths = columnWidths(width());
	const int header = headerHeight(widths);
	const int y = point.y() - kBlockMargin;
	int row = -1;
	int top = 0;
	int height = 0;
	if (y < header) {
		row = 0;
		height = header;
	}
	else {
		int offset = header;
		for (int index = 0; index < table->rowCount(); index++) {
			const int current = qMax(1, rowHeight(index, widths));
			if (y < offset + current) {
				row = index + 1;
				top = offset;
				height = current;
				break;
			}
			offset += current;
		}
	}

	if (row < 0 || row >= text.size()) {
		// Ниже таблицы: место в тексте — его конец.
		return detail::linesLength(text);
	}

	// Курсор встаёт в начало строки или за её конец: верхняя половина
	// строки — её начало, нижняя — конец. Так протяжка захватывает строки
	// целиком, как в дереве.
	const int lineFrom = detail::lineStart(text, row);
	const bool secondHalf = y - top > height / 2;
	return secondHalf ? lineFrom + text.at(row).size() : lineFrom;
}

QString TableBlockWidget::selectedText(int from, int to) const {
	const QStringList text = lines();
	if (text.isEmpty()) {
		return QString();
	}

	// Выделение строковое, но перенос в markdown нужен по каждой строке: у
	// шапки своя разметка с разделителем столбцов.
	const QPair<int, int> range = detail::touchedLines(text, from, to);
	QStringList markdown;
	for (int row = qMax(0, range.first); row <= range.second; row++) {
		markdown.append(rowMarkdown(content, row));
	}

	return markdown.join(QLatin1Char('\n'));
}

void TableBlockWidget::setSelectionRange(int from, int to) {
	if (from > to) {
		qSwap(from, to);
	}

	if (selectionStart == from && selectionEnd == to) {
		return;
	}

	selectionStart = from;
	selectionEnd = to;

	const QStringList text = lines();
	const QPair<int, int> range = detail::touchedLines(text, from, to);
	const bool hasRange = range.first >= 0 && range.first <= range.second;
	const int first = hasRange ? range.first : -1;
	const int last = hasRange ? range.second : -1;

	// Шапка — не строка таблицы, а отдельный виджет: её подсветка своя.
	auto* header = static_cast<FeedHeader*>(table->horizontalHeader());
	header->setHighlighted(hasRange && first == 0, context().theme.selection);

	// Строка 0 — шапка, строке данных `n` соответствует общая строка `n + 1`:
	// в таблицу диапазон переводится сдвигом на одну строку назад.
	const int gridFrom = qMax(0, first - 1);
	const int gridTo = last - 1;
	static_cast<FeedTable*>(table)->setHighlightedRows(
		gridTo < gridFrom ? -1 : gridFrom, gridTo < gridFrom ? -1 : gridTo,
		context().theme.selection);
}

} // namespace Feed
