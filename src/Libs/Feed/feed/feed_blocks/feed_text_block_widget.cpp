#include "Libs/Feed/feed/feed_blocks/feed_text_block_widget.h"

#include <QPainter>
#include <QResizeEvent>
#include <QtMath>

namespace Feed {

TextBlockWidget::TextBlockWidget(const Markdown::Block& block,
	const Markdown::TextBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	if (content.headingLevel > 0) {
		setObjectName(QStringLiteral("FeedHeading"));
	}
}

TextBlockWidget::~TextBlockWidget() = default;

int TextBlockWidget::heightForWidth(int width) const {
	rebuild(qMax(1, width));
	return qCeil(cachedHeight) + 2 * kBlockMargin;
}

void TextBlockWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	rebuild(qMax(1, width()));

	QPainter painter(this);
	painter.setFont(blockFont());
	qreal y = kBlockMargin;
	for (const auto& paragraph : cached) {
		paragraph->layout.draw(&painter, QPointF(kBlockMargin, y));
		for (int index = 0; index < paragraph->stickerRects.size(); index++) {
			painter.drawPixmap(paragraph->stickerRects.at(index).toRect(),
				paragraph->stickerPixmaps.at(index));
		}
		y += paragraph->height;
	}
}

void TextBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	const int before = qCeil(cachedHeight);
	rebuild(qMax(1, width()));
	updateGeometry();
	// Шрифт заголовка и перенос строк зависят от ширины: высота могла
	// измениться, и владельцу нужно об этом сказать.
	if (qCeil(cachedHeight) != before) {
		notifyHeightChanged();
	}
}

QFont TextBlockWidget::blockFont() const {
	return content.headingLevel > 0
		? detail::headingFont(context().theme.textFont, content.headingLevel)
		: context().theme.textFont;
}

void TextBlockWidget::rebuild(int width) const {
	if (width == cachedWidth && !cached.empty()) {
		return;
	}

	cachedWidth = width;
	cached.clear();
	cachedHeight = 0;

	const QFont font = blockFont();
	const int textWidth = qMax(1, width - 2 * kBlockMargin);
	for (const auto& paragraph : content.paragraphs) {
		const detail::ParagraphContent prepared = detail::prepareParagraph(
			paragraph.runs, context(), font);
		auto entry = std::make_unique<detail::ParagraphLayout>(prepared.text, font);
		detail::layoutParagraph(*entry, prepared, font, textWidth);

		cachedHeight += entry->height;
		cached.push_back(std::move(entry));
	}

	if (cached.empty()) {
		cachedHeight = QFontMetricsF(font).height();
	}
}

} // namespace Feed
