#include "Libs/Board/model/board/board_selection.h"
#include "Libs/Board/item/board_item.h"

#include <QPointF>

BoardSelection::BoardSelection(const Items& items)
: _items(items) {
}

BoardItem* BoardSelection::itemAt(const QPointF& point,
	qreal tolerance) const {
	// Верхний элемент лежит в конце списка, поэтому обход обратный.
	for (auto iterator = _items.rbegin(); iterator != _items.rend(); iterator++) {
		if ((*iterator)->hitTest(point, tolerance)) {
			return iterator->get();
		}
	}
	return nullptr;
}

BoardItem* BoardSelection::selectableItemAt(const QPointF& point,
	qreal tolerance) const {
	for (auto iterator = _items.rbegin(); iterator != _items.rend(); iterator++) {
		BoardItem* item = iterator->get();
		if (!item->locked() && item->hitTest(point, tolerance)) {
			return item;
		}
	}
	return nullptr;
}

QList<BoardItem*> BoardSelection::itemsInRect(const QRectF& rect) const {
	QList<BoardItem*> result;
	const QRectF normalized = rect.normalized();
	for (const auto& item : _items) {
		if (item->locked()) {
			continue;
		}
		if (normalized.contains(item->visualBounds())) {
			result.append(item.get());
		}
	}
	return result;
}

QRectF BoardSelection::contentBounds() const {
	QRectF bounds;
	bool hasBounds = false;
	for (const auto& item : _items) {
		const QRectF itemBounds = item->visualBounds();
		if (!hasBounds) {
			bounds = itemBounds;
			hasBounds = true;
		}
		else {
			bounds = bounds.united(itemBounds);
		}
	}
	return bounds;
}

QList<BoardItem*> BoardSelection::selectedItems() const {
	QList<BoardItem*> selected;
	for (const auto& item : _items) {
		if (item->selected()) {
			selected.append(item.get());
		}
	}
	return selected;
}

int BoardSelection::selectedCount() const {
	int count = 0;
	for (const auto& item : _items) {
		if (item->selected()) {
			count++;
		}
	}
	return count;
}
