#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

#include <QRect>
#include <QVector>

class QEvent;
class QMouseEvent;
class QPainter;

namespace Feed {

/// Является ли блок вложением сообщения (картинка, видео или произвольный файл).
bool isAttachmentBlock(const Markdown::Block& block);

/// Набор соседних вложений одного сообщения: медиа рисуется мозаикой превью,
/// файлы — компактными строками внутри той же группы. Одиночное вложение
/// остаётся обычным блоком; группу собирает `CardWidget`.
class AttachmentGroupWidget final : public BlockWidget {
public:
	AttachmentGroupWidget(const QVector<Markdown::Block>& blocks,
		const BlockContext& context, QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	/// Число вложений в группе и прямоугольник элемента в координатах виджета.
	int itemCount() const;
	QRect itemRect(int index) const;
	void openItem(int index);

protected:
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void leaveEvent(QEvent* event) override;

private:
	enum class Kind { Image, Video, File };

	struct Item {
		Kind kind = Kind::File;
		QString source;
		QString name;
		QString fileName;
		QPixmap thumbnail;
	};

	struct Layout {
		QVector<QRect> rects;
		int height = 0;
	};

	Layout buildLayout(int width) const;
	int itemAt(const QPoint& point) const;
	void drawImageItem(QPainter& painter, int index, const QRect& rect);
	void drawVideoItem(QPainter& painter, int index, const QRect& rect);
	void drawFileItem(QPainter& painter, int index, const QRect& rect);

	QVector<Item> items;
	int hoveredIndex = -1;
};

} // namespace Feed
