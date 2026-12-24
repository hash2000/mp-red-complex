#include "Libs/Feed/feed/feed_blocks/feed_image_block_widget.h"

#include <QLabel>
#include <QMovie>
#include <QResizeEvent>

namespace Feed {

ImageBlockWidget::ImageBlockWidget(const Markdown::Block& block,
	const Markdown::ImageBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	label = new QLabel(this);
	label->setObjectName(QStringLiteral("FeedImage"));
	label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	label->setTextInteractionFlags(Qt::NoTextInteraction);
	label->setScaledContents(false);

	device.setData(QByteArray());
	pixmap = loadPixmap();
	if (content.animated) {
		movie = loadMovie();
	}

	if (movie) {
		label->setMovie(movie);
		applySize();
		movie->start();
		// До первого кадра размер gif неизвестен: когда он появится, блок
		// обязан сообщить высоту, иначе лента останется с высотой в строку.
		connect(movie, &QMovie::resized, this,
			[this] { notifyHeightChanged(); });
	}
	else if (!pixmap.isNull()) {
		label->setPixmap(pixmap);
	}
	else {
		label->setText(content.alt.isEmpty()
			? tr("Изображение недоступно") : content.alt);
		label->setWordWrap(true);
	}

	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

ImageBlockWidget::~ImageBlockWidget() {
	if (movie) {
		movie->stop();
	}
}

int ImageBlockWidget::heightForWidth(int width) const {
	const QSize size = imageSize();
	if (size.isEmpty()) {
		return qMax(1, fontMetrics().height() + 4) + 2 * kBlockMargin;
	}

	const qreal scale = width > 0
		? qMin(1.0, double(width) / qMax(1, size.width())) : 1.0;
	return qRound(size.height() * scale) + 2 * kBlockMargin;
}

QSize ImageBlockWidget::imageSize() const {
	if (movie) {
		const QSize size = movie->currentPixmap().size();
		if (!size.isEmpty()) {
			return size;
		}
	}
	return pixmap.size();
}

void ImageBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	// Картинка уменьшается под ширину ленты, но не увеличивается сверх
	// собственного размера: маленькие стикеры не должны растягиваться.
	if (movie) {
		const QSize size = movie->currentPixmap().size();
		if (!size.isEmpty()) {
			const int target = qMin(width(), size.width());
			movie->setScaledSize(QSize(target,
				qMax(1, size.height() * target / qMax(1, size.width()))));
		}
	}
	applySize();
}

void ImageBlockWidget::applySize() {
	label->setGeometry(0, kBlockMargin, width(),
		qMax(1, heightForWidth(width()) - 2 * kBlockMargin));
}

QPixmap ImageBlockWidget::loadPixmap() const {
	if (!content.data.isEmpty()) {
		QPixmap result;
		if (result.loadFromData(content.data)) {
			return result;
		}
	}
	if (!content.source.isEmpty() && !content.animated) {
		QPixmap result(content.source);
		if (!result.isNull()) {
			return result;
		}
	}
	return QPixmap();
}

QMovie* ImageBlockWidget::loadMovie() {
	if (!content.data.isEmpty()) {
		device.setData(content.data);
		device.open(QIODevice::ReadOnly);
		auto* result = new QMovie(&device, QByteArray(), this);
		if (result->isValid()) {
			return result;
		}
		delete result;
		device.close();
		device.setData(QByteArray());
	}
	if (!content.source.isEmpty()) {
		return new QMovie(content.source, QByteArray(), this);
	}
	return nullptr;
}

} // namespace Feed
