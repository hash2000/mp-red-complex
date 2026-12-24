#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QBuffer>
#include <QPixmap>

class QLabel;
class QMovie;

namespace Feed {

/// Картинка: обычное изображение или gif. Если картинку не удалось
/// загрузить, вместо неё виден alt-текст или пояснение — блок не исчезает.
///
/// Картинка уменьшается под ширину карточки, но никогда не растягивается
/// сверх своего размера: маленькие стикеры остаются маленькими.
class ImageBlockWidget final : public BlockWidget {
public:
	ImageBlockWidget(const Markdown::Block& block,
		const Markdown::ImageBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);
	~ImageBlockWidget() override;

	int heightForWidth(int width) const override;

	QSize imageSize() const;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	void applySize();
	QPixmap loadPixmap() const;
	QMovie* loadMovie();

	Markdown::ImageBlock content;
	QLabel* label = nullptr;
	QPixmap pixmap;
	QMovie* movie = nullptr;
	QBuffer device;
};

} // namespace Feed
