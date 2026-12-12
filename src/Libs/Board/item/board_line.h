#pragma once
#include "Libs/Board/item/board_item.h"

#include <QColor>
#include <QPointF>

/// Линия на доске. Сейчас линия — независимый элемент из двух точек; линия,
/// соединяющая карточки, хранится в модели отдельно (BoardConnection) и следует
/// за карточками.
class BoardLine final : public BoardItem {
public:
	BoardLine();
	BoardLine(const QPointF& start, const QPointF& end);
	BoardLine(const BoardLine& other) = default;
	BoardLine& operator=(const BoardLine&) = delete;

	QPointF start() const;
	void setStart(const QPointF& point);
	QPointF end() const;
	void setEnd(const QPointF& point);

	QColor color() const;
	void setColor(const QColor& color);
	qreal width() const;
	void setWidth(qreal width);

	QRectF rect() const override;
	QRectF visualBounds() const override;
	void moveBy(const QPointF& delta) override;
	bool hitTest(const QPointF& point, qreal tolerance) const override;
	std::unique_ptr<BoardItem> clone() const override;
	void paint(QPainter& painter, const BoardTheme& theme) const override;

	QJsonObject toJson() const override;
	bool fromJson(const QJsonObject& object, QString* error) override;

private:
	QPointF _start;
	QPointF _end;
	QColor _color{200, 204, 212};
	qreal _width = 2.0;
};
