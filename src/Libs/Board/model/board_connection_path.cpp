#include "Libs/Board/model/board_connection_path.h"

#include <QLineF>
#include <QPainterPathStroker>

namespace {

QPainterPath straightPath(const QPointF& start, const QPointF& end) {
	QPainterPath path(start);
	path.lineTo(end);
	return path;
}

QPainterPath curvedPath(const BoardConnection& connection, const QPointF& start,
	const QPointF& end) {
	const QPointF fromDirection = boardConnectionDirection(connection.fromHandle);
	const QPointF toDirection = boardConnectionDirection(connection.toHandle);
	const qreal distance = QLineF(start, end).length();
	const qreal offset = qBound(28.0, distance * 0.35, 140.0);

	const QPointF fromControl = start + fromDirection * offset;
	const QPointF toControl = end + toDirection * offset;

	QPainterPath path(start);
	path.cubicTo(fromControl, toControl, end);
	return path;
}

QPainterPath orthogonalPath(const BoardConnection& connection,
	const QPointF& start, const QPointF& end, const QRectF& fromRect,
	const QRectF& toRect) {
	constexpr qreal kStub = 24.0;
	const QPointF fromDirection = boardConnectionDirection(connection.fromHandle);
	const QPointF toDirection = boardConnectionDirection(connection.toHandle);
	const QPointF fromStub = start + fromDirection * kStub;
	const QPointF toStub = end + toDirection * kStub;

	// Средний участок проходит посередине между центрами карточек, поэтому
	// при перемещении объектов он не «прилипает» к одной из них.
	const bool horizontalStart = !qFuzzyIsNull(fromDirection.x());
	const qreal middle = horizontalStart
		? (fromRect.center().x() + toRect.center().x()) / 2.0
		: (fromRect.center().y() + toRect.center().y()) / 2.0;

	QPainterPath path(start);
	path.lineTo(fromStub);
	if (horizontalStart) {
		path.lineTo(middle, fromStub.y());
		path.lineTo(middle, toStub.y());
	}
	else {
		path.lineTo(fromStub.x(), middle);
		path.lineTo(toStub.x(), middle);
	}
	path.lineTo(toStub);
	path.lineTo(end);
	return path;
}

} // namespace

QPainterPath boardConnectionPath(const BoardConnection& connection,
	const QRectF& fromRect, const QRectF& toRect) {
	const QPointF start = boardCardConnectionPoint(fromRect,
		connection.fromHandle);
	const QPointF end = boardCardConnectionPoint(toRect, connection.toHandle);

	switch (connection.routing) {
	case BoardConnectionRouting::Straight:
		return straightPath(start, end);
	case BoardConnectionRouting::Curved:
		return curvedPath(connection, start, end);
	case BoardConnectionRouting::Orthogonal:
		return orthogonalPath(connection, start, end, fromRect, toRect);
	}
	return straightPath(start, end);
}

bool boardConnectionHitTest(const BoardConnection& connection,
	const QRectF& fromRect, const QRectF& toRect, const QPointF& point,
	qreal tolerance) {
	const QPainterPath path = boardConnectionPath(connection, fromRect, toRect);
	QPainterPathStroker stroker;
	stroker.setWidth(qMax(6.0, tolerance * 2.0));
	stroker.setCapStyle(Qt::RoundCap);
	stroker.setJoinStyle(Qt::RoundJoin);
	return stroker.createStroke(path).contains(point);
}
