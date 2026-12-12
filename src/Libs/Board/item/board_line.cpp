#include "Libs/Board/item/board_line.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/board_theme.h"

#include <QJsonObject>
#include <QPainter>

#include <cmath>

namespace {

qreal distanceToSegment(const QPointF& point, const QPointF& start,
	const QPointF& end) {
	const qreal dx = end.x() - start.x();
	const qreal dy = end.y() - start.y();
	const qreal lengthSquared = dx * dx + dy * dy;
	if (lengthSquared <= 0.0) {
		return std::hypot(point.x() - start.x(), point.y() - start.y());
	}

	const qreal projection = ((point.x() - start.x()) * dx
		+ (point.y() - start.y()) * dy) / lengthSquared;
	const qreal clamped = qBound(0.0, projection, 1.0);
	const QPointF nearest(start.x() + dx * clamped, start.y() + dy * clamped);
	return std::hypot(point.x() - nearest.x(), point.y() - nearest.y());
}

} // namespace

BoardLine::BoardLine()
	: BoardItem(Kind::Line) {
}

BoardLine::BoardLine(const QPointF& start, const QPointF& end)
	: BoardItem(Kind::Line)
	, _start(start)
	, _end(end) {
}

QPointF BoardLine::start() const {
	return _start;
}

void BoardLine::setStart(const QPointF& point) {
	if (_start == point) {
		return;
	}
	beginChange();
	_start = point;
	endChange();
}

QPointF BoardLine::end() const {
	return _end;
}

void BoardLine::setEnd(const QPointF& point) {
	if (_end == point) {
		return;
	}
	beginChange();
	_end = point;
	endChange();
}

QColor BoardLine::color() const {
	return _color;
}

void BoardLine::setColor(const QColor& color) {
	if (_color == color) {
		return;
	}
	beginChange();
	_color = color;
	endChange();
}

qreal BoardLine::width() const {
	return _width;
}

void BoardLine::setWidth(qreal width) {
	const qreal clamped = qMax(0.5, width);
	if (qFuzzyCompare(_width, clamped)) {
		return;
	}
	beginChange();
	_width = clamped;
	endChange();
}

QRectF BoardLine::rect() const {
	return QRectF(_start, _end).normalized();
}

QRectF BoardLine::visualBounds() const {
	const qreal half = _width / 2.0;
	return rect().adjusted(-half, -half, half, half);
}

void BoardLine::moveBy(const QPointF& delta) {
	if (delta.isNull()) {
		return;
	}
	beginChange();
	_start += delta;
	_end += delta;
	endChange();
}

bool BoardLine::hitTest(const QPointF& point, qreal tolerance) const {
	return distanceToSegment(point, _start, _end) <= _width / 2.0 + tolerance;
}

std::unique_ptr<BoardItem> BoardLine::clone() const {
	return std::make_unique<BoardLine>(*this);
}

void BoardLine::paint(QPainter& painter, const BoardTheme& theme) const {
	Q_UNUSED(theme);
	QPen pen(_color);
	pen.setWidthF(_width);
	pen.setCapStyle(Qt::RoundCap);
	painter.save();
	painter.setPen(pen);
	painter.setBrush(Qt::NoBrush);
	painter.drawLine(_start, _end);
	painter.restore();
}

QJsonObject BoardLine::toJson() const {
	QJsonObject object = baseJson();
	auto writePoint = [](const QPointF& point) {
		QJsonObject value;
		value.insert(QStringLiteral("x"), point.x());
		value.insert(QStringLiteral("y"), point.y());
		return value;
	};
	object.insert(QStringLiteral("start"), writePoint(_start));
	object.insert(QStringLiteral("end"), writePoint(_end));
	object.insert(QStringLiteral("color"), BoardJson::colorToString(_color));
	object.insert(QStringLiteral("width"), _width);
	return object;
}

bool BoardLine::fromJson(const QJsonObject& object, QString* error) {
	if (!readBaseJson(object, error)) {
		return false;
	}
	const QJsonObject start = object.value(QStringLiteral("start")).toObject();
	const QJsonObject end = object.value(QStringLiteral("end")).toObject();
	if (start.isEmpty() || end.isEmpty()) {
		if (error) {
			*error = QStringLiteral("У линии нет начальной или конечной точки");
		}
		return false;
	}
	setStart(QPointF(start.value(QStringLiteral("x")).toDouble(),
		start.value(QStringLiteral("y")).toDouble()));
	setEnd(QPointF(end.value(QStringLiteral("x")).toDouble(),
		end.value(QStringLiteral("y")).toDouble()));
	const QString color = object.value(QStringLiteral("color")).toString();
	if (!color.isEmpty()) {
		setColor(BoardJson::colorFromString(color, _color));
	}
	double width = _width;
	BoardJson::readDouble(object, QStringLiteral("width"), width, _width);
	setWidth(width);
	return true;
}
