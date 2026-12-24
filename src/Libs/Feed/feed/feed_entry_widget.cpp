#include "Libs/Feed/feed/feed_entry_widget.h"

#include "Libs/Feed/feed/feed_card_widget.h"

#include <QPainter>

namespace Feed {

EntryWidget::EntryWidget(const Entry& entry, const BlockContext& context,
	QWidget* parent)
	: QWidget(parent)
	, entryId(entry.id)
	, entrySequence(entry.sequence) {
	setObjectName(QStringLiteral("FeedEntry"));

	for (const auto& card : entry.cards) {
		if (card.isEmpty()) {
			continue;
		}

		auto* widget = new CardWidget(card, context, this);
		widget->heightChanged = [this] {
			if (heightChanged) {
				heightChanged();
			}
		};
		cardWidgets.append(widget);
	}

	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

const QString& EntryWidget::id() const {
	return entryId;
}

qint64 EntryWidget::sequence() const {
	return entrySequence;
}

QVector<CardWidget*> EntryWidget::cards() const {
	return cardWidgets;
}

int EntryWidget::heightForWidth(int width) const {
	if (cardWidgets.isEmpty()) {
		return 1;
	}

	int total = 0;
	for (const auto* card : cardWidgets) {
		total += partHeight(card, width);
		total += spacing;
	}
	total -= spacing;
	return qMax(1, total);
}

bool EntryWidget::hasHeightForWidth() const {
	return true;
}

void EntryWidget::placeParts(int width) {
	int y = 0;
	for (auto* card : cardWidgets) {
		const int height = partHeight(card, width);
		card->setGeometry(0, y, width, height);
		card->placeParts(width);
		y += height + spacing;
	}
}

void EntryWidget::paintEvent(QPaintEvent* event) {
	Q_UNUSED(event);
	// Запись ничего не рисует сама: оформление принадлежит карточкам. Свой
	// paintEvent нужен, чтобы заливка родителя не проступала между ними.
	QPainter painter(this);
	painter.setPen(Qt::NoPen);
	painter.setBrush(Qt::NoBrush);
}

int EntryWidget::partHeight(const QWidget* part, int width) {
	if (part->hasHeightForWidth()) {
		return qMax(1, part->heightForWidth(qMax(1, width)));
	}

	return qMax(1, part->sizeHint().height());
}

} // namespace Feed
