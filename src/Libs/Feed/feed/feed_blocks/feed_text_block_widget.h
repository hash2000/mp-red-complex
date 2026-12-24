#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_block_utils.h"

#include <memory>
#include <vector>

namespace Feed {

/// Текстовый блок: абзацы форматированного текста или заголовок.
///
/// Текст рисуется `QTextLayout` по ширине блока: перенос строк, начертания
/// фрагментов (жирный, курсив, зачёркнутый, подчёркнутый, код, цвет) и
/// картинки-стикеры на месте плейсхолдеров. Раскладка кешируется по ширине.
class TextBlockWidget final : public BlockWidget {
public:
	TextBlockWidget(const Markdown::Block& block,
		const Markdown::TextBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);
	~TextBlockWidget() override;

	int heightForWidth(int width) const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	QFont blockFont() const;
	/// Разложить абзацы по ширине. Результат кешируется: layout
	/// пересчитывается только при смене ширины.
	void rebuild(int width) const;

	Markdown::TextBlock content;
	mutable int cachedWidth = -1;
	mutable qreal cachedHeight = 0;
	mutable std::vector<std::unique_ptr<detail::ParagraphLayout>> cached;
};

} // namespace Feed
