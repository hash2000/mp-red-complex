#include "Libs/Feed/feed/feed_blocks/feed_attachment_group_widget.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>

namespace Feed {
namespace {

constexpr int kGroupGap = 4;
constexpr int kSectionGap = 8;
constexpr int kFileRowHeight = 54;

bool isMediaBlock(const Markdown::Block& block) {
	return std::holds_alternative<Markdown::ImageBlock>(block.content)
		|| std::holds_alternative<Markdown::VideoBlock>(block.content);
}

QString sourceTail(const QString& source, const QString& fallback) {
	if (source.startsWith(QStringLiteral("media:"))) {
		return fallback;
	}
	const QString tail = source.section(QLatin1Char('/'), -1);
	return tail.isEmpty() ? fallback : tail;
}

void openLocalFallback(const QString& source) {
	if (source.startsWith(QStringLiteral("file://"))
		|| source.contains(QStringLiteral("://"))) {
		QDesktopServices::openUrl(QUrl(source));
	}
	else if (!source.startsWith(QStringLiteral("media:"))) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(source));
	}
}

} // namespace

bool isAttachmentBlock(const Markdown::Block& block) {
	return isMediaBlock(block)
		|| std::holds_alternative<Markdown::FileBlock>(block.content);
}

AttachmentGroupWidget::AttachmentGroupWidget(
	const QVector<Markdown::Block>& blocks, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(blocks.isEmpty() ? Markdown::Block() : blocks.first(),
		context, parent) {
	setObjectName(QStringLiteral("FeedAttachmentGroup"));
	setCursor(Qt::PointingHandCursor);
	setMouseTracking(true);

	for (const auto& block : blocks) {
		Item item;
		if (const auto* image = std::get_if<Markdown::ImageBlock>(&block.content)) {
			item.kind = Kind::Image;
			item.source = image->source;
			item.name = image->alt.isEmpty()
				? sourceTail(image->source, tr("Изображение")) : image->alt;
			QByteArray data = image->data;
			if (data.isEmpty() && !image->source.isEmpty() && context.media) {
				data = context.media(image->source);
			}
			if (!data.isEmpty()) {
				item.thumbnail.loadFromData(data);
			}
			if (item.thumbnail.isNull() && !image->source.startsWith(
				QStringLiteral("media:"))) {
				item.thumbnail.load(image->source);
			}
			items.append(item);
		}
		else if (const auto* video = std::get_if<Markdown::VideoBlock>(&block.content)) {
			item.kind = Kind::Video;
			item.source = video->source;
			item.name = video->alt.isEmpty()
				? sourceTail(video->source, tr("Видео")) : video->alt;
			items.append(item);
		}
		else if (const auto* file = std::get_if<Markdown::FileBlock>(&block.content)) {
			item.kind = Kind::File;
			item.source = file->source;
			item.fileName = file->name.isEmpty()
				? sourceTail(file->source, tr("Файл")) : file->name;
			item.name = item.fileName;
			items.append(item);
		}
	}
}

int AttachmentGroupWidget::itemCount() const {
	return items.size();
}

AttachmentGroupWidget::Layout AttachmentGroupWidget::buildLayout(
	int width) const {
	Layout layout;
	layout.rects.resize(items.size());
	const int innerWidth = qMax(1, width - 2 * kBlockMargin);
	int y = kBlockMargin;
	int index = 0;
	while (index < items.size()) {
		const bool filesRun = items.at(index).kind == Kind::File;
		int end = index + 1;
		while (end < items.size()
			&& (items.at(end).kind == Kind::File) == filesRun) {
			end++;
		}

		const int count = end - index;
		if (filesRun) {
			for (int row = 0; row < count; row++) {
				layout.rects[index + row] = QRect(kBlockMargin, y,
					innerWidth, kFileRowHeight);
				y += kFileRowHeight + (row + 1 < count ? kGroupGap : 0);
			}
		}
		else {
			int columns = 3;
			if (count == 1) {
				columns = 1;
			}
			else if (count == 2 || count == 4) {
				columns = 2;
			}
			while (columns > 1 && innerWidth < columns * 88) {
				columns--;
			}
			const int cellWidth = qMax(1, (innerWidth
				- (columns - 1) * kGroupGap) / columns);
			const int cellHeight = count == 1 ? qMin(240, cellWidth * 3 / 4)
				: cellWidth;
			const int rows = (count + columns - 1) / columns;
			for (int itemIndex = 0; itemIndex < count; itemIndex++) {
				const int row = itemIndex / columns;
				const int column = itemIndex % columns;
				layout.rects[index + itemIndex] = QRect(
					kBlockMargin + column * (cellWidth + kGroupGap),
					y + row * (cellHeight + kGroupGap), cellWidth, cellHeight);
			}
			y += rows * cellHeight + (rows - 1) * kGroupGap;
		}
		index = end;
		if (index < items.size()) {
			y += kSectionGap;
		}
	}

	layout.height = items.isEmpty() ? 2 * kBlockMargin : y + kBlockMargin;
	return layout;
}

int AttachmentGroupWidget::heightForWidth(int width) const {
	return buildLayout(width).height;
}

QRect AttachmentGroupWidget::itemRect(int index) const {
	if (index < 0 || index >= items.size()) {
		return {};
	}
	return buildLayout(qMax(1, this->width())).rects.value(index);
}

int AttachmentGroupWidget::itemAt(const QPoint& point) const {
	for (int index = 0; index < items.size(); index++) {
		if (itemRect(index).contains(point)) {
			return index;
		}
	}
	return -1;
}

void AttachmentGroupWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QVector<QRect> rects = buildLayout(qMax(1, width())).rects;
	for (int index = 0; index < items.size(); index++) {
		switch (items.at(index).kind) {
		case Kind::Image:
			drawImageItem(painter, index, rects.at(index));
			break;
		case Kind::Video:
			drawVideoItem(painter, index, rects.at(index));
			break;
		case Kind::File:
			drawFileItem(painter, index, rects.at(index));
			break;
		}
	}
}

