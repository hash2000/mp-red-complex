#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class QTableWidget;

namespace Feed {

/// Таблица: `QTableWidget` в режиме только чтения.
///
/// Ячейки переносят текст, строки подгоняются по содержимому после получения
/// ширины. Своя прокрутка выключена: таблица видна целиком, а прокручивается
/// лента.
///
/// Выделяется не ячейка, а строка целиком: курсор не встаёт в клетку и
/// строка не подсвечивается стандартным стилем. Строки, попавшие в
/// выделение карточки, таблица заливает сама, а текст для буфера обмена
/// отдаёт формат карточки (`BlockContext::format`).
class TableBlockWidget final : public BlockWidget {
public:
	TableBlockWidget(const Markdown::Block& block,
		const Markdown::TableBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	QTableWidget* grid() const;
	QVector<QWidget*> pointerTargets() const override;

	bool hasSelectableText() const override;
	QString selectableText() const override;
	int positionAt(const QPoint& point) const override;
	QString selectedText(int from, int to) const override;
	void setSelectionRange(int from, int to) override;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	/// Общий текст блока: строки разделены переводом строки.
	QStringList lines() const;
	/// Ширины столбцов при заданной ширине блока.
	QVector<int> columnWidths(int width) const;
	/// Высота строки (в общем тексте — `row + 1`) и высота шапки.
	int rowHeight(int row, const QVector<int>& widths) const;
	int headerHeight(const QVector<int>& widths) const;
	/// Высота таблицы без отступов блока.
	int measureHeight(int width) const;

	Markdown::TableBlock content;
	QTableWidget* table = nullptr;
	/// Границы выделения в общем тексте блока, конец не входит.
	int selectionStart = -1;
	int selectionEnd = -1;
};

} // namespace Feed
