#pragma once
#include "Libs/Board/model/board_connection.h"

#include <QPainterPath>
#include <QPointF>
#include <QRectF>

/// Путь соединительной линии по текущим прямоугольникам карточек.
///
/// Геометрия не хранится в BoardConnection: концы всегда вычисляются по
/// карточкам, поэтому линия следует за ними. Routing задаёт только форму
/// участка между концами.
QPainterPath boardConnectionPath(const BoardConnection& connection,
	const QRectF& fromRect, const QRectF& toRect);

/// Попадание точки в линию с допуском в координатах доски.
bool boardConnectionHitTest(const BoardConnection& connection,
	const QRectF& fromRect, const QRectF& toRect, const QPointF& point,
	qreal tolerance);
