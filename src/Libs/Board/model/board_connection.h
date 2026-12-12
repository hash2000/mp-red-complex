#pragma once
#include "Libs/Board/board_types.h"

#include <QString>

/// Соединительная линия между двумя точками соединения карточек. Геометрия не
/// хранится: концы вычисляются по текущим прямоугольникам карточек, поэтому
/// линия следует за ними.
struct BoardConnection {
	QString id;
	QString fromCardId;
	QString toCardId;
	BoardCardHandle fromHandle = BoardCardHandle::TopConnection;
	BoardCardHandle toHandle = BoardCardHandle::BottomConnection;
	BoardConnectionRouting routing = BoardConnectionRouting::Straight;
};
