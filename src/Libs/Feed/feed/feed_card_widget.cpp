#include "Libs/Feed/feed/feed_card_widget.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace Feed {
namespace {

/// Подпись шапки: заголовок крупнее и жирный, подпись мельче и приглушённая.
QLabel* createLabel(const QString& text, bool secondary,
	const BlockContext& context, QWidget* parent) {
	auto* label = new QLabel(text, parent);
	label->setObjectName(secondary
		? QStringLiteral("FeedCardSubtitle") : QStringLiteral("FeedCardTitle"));
	QFont font = context.theme.textFont;
	if (secondary) {
		font.setPointSizeF(qMax(6.0, font.pointSizeF() - 1.0));
	}
	else {
		font.setBold(true);
	}
	label->setFont(font);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	return label;
}

} // namespace

CardWidget::CardWidget(const Card& card, const BlockContext& context,
	QWidget* parent)
	: QWidget(parent)
	, card(card)
	, spacing(context.theme.cardSpacing) {
	setObjectName(QStringLiteral("FeedCard"));
	if (!card.title.isEmpty() || !card.subtitle.isEmpty()) {
		header = new QWidget(this);
		header->setObjectName(QStringLiteral("FeedCardHeader"));

		// Порядок подписей задаёт потребитель: у чата сначала время, затем
		// автор, поэтому шапка бывает и в строку, и в столбик.
		if (card.titleInline) {
			auto* layout = new QHBoxLayout(header);
			layout->setContentsMargins(0, 0, 0, 0);
			layout->setSpacing(6);
			if (!card.subtitle.isEmpty()) {
				auto* subtitle = createLabel(card.subtitle, true, context, header);
				if (card.subtitleColor.isValid()) {
					subtitle->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.subtitleColor.name()));
				}
				// Ширина столбца подписи общая: ник не съезжает влево от
				// короткого времени.
				if (card.subtitleMinChars > 0) {
					subtitle->setMinimumWidth(subtitle->fontMetrics().averageCharWidth()
						* card.subtitleMinChars);
				}
				layout->addWidget(subtitle);
			}
			if (!card.title.isEmpty()) {
				auto* title = createLabel(card.title, false, context, header);
				if (card.titleColor.isValid()) {
					title->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.titleColor.name()));
				}
				layout->addWidget(title);
			}
			layout->addStretch(1);
		}
		else {
			auto* layout = new QVBoxLayout(header);
			layout->setContentsMargins(0, 0, 0, 0);
			layout->setSpacing(0);
			if (!card.title.isEmpty()) {
				auto* title = createLabel(card.title, false, context, header);
				if (card.titleColor.isValid()) {
					title->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.titleColor.name()));
				}
				layout->addWidget(title);
			}
			if (!card.subtitle.isEmpty()) {
				auto* subtitle = createLabel(card.subtitle, true, context, header);
				if (card.subtitleColor.isValid()) {
					subtitle->setStyleSheet(QStringLiteral("color:%1;")
						.arg(card.subtitleColor.name()));
				}
				layout->addWidget(subtitle);
			}
		}

		parts.append(header);
	}

	for (const auto& block : card.blocks) {
		if (auto* widget = createBlockWidget(block, context, this)) {
			// Блок сам сообщает, когда его высота при той же ширине изменилась.
			connect(widget, &BlockWidget::contentHeightChanged, this, [this] {
				if (heightChanged) {
					heightChanged();
				}
			});
			parts.append(widget);
		}
	}

	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

const QString& CardWidget::id() const {
	return card.id;
}

int CardWidget::heightForWidth(int width) const {
	if (parts.isEmpty()) {
		return qMax(1, card.style.padding.top() + card.style.padding.bottom());
	}

	const int inner = qMax(1, width - card.style.padding.left()
		- card.style.padding.right());
	int total = card.style.padding.top() + card.style.padding.bottom();
	for (const auto* part : parts) {
		total += partHeight(part, inner);
		total += spacing;
	}
	// Промежуток ставится между частями, а не после последней.
	total -= spacing;
	return qMax(1, total);
}

bool CardWidget::hasHeightForWidth() const {
	return true;
}

void CardWidget::placeParts(int width) {
	const int inner = qMax(1, width - card.style.padding.left()
		- card.style.padding.right());
	int y = card.style.padding.top();
	for (auto* part : parts) {
		const int height = partHeight(part, inner);
		part->setGeometry(card.style.padding.left(), y, inner, height);
		y += height + spacing;
	}
}

QRect CardWidget::contentRect() const {
	return QRect(card.style.padding.left(), card.style.padding.top(),
		qMax(0, width() - card.style.padding.left() - card.style.padding.right()),
		qMax(0, height() - card.style.padding.top() - card.style.padding.bottom()));
}

void CardWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	if (card.style.isEmpty()) {
		return;
	}

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	paintStyle(painter);
}

void CardWidget::paintStyle(QPainter& painter) const {
	const CardStyle& style = card.style;
	const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	const qreal radius = qMax(0, style.radius);

	if (style.background.isValid()) {
		painter.setPen(Qt::NoPen);
		painter.setBrush(style.background);
		painter.drawRoundedRect(box, radius, radius);
	}

	paintLines(painter, box, style);
}

void CardWidget::paintLines(QPainter& painter, const QRectF& box,
	const CardStyle& style) {
	// Линии смещены внутрь на половину толщины: иначе половина ширины
	// вышла бы за границу карточки и её срезало бы у края.
	const auto drawLine = [&painter, &box](const BorderLine& line, bool horizontal,
		bool atEnd) {
		if (!line.isVisible()) {
			return;
		}

		const qreal offset = line.width / 2.0;
		const qreal start = line.startInset;
		const qreal end = line.endInset;
		if (horizontal) {
			const qreal y = atEnd ? box.bottom() - offset : box.top() + offset;
			painter.drawLine(QPointF(box.left() + start, y),
				QPointF(box.right() - end, y));
			return;
		}

		const qreal x = atEnd ? box.right() - offset : box.left() + offset;
		painter.drawLine(QPointF(x, box.top() + start),
			QPointF(x, box.bottom() - end));
	};

	painter.setBrush(Qt::NoBrush);

	if (style.top.isVisible()) {
		painter.setPen(QPen(style.top.color, style.top.width));
		drawLine(style.top, true, false);
	}
	if (style.bottom.isVisible()) {
		painter.setPen(QPen(style.bottom.color, style.bottom.width));
		drawLine(style.bottom, true, true);
	}
	if (style.left.isVisible()) {
		painter.setPen(QPen(style.left.color, style.left.width));
		drawLine(style.left, false, false);
	}
	if (style.right.isVisible()) {
		painter.setPen(QPen(style.right.color, style.right.width));
		drawLine(style.right, false, true);
	}
}

int CardWidget::partHeight(const QWidget* part, int width) {
	if (part->hasHeightForWidth()) {
		return qMax(1, part->heightForWidth(qMax(1, width)));
	}

	const int hint = part->sizeHint().height();
	return qMax(1, hint > 0 ? hint : part->fontMetrics().height());
}

} // namespace Feed
