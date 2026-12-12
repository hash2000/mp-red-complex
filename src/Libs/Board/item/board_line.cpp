#include "Libs/Board/item/board_line.h"
#include "Libs/Board/board_json.h"
#include "Libs/Board/board_theme.h"

#include <QJsonObject>
#include <QPainter>
#include <QPolygonF>

#include <cmath>

namespace {

constexpr qreal kPointMarkerSize = 5.0;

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

QPointF unitDirection(const QPointF& from, const QPointF& to) {
	const qreal length = std::hypot(to.x() - from.x(), to.y() - from.y());
	if (length <= 0.0) {
		return QPointF(1.0, 0.0);
	}
	return (to - from) / length;
}

void paintPointMarker(QPainter& painter, const QPointF& point,
	const QPointF& direction, BoardLinePointStyle style,
	const QColor& color, qreal lineWidth) {
	if (style == BoardLinePointStyle::None) {
		return;
	}
	const qreal size = qMax(kPointMarkerSize, lineWidth * 2.2);
	const QPointF normal(-direction.y(), direction.x());
	painter.save();
	painter.setPen(Qt::NoPen);
	painter.setBrush(color);
	switch (style) {
	case BoardLinePointStyle::Dot:
		painter.drawEllipse(point, size * 0.45, size * 0.45);
		break;
	case BoardLinePointStyle::Diamond: {
		QPolygonF diamond;
		diamond << point + direction * size
			<< point + normal * size * 0.65
			<< point - direction * size * 0.65
			<< point - normal * size * 0.65;
		painter.drawPolygon(diamond);
		break;
	}
	case BoardLinePointStyle::Arrow: {
		// Указатель сдвинут немного дальше вдоль линии, чтобы не сливаться
		// с концом тонкой линии.
		const QPointF tip = point + direction * size * 0.45;
		QPolygonF arrow;
		arrow << tip
			<< tip - direction * size + normal * size * 0.55
			<< tip - direction * size - normal * size * 0.55;
		painter.drawPolygon(arrow);
		break;
	}
	case BoardLinePointStyle::None:
		break;
	}
	painter.restore();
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

BoardLineStyle BoardLine::lineStyle() const {
	return _lineStyle;
}

void BoardLine::setLineStyle(BoardLineStyle style) {
	if (_lineStyle == style) {
		return;
	}
	beginChange();
	_lineStyle = style;
	endChange();
}

BoardLinePointStyle BoardLine::startPointStyle() const {
	return _startPointStyle;
}

void BoardLine::setStartPointStyle(BoardLinePointStyle style) {
	if (_startPointStyle == style) {
		return;
	}
	beginChange();
	_startPointStyle = style;
	endChange();
}

BoardLinePointStyle BoardLine::endPointStyle() const {
	return _endPointStyle;
}

void BoardLine::setEndPointStyle(BoardLinePointStyle style) {
	if (_endPointStyle == style) {
		return;
	}
	beginChange();
	_endPointStyle = style;
	endChange();
}

QRectF BoardLine::rect() const {
	return QRectF(_start, _end).normalized();
}

QRectF BoardLine::visualBounds() const {
	const qreal half = qMax(_width / 2.0, kPointMarkerSize * 2.2);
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
	pen.setJoinStyle(Qt::RoundJoin);
	if (_lineStyle == BoardLineStyle::Dashed) {
		pen.setStyle(Qt::DashLine);
	}
	painter.save();
	painter.setPen(pen);
	painter.setBrush(Qt::NoBrush);
	painter.drawLine(_start, _end);
	paintPointMarker(painter, _start, unitDirection(_end, _start),
		_startPointStyle, _color, _width);
	paintPointMarker(painter, _end, unitDirection(_start, _end),
		_endPointStyle, _color, _width);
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
	object.insert(QStringLiteral("lineStyle"),
		BoardJson::lineStyleName(_lineStyle));
	object.insert(QStringLiteral("startPointStyle"),
		BoardJson::linePointStyleName(_startPointStyle));
	object.insert(QStringLiteral("endPointStyle"),
		BoardJson::linePointStyleName(_endPointStyle));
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
	setLineStyle(BoardJson::lineStyleFromName(
		object.value(QStringLiteral("lineStyle")).toString())
		.value_or(BoardLineStyle::Solid));
	setStartPointStyle(BoardJson::linePointStyleFromName(
		object.value(QStringLiteral("startPointStyle")).toString())
		.value_or(BoardLinePointStyle::None));
	setEndPointStyle(BoardJson::linePointStyleFromName(
		object.value(QStringLiteral("endPointStyle")).toString())
		.value_or(BoardLinePointStyle::None));
	return true;
}