void AttachmentGroupWidget::drawImageItem(QPainter& painter, int index,
	const QRect& rect) {
	const Item& item = items.at(index);
	QPainterPath path;
	path.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
	painter.fillPath(path, context().theme.codeBackground);
	if (!item.thumbnail.isNull()) {
		const QPixmap scaled = item.thumbnail.scaled(rect.size(),
			Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
		const QPixmap cropped = scaled.copy(
			(scaled.width() - rect.width()) / 2,
			(scaled.height() - rect.height()) / 2, rect.width(), rect.height());
		painter.save();
		painter.setClipPath(path);
		painter.drawPixmap(rect.topLeft(), cropped);
		painter.restore();
	}
	else {
		const QPointF center(rect.center().x(), rect.top() + rect.height() * 0.38);
		const QRectF iconBox(center.x() - 15, center.y() - 12, 30, 24);
		painter.setPen(QPen(context().theme.accent, 1.6));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(iconBox, 3, 3);
		painter.drawEllipse(QPointF(iconBox.left() + 8, iconBox.top() + 7), 2.5, 2.5);
		QPolygonF mountain;
		mountain << QPointF(iconBox.left() + 4, iconBox.bottom() - 4)
			<< QPointF(iconBox.left() + 12, iconBox.top() + 11)
			<< QPointF(iconBox.left() + 18, iconBox.top() + 16)
			<< QPointF(iconBox.left() + 23, iconBox.top() + 9)
			<< QPointF(iconBox.right() - 3, iconBox.bottom() - 4);
		painter.drawPolyline(mountain);

		painter.setFont(context().theme.textFont);
		painter.setPen(context().theme.mutedText);
		const QFontMetrics metrics(context().theme.textFont);
		const QString label = metrics.elidedText(item.name, Qt::ElideMiddle,
			qMax(20, rect.width() - 16));
		painter.drawText(QRectF(rect.left() + 8, center.y() + 18,
			rect.width() - 16, metrics.height()), Qt::AlignHCenter, label);
	}

	painter.setPen(QPen(index == hoveredIndex
		? context().theme.accent : context().theme.border, 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawPath(path);
}

void AttachmentGroupWidget::drawVideoItem(QPainter& painter, int index,
	const QRect& rect) {
	const Item& item = items.at(index);
	QPainterPath path;
	path.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
	painter.fillPath(path, context().theme.codeBackground);

	const QPointF center(rect.center().x(), rect.top() + rect.height() * 0.42);
	const qreal radius = qBound(14.0, rect.height() * 0.18, 26.0);
	painter.setPen(Qt::NoPen);
	painter.setBrush(context().theme.accent);
	painter.drawEllipse(center, radius, radius);
	QPolygonF triangle;
	triangle << QPointF(center.x() - radius * 0.32, center.y() - radius * 0.5)
		<< QPointF(center.x() + radius * 0.55, center.y())
		<< QPointF(center.x() - radius * 0.32, center.y() + radius * 0.5);
	painter.setBrush(context().theme.background);
	painter.drawPolygon(triangle);

	QFont font = context().theme.textFont;
	painter.setFont(font);
	painter.setPen(context().theme.text);
	const QFontMetrics metrics(font);
	const QString title = metrics.elidedText(item.name, Qt::ElideMiddle,
		qMax(20, rect.width() - 16));
	painter.drawText(QRectF(rect.left() + 8, rect.bottom() - metrics.height() - 10,
		rect.width() - 16, metrics.height()), Qt::AlignHCenter, title);

	painter.setPen(QPen(index == hoveredIndex
		? context().theme.accent : context().theme.border, 1));
	painter.setBrush(Qt::NoBrush);
	painter.drawPath(path);
}

void AttachmentGroupWidget::drawFileItem(QPainter& painter, int index,
	const QRect& rect) {
	const Item& item = items.at(index);
	const QRectF box = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
	painter.setPen(QPen(index == hoveredIndex
		? context().theme.accent : context().theme.border, 1));
	painter.setBrush(context().theme.codeBackground);
	painter.drawRoundedRect(box, 6, 6);

	const QRectF icon(rect.left() + 12, rect.top() + 10, 24, 32);
	painter.setPen(QPen(context().theme.accent, 1.5));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(icon, 3, 3);
	painter.drawLine(icon.left() + 5, icon.top() + 9,
		icon.right() - 5, icon.top() + 9);
	painter.drawLine(icon.left() + 5, icon.top() + 15,
		icon.right() - 5, icon.top() + 15);
	painter.drawLine(icon.left() + 5, icon.top() + 21,
		icon.left() + 13, icon.top() + 21);

	const int textLeft = icon.right() + 12;
	const int textWidth = qMax(20, int(box.right()) - textLeft - 28);
	QFont font = context().theme.textFont;
	font.setBold(true);
	painter.setFont(font);
	painter.setPen(context().theme.text);
	const QFontMetrics metrics(font);
	const QString title = metrics.elidedText(item.name, Qt::ElideMiddle, textWidth);
	painter.drawText(QRectF(textLeft, rect.top() + 8, textWidth, metrics.height()),
		Qt::AlignLeft | Qt::AlignVCenter, title);

	painter.setFont(context().theme.textFont);
	painter.setPen(context().theme.mutedText);
	const QString suffix = QFileInfo(item.fileName).suffix().toUpper();
	const QString subtitle = suffix.isEmpty() ? tr("Файл")
		: tr("Файл · %1").arg(suffix);
	painter.drawText(QRectF(textLeft, rect.top() + 12 + metrics.height(),
		textWidth, metrics.height()), Qt::AlignLeft | Qt::AlignVCenter, subtitle);

	painter.setFont(font);
	painter.setPen(context().theme.accent);
	painter.drawText(QRectF(box.right() - 26, box.top(), 22, box.height()),
		Qt::AlignCenter, QStringLiteral("›"));
}

void AttachmentGroupWidget::mousePressEvent(QMouseEvent* event) {
	if (event->button() == Qt::LeftButton) {
		const int index = itemAt(event->position().toPoint());
		if (index >= 0) {
			openItem(index);
			event->accept();
			return;
		}
	}
	BlockWidget::mousePressEvent(event);
}

void AttachmentGroupWidget::mouseMoveEvent(QMouseEvent* event) {
	const int index = itemAt(event->position().toPoint());
	if (index != hoveredIndex) {
		hoveredIndex = index;
		update();
	}
	event->accept();
}

void AttachmentGroupWidget::leaveEvent(QEvent* event) {
	if (hoveredIndex != -1) {
		hoveredIndex = -1;
		update();
	}
	BlockWidget::leaveEvent(event);
}

void AttachmentGroupWidget::openItem(int index) {
	if (index < 0 || index >= items.size()) {
		return;
	}
	const Item& item = items.at(index);
	if (item.kind == Kind::File) {
		if (context().openFile) {
			context().openFile(item.source, item.fileName);
			return;
		}
	}
	if (context().openMedia) {
		context().openMedia(item.source);
		return;
	}
	openLocalFallback(item.source);
}

} // namespace Feed
