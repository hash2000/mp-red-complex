#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QResizeEvent>

class QPushButton;

namespace Feed {

/// Видео в сообщении: карточка-превью с иконкой плей, подписью и кнопкой
/// открытия. Само видео не исполняется внутри ленты и не грузится автоматически
/// целиком без запроса: открытие происходит только по клику (`context.openMedia`
/// либо системный обработчик для локального пути).
class VideoBlockWidget final : public BlockWidget {
public:
	VideoBlockWidget(const Markdown::Block& block,
		const Markdown::VideoBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void placeButton();
	void openVideo();
	QString titleText() const;

	Markdown::VideoBlock content;
	QPushButton* openButton = nullptr;
};

} // namespace Feed
