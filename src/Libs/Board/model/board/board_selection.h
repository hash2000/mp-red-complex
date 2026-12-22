#pragma once
#include <QList>
#include <QRectF>

#include <memory>
#include <vector>

class BoardItem;

/// Поиск элементов доски по геометрии и чтение текущего выделения.
///
/// Помощник только читает элементы: менять выделение и рассылать уведомления
/// остаётся за Board, потому что для этого нужны индексы и сигналы владельца.
class BoardSelection {
public:
	using Items = std::vector<std::unique_ptr<BoardItem>>;

	explicit BoardSelection(const Items& items);

	BoardItem* itemAt(const QPointF& point, qreal tolerance) const;
	BoardItem* selectableItemAt(const QPointF& point, qreal tolerance) const;
	QList<BoardItem*> itemsInRect(const QRectF& rect) const;
	QRectF contentBounds() const;
	QList<BoardItem*> selectedItems() const;
	int selectedCount() const;

private:
	const Items& _items;
};
