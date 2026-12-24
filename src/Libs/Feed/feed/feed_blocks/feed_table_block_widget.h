#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class QTableWidget;

namespace Feed {

/// Таблица: `QTableWidget` в режиме только чтения.
///
/// Ячейки переносят текст, строки подгоняются по содержимому после получения
/// ширины. Своя прокрутка выключена: таблица видна целиком, а прокручивается
/// лента.
class TableBlockWidget final : public BlockWidget {
public:
	TableBlockWidget(const Markdown::Block& block,
		const Markdown::TableBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	QTableWidget* grid() const;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	Markdown::TableBlock content;
	QTableWidget* table = nullptr;
};

} // namespace Feed
