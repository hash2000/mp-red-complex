#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QBuffer>

class QLabel;
class QMovie;

namespace Feed {

/// Блочный стикер сообщения (крупный стикер, как в Telegram/WhatsApp).
///
/// Картинка рисуется как изображение, gif проигрывается через `QMovie`,
/// короткое видео показывается плей-карточкой и открывается по клику через
/// `BlockContext::openStickerMedia`. Размеры берутся из `BlockContext`
/// (`stickerMaxWidth`/`stickerMaxHeight`/`stickerPlaceholderHeight`).
class StickerBlockWidget final : public BlockWidget {
public:
	StickerBlockWidget(const Markdown::Block& block,
		const Markdown::StickerBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);
	~StickerBlockWidget() override;

	int heightForWidth(int width) const override;
	QSize targetSize(int width) const;

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

private:
	QSize naturalSize() const;
	void applyMovieSize();

	Markdown::StickerBlock content;
	StickerMedia media;
	QPixmap pixmap;
	QSize cachedNaturalSize;
	QMovie* movie = nullptr;
	QLabel* label = nullptr;
	QBuffer device;
	bool video = false;
};

} // namespace Feed
