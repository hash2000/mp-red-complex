#include "Libs/Feed/feed/feed_blocks/feed_table_block_widget.h"

#include <QHeaderView>
#include <QResizeEvent>
#include <QTableWidget>
namespace Feed {

TableBlockWidget::TableBlockWidget(const Markdown::Block& block,
	const Markdown::TableBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	table = new QTableWidget(this);
	table->setObjectName(QStringLiteral("FeedTable"));
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	// Ячейка — часть карточки, а не отдельный список: курсор и подсветка
	// строки выбивались бы из стиля дерева в соседних панелях.
	table->setSelectionMode(QAbstractItemView::NoSelection);
	table->setFocusPolicy(Qt::NoFocus);
	table->setWordWrap(true);
	table->setAlternatingRowColors(false);
	table->verticalHeader()->setVisible(false);
	table->horizontalHeader()->setStretchLastSection(true);
	table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
	table->setShowGrid(true);
	table->setFrameShape(QFrame::NoFrame);
	// Оформление как у дерева: заливки нет, видны только линии сетки и
	// разделители шапки. Цвета берутся из темы ленты.
	table->setStyleSheet(QStringLiteral(
		"QTableWidget#FeedTable { background:transparent; border:none;"
		" gridline-color:%1; }"
		"QTableWidget#FeedTable::item { background:transparent; border:none; }"
		"QTableWidget#FeedTable QHeaderView { background:transparent;"
		" border:none; }"
		"QTableWidget#FeedTable QHeaderView::section {"
		" background:transparent; color:%2; border:none;"
		" border-right:1px solid %1; border-bottom:1px solid %1;"
		" padding:2px 4px; }")
		.arg(context.theme.tableGrid.name(), context.theme.mutedText.name()));

	// Число столбцов — максимум по заголовку и строкам: кривая таблица не
	// должна терять ячейки.
	int columns = content.headers.size();
	for (const auto& row : content.rows) {
		columns = qMax(columns, row.size());
	}
	columns = qMax(1, columns);

	table->setColumnCount(columns);
	table->setRowCount(content.rows.size());
	QStringList headers = content.headers;
	while (headers.size() < columns) {
		headers.append(QString());
	}
	table->setHorizontalHeaderLabels(headers);

	for (int row = 0; row < content.rows.size(); row++) {
		const QStringList& cells = content.rows.at(row);
		for (int column = 0; column < columns; column++) {
			auto* item = new QTableWidgetItem(
				column < cells.size() ? cells.at(column) : QString());
			item->setFlags(Qt::ItemIsEnabled);
			item->setFont(context.theme.textFont);
			table->setItem(row, column, item);
		}
	}
}

int TableBlockWidget::heightForWidth(int width) const {
	// Высоту задают реальные строки после переноса текста: считаем по
	// содержимому, а не по числу строк.
	const int headerHeight = table->horizontalHeader()->isVisible()
		? table->horizontalHeader()->sizeHint().height() : 0;
	int total = headerHeight;
	for (int row = 0; row < table->rowCount(); row++) {
		total += qMax(table->fontMetrics().height() + 6, table->rowHeight(row));
	}
	Q_UNUSED(width);
	return qMax(1, total) + 2 * kBlockMargin;
}

QTableWidget* TableBlockWidget::grid() const {
	return table;
}

void TableBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	const int before = heightForWidth(width());
	// Ширина известна — строки подгоняются по содержимому после переноса;
	// от их высот зависит высота таблицы.
	table->setGeometry(0, kBlockMargin, width(), before);
	table->resizeRowsToContents();
	const int after = heightForWidth(width());
	table->setGeometry(0, kBlockMargin, width(), after);
	if (after != before) {
		notifyHeightChanged();
	}
}

} // namespace Feed
