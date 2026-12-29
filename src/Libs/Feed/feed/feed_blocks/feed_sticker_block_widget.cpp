#include "Libs/Feed/feed/feed_blocks/feed_sticker_block_widget.h"

#include <QImage>
#include <QLabel>
#include <QMovie>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>

namespace Feed {

StickerBlockWidget::StickerBlockWidget(const Markdown::Block& block,
	const Markdown::StickerBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	setObjectName(QStringLiteral("FeedStickerBlock"));

	if (context.stickerMedia && !this->content.stickerId.isEmpty()) {
		media = context.stickerMedia(this->content.stickerId);
	}
	if (media.packName.isEmpty()) {
		media.packName = this->content.packName;
	}
	if (media.name.isEmpty()) {
		media.name = this->content.name;
	}
	if (media.data.isEmpty() && context.stickers
		&& !this->content.stickerId.isEmpty()) {
		pixmap = context.stickers(this->content.stickerId);
	}

	video = media.mime.startsWith(QStringLiteral("video/"), Qt::CaseInsensitive);
	if (!video && !media.data.isEmpty()) {
		const bool gif = media.mime.compare(QStringLiteral("image/gif"),
			Qt::CaseInsensitive) == 0
			|| media.data.startsWith(QByteArrayLiteral("GIF8"));
		if (gif) {
			label = new QLabel(this);
			label->setObjectName(QStringLiteral("FeedStickerGif"));
			label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
			label->setScaledContents(false);
			device.setData(media.data);
			device.open(QIODevice::ReadOnly);
			auto* m = new QMovie(&device, QByteArray(), this);
			if (m->isValid()) {
				movie = m;
				label->setMovie(movie);
				applyMovieSize();
				movie->start();
				connect(movie, &QMovie::resized, this,
					[this] { notifyHeightChanged(); });
			}
			else {
				delete m;
				device.close();
				device.setData(QByteArray());
				label->hide();
			}
		}
		if (!movie && pixmap.isNull()) {
			pixmap.loadFromData(media.data);
		}
	}

	if (movie && !movie->currentPixmap().isNull()) {
		cachedNaturalSize = movie->currentPixmap().size();
	}
	if (cachedNaturalSize.isEmpty() && !video && !media.data.isEmpty()) {
		cachedNaturalSize = QImage::fromData(media.data).size();
	}
	if (cachedNaturalSize.isEmpty() && !pixmap.isNull()) {
		cachedNaturalSize = pixmap.size();
	}
}

StickerBlockWidget::~StickerBlockWidget() {
	if (movie) {
		movie->stop();
	}
}

QSize StickerBlockWidget::naturalSize() const {
	return cachedNaturalSize;
}

QSize StickerBlockWidget::targetSize(int width) const {
	const int maxWidth = qBound(24, qMin(context().stickerMaxWidth,
		qMax(1, width) - 2 * kBlockMargin), 1024);
	const int maxHeight = qBound(24, context().stickerMaxHeight, 1024);

	if (video) {
		const int h = qBound(80, qMin(maxHeight, maxWidth * 9 / 16), maxHeight);
		return QSize(maxWidth, h);
	}

	const QSize natural = naturalSize();
	if (!natural.isEmpty()) {
		return natural.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio);
	}
	return QSize(qMin(maxWidth, qMax(24, context().stickerMaxWidth)),
		qBound(24, context().stickerPlaceholderHeight, maxHeight));
}

int StickerBlockWidget::heightForWidth(int width) const {
	return targetSize(width).height() + 2 * kBlockMargin;
}

void StickerBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	applyMovieSize();
}

void StickerBlockWidget::applyMovieSize() {
	if (movie && label) {
		const QSize size = targetSize(qMax(1, width()));
		movie->setScaledSize(size);
		label->setGeometry(kBlockMargin, kBlockMargin,
			size.width(), size.height());
	}
}

void StickerBlockWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	QPainter painter(this);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	painter.setRenderHint(QPainter::Antialiasing, true);

	const QSize size = targetSize(qMax(1, width()));
	const QRectF box(kBlockMargin, kBlockMargin, size.width(), size.height());

	if (movie) {
		return;
	}

	if (video) {
		QPainterPath path;
		path.addRoundedRect(box, 8, 8);
		painter.fillPath(path, context().theme.codeBackground);
		painter.setPen(QPen(context().theme.border, 1));
		painter.drawPath(path);

		const qreal cx = box.center().x();
		const qreal cy = box.center().y() - 8;
		const qreal r = qBound(14.0, size.height() * 0.14, 26.0);
		QPolygonF tri;
		tri << QPointF(cx - r * 0.7, cy - r)
			<< QPointF(cx + r, cy) << QPointF(cx - r * 0.7, cy + r);
		painter.setPen(Qt::NoPen);
		painter.setBrush(context().theme.accent);
		painter.drawPolygon(tri);

		painter.setPen(context().theme.mutedText);
		painter.setFont(context().theme.textFont);
		painter.drawText(QRectF(box.left() + 6, box.bottom() - 26,
			box.width() - 12, 22), Qt::AlignHCenter | Qt::AlignVCenter,
			QStringLiteral("▶ %1").arg(media.name.isEmpty()
				? tr("Видео") : media.name));
		return;
	}

	if (!pixmap.isNull()) {
		painter.drawPixmap(box, pixmap,
			QRectF(0, 0, pixmap.width(), pixmap.height()));
		return;
	}

	QPainterPath path;
	path.addRoundedRect(box, 8, 8);
	painter.fillPath(path, context().theme.codeBackground);
	painter.setPen(QPen(context().theme.border, 1));
	painter.drawPath(path);

	QString labelText;
	if (!media.packName.isEmpty()) {
		labelText = media.packName + QLatin1Char('\n');
	}
	labelText += QStringLiteral(":%1:").arg(media.name.isEmpty()
		? content.stickerId : media.name);
	painter.setFont(context().theme.textFont);
	painter.setPen(context().theme.mutedText);
	painter.drawText(box.adjusted(8, 6, -8, -6),
		Qt::AlignCenter | Qt::TextWordWrap, labelText);
}

void StickerBlockWidget::mouseReleaseEvent(QMouseEvent* event) {
	if (video && event->button() == Qt::LeftButton) {
		const QSize size = targetSize(qMax(1, width()));
		const QRect box(kBlockMargin, kBlockMargin, size.width(), size.height());
		if (box.contains(event->position().toPoint())
			&& context().openStickerMedia) {
			context().openStickerMedia(media);
			event->accept();
			return;
		}
	}
	BlockWidget::mouseReleaseEvent(event);
}

} // namespace Feed
