#include "Libs/Feed/feed/feed_blocks/feed_file_block_widget.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QUrl>

namespace Feed {

FileBlockWidget::FileBlockWidget(const Markdown::Block& block,
	const Markdown::FileBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	setObjectName(QStringLiteral("FeedFileBlock"));
	setCursor(Qt::PointingHandCursor);
	openButton = new QPushButton(tr("Открыть"), this);
	openButton->setObjectName(QStringLiteral("FeedFileOpenButton"));
	openButton->setCursor(Qt::PointingHandCursor);
	openButton->setFocusPolicy(Qt::NoFocus);
	connect(openButton, &QPushButton::clicked, this,
		&FileBlockWidget::openFile);
	placeButton();
}

int FileBlockWidget::heightForWidth(int width) const {
	Q_UNUSED(width);
	return 62 + 2 * kBlockMargin;
}

QString FileBlockWidget::fileName() const {
	if (!content.name.trimmed().isEmpty()) {
		return content.name.trimmed();
	}
	const QString tail = content.source.section(QLatin1Char('/'), -1);
	return tail.isEmpty() ? tr("Файл") : tail;
}

void FileBlockWidget::paintEvent(QPaintEvent* event) {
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

	// Простая иконка документа без зависимости от наличия эмодзи в шрифте.
	const QRectF icon(box.left() + 14, box.top() + 14, 26, 34);
	painter.setPen(QPen(context().theme.accent, 1.6));
	painter.setBrush(Qt::NoBrush);
	painter.drawRoundedRect(icon, 3, 3);
	painter.drawLine(icon.left() + 6, icon.top() + 10,
		icon.right() - 6, icon.top() + 10);
	painter.drawLine(icon.left() + 6, icon.top() + 17,
		icon.right() - 6, icon.top() + 17);
	painter.drawLine(icon.left() + 6, icon.top() + 24,
		icon.left() + 15, icon.top() + 24);

	QFont font = context().theme.textFont;
	font.setBold(true);
	painter.setFont(font);
	painter.setPen(context().theme.text);
	const QFontMetrics metrics(font);
	const qreal textLeft = icon.right() + 12;
	const qreal textWidth = qMax(20.0,
		box.right() - openButton->width() - 20 - textLeft);
	const QString title = metrics.elidedText(fileName(), Qt::ElideMiddle,
		qRound(textWidth));
	painter.drawText(QRectF(textLeft, box.top() + 10, textWidth,
		metrics.height()), Qt::AlignLeft | Qt::AlignVCenter, title);

	painter.setFont(context().theme.textFont);
	painter.setPen(context().theme.mutedText);
	painter.drawText(QRectF(textLeft, box.top() + 14 + metrics.height(),
		textWidth, metrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
		tr("Файл"));
}

void FileBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	placeButton();
}

void FileBlockWidget::placeButton() {
	if (!openButton) {
		return;
	}
	const int buttonWidth = qMin(110, qMax(76, width() - 32));
	const int buttonHeight = qMax(26, fontMetrics().height() + 10);
	openButton->setGeometry(qMax(4, width() - buttonWidth - 12),
		qMax(kBlockMargin, (height() - buttonHeight) / 2),
		buttonWidth, buttonHeight);
}

void FileBlockWidget::mousePressEvent(QMouseEvent* event) {
	if (event->button() == Qt::LeftButton) {
		openFile();
		event->accept();
		return;
	}
	BlockWidget::mousePressEvent(event);
}

void FileBlockWidget::openFile() {
	if (context().openFile) {
		context().openFile(content.source, fileName());
		return;
	}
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
