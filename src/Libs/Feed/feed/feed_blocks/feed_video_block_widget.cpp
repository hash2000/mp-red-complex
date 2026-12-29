#include "Libs/Feed/feed/feed_blocks/feed_video_block_widget.h"

#include <QDesktopServices>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QUrl>

namespace Feed {

VideoBlockWidget::VideoBlockWidget(const Markdown::Block& block,
	const Markdown::VideoBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	setObjectName(QStringLiteral("FeedVideoBlock"));
	openButton = new QPushButton(tr("Открыть видео"), this);
	openButton->setObjectName(QStringLiteral("FeedVideoOpenButton"));
	openButton->setCursor(Qt::PointingHandCursor);
	openButton->setFocusPolicy(Qt::NoFocus);
	connect(openButton, &QPushButton::clicked, this,
		&VideoBlockWidget::openVideo);
	placeButton();
}

int VideoBlockWidget::heightForWidth(int width) const {
	const int body = qBound(120, qMax(1, width) * 9 / 16, 240);
	return body + 2 * kBlockMargin;
}

QString VideoBlockWidget::titleText() const {
	if (!content.alt.trimmed().isEmpty()) {
		return content.alt.trimmed();
	}
	const QString source = content.source;
	if (source.startsWith(QStringLiteral("media:"))) {
		return tr("Видео");
	}
	const QString tail = source.section(QLatin1Char('/'), -1);
	return tail.isEmpty() ? tr("Видео") : tail;
}

void VideoBlockWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);

	const QRectF box(kBlockMargin, kBlockMargin,
		qMax(1, width() - 2 * kBlockMargin),
		qMax(1, heightForWidth(width()) - 2 * kBlockMargin));
	QPainterPath path;
	path.addRoundedRect(box, 6, 6);
	painter.fillPath(path, context().theme.codeBackground);
	painter.setPen(QPen(context().theme.border, 1));
	painter.drawPath(path);

	// Треугольник воспроизведения в верхней половине карточки.
	const qreal centerX = box.center().x();
	const qreal centerY = box.top() + box.height() * 0.33;
	const qreal half = qBound(14.0, box.height() * 0.14, 24.0);
	QPolygonF triangle;
	triangle << QPointF(centerX - half * 0.8, centerY - half)
		<< QPointF(centerX + half, centerY)
		<< QPointF(centerX - half * 0.8, centerY + half);
	painter.setPen(Qt::NoPen);
	painter.setBrush(context().theme.accent);
	painter.drawPolygon(triangle);

	QFont font = context().theme.textFont;
	font.setBold(true);
	painter.setFont(font);
	painter.setPen(context().theme.text);
	const QFontMetrics metrics(font);
	const QString title = metrics.elidedText(titleText(), Qt::ElideMiddle,
		qMax(20, int(box.width()) - 24));
	const int titleY = qRound(box.top() + box.height() * 0.58);
	painter.drawText(QRectF(box.left() + 12, titleY - metrics.height() / 2,
		box.width() - 24, metrics.height()),
		Qt::AlignHCenter | Qt::AlignVCenter, title);

	if (!content.data.isEmpty() || content.source.startsWith(QStringLiteral("media:"))) {
		painter.setFont(context().theme.textFont);
		painter.setPen(context().theme.mutedText);
		const QString note = content.data.isEmpty()
			? tr("Медиа подгружается или недоступно") : QString();
		if (!note.isEmpty()) {
			painter.drawText(QRectF(box.left() + 12, titleY + metrics.height(),
				box.width() - 24, metrics.height()),
				Qt::AlignHCenter | Qt::AlignVCenter, note);
		}
	}
}

void VideoBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	placeButton();
}

void VideoBlockWidget::placeButton() {
	if (!openButton) {
		return;
	}
	const int buttonWidth = qMin(160, qMax(110, width() - 32));
	const int buttonHeight = qMax(26, fontMetrics().height() + 10);
	openButton->setGeometry(qMax(4, (width() - buttonWidth) / 2),
		qMax(kBlockMargin, height() - buttonHeight - kBlockMargin - 10),
		buttonWidth, buttonHeight);
}

void VideoBlockWidget::openVideo() {
	if (context().openMedia) {
		context().openMedia(content.source);
		return;
	}
	if (content.source.startsWith(QStringLiteral("file://"))
		|| content.source.contains(QStringLiteral("://"))) {
		QDesktopServices::openUrl(QUrl(content.source));
	}
	else if (!content.source.startsWith(QStringLiteral("media:"))) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(content.source));
	}
}

} // namespace Feed
