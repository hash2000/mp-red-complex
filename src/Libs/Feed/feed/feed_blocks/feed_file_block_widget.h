#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class QPushButton;

namespace Feed {

/// Карточка произвольного файла: имя и кнопка открытия. Байты загружаются
/// только по явному запросу пользователя через `BlockContext::openFile`
/// (либо `openMedia`), а не автоматически при отрисовке ленты.
class FileBlockWidget final : public BlockWidget {
public:
	FileBlockWidget(const Markdown::Block& block,
		const Markdown::FileBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;

private:
	void placeButton();
	void openFile();
	QString fileName() const;

	Markdown::FileBlock content;
	QPushButton* openButton = nullptr;
};

} // namespace Feed
