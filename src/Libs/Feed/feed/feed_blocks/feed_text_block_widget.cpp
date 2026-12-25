#include "Libs/Feed/feed/feed_blocks/feed_text_block_widget.h"

#include <QMouseEvent>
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

	// Подложка выделения рисуется до текста: текст поверх неё читается так
	// же, как в редакторе, а не сливается с фоном карточки.
	if (hasSelection()) {
		paintSelection(painter);
		painter.setFont(blockFont());
	}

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

bool TextBlockWidget::hasSelectableText() const {
	return !content.paragraphs.isEmpty();
}

QString TextBlockWidget::selectableText() const {
	rebuild(qMax(1, width()));

	// Абзацы разделяются одним переводом строки: так позиции выделения
	// считаются линейно по тексту блока, без координат для каждого абзаца.
	QStringList paragraphs;
	for (const auto& paragraph : cached) {
		paragraphs.append(paragraph->layout.text());
	}

	return paragraphs.join(QLatin1Char('\n'));
}

int TextBlockWidget::positionAt(const QPoint& point) const {
	rebuild(qMax(1, width()));
	const QVector<int> starts = paragraphStarts();
	if (starts.isEmpty()) {
		return 0;
	}

	const qreal y = point.y() - kBlockMargin;
	qreal top = 0;
	int paragraph = static_cast<int>(cached.size()) - 1;
	for (int index = 0; index < static_cast<int>(cached.size()); index++) {
		const qreal bottom = top + cached.at(index)->height;
		if (y < bottom) {
			paragraph = index;
			break;
		}

		top = bottom;
	}

	const auto& entry = cached.at(paragraph);
	const qreal inside = y - top;
	int line = entry->layout.lineCount() - 1;
	for (int index = 0; index < entry->layout.lineCount(); index++) {
		const QTextLine candidate = entry->layout.lineAt(index);
		if (inside < candidate.y() + candidate.height()) {
			line = index;
			break;
		}
	}

	if (line < 0) {
		return starts.at(paragraph);
	}

	const QTextLine target = entry->layout.lineAt(line);
	const int position = target.xToCursor(qMax<qreal>(0.0,
		point.x() - kBlockMargin));
	return starts.at(paragraph) + qBound(0, position, target.textLength());
}

QString TextBlockWidget::selectedText(int from, int to) const {
	rebuild(qMax(1, width()));
	if (from > to) {
		qSwap(from, to);
	}

	if (from == to) {
		return QString();
	}

	const QVector<int> starts = paragraphStarts();
	QStringList parts;
	for (int index = 0; index < static_cast<int>(cached.size()); index++) {
		const auto& entry = cached.at(index);
		const int paragraphFrom = starts.at(index);
		const int paragraphTo = paragraphFrom + entry->layout.text().size();
		if (paragraphTo <= from || paragraphFrom >= to) {
			continue;
		}

		parts.append(detail::paragraphTextRange(*entry,
			qMax(from, paragraphFrom) - paragraphFrom,
			qMin(to, paragraphTo) - paragraphFrom));
	}

	const QString plain = parts.join(QLatin1Char('\n'));
	return context().format ? context().format->serializeText(plain) : plain;
}

void TextBlockWidget::setSelectionRange(int from, int to) {
	if (from > to) {
		qSwap(from, to);
	}

	if (selectionStart == from && selectionEnd == to) {
		return;
	}

	selectionStart = from;
	selectionEnd = to;
	update();
}

bool TextBlockWidget::hasSelection() const {
	return selectionStart >= 0 && selectionEnd > selectionStart;
}

void TextBlockWidget::paintSelection(QPainter& painter) {
	rebuild(qMax(1, width()));
	painter.save();
	painter.setPen(Qt::NoPen);
	painter.setBrush(context().theme.selection);

	const QVector<int> starts = paragraphStarts();
	qreal y = kBlockMargin;
	for (int index = 0; index < static_cast<int>(cached.size()); index++) {
		const auto& entry = cached.at(index);
		const int paragraphFrom = starts.at(index);
		const int paragraphTo = paragraphFrom + entry->layout.text().size();
		if (paragraphTo > selectionStart && paragraphFrom < selectionEnd) {
			const auto rects = detail::selectionRects(*entry,
				qMax(selectionStart, paragraphFrom) - paragraphFrom,
				qMin(selectionEnd, paragraphTo) - paragraphFrom);
			for (const auto& rect : rects) {
				painter.drawRect(rect.translated(kBlockMargin, y));
			}
		}

		y += entry->height;
	}

	painter.restore();
}

QVector<int> TextBlockWidget::paragraphStarts() const {
	// Начало абзаца в тексте блока: длина предыдущих абзацев плюс
	// разделительные переводы строки между ними.
	QVector<int> starts;
	starts.reserve(static_cast<int>(cached.size()));
	int offset = 0;
	for (const auto& paragraph : cached) {
		starts.append(offset);
		offset += paragraph->layout.text().size() + 1;
	}

	return starts;
}

} // namespace Feed
