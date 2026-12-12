#pragma once
#include <QPointF>
#include <QRectF>
#include <Qt>

/// Горизонтальное выравнивание текста карточки.
enum class BoardTextAlign {
	Left,
	Center,
	Right,
};

/// Вертикальное выравнивание текста карточки.
enum class BoardVerticalAlign {
	Top,
	Middle,
	Bottom,
};

/// Правило изменения размера карточки.
enum class BoardScaleMode {
	/// Пропорции сохраняются: ширина и высота меняются одной величиной.
	PreserveAspect,
	/// Ширина и высота меняются независимо.
	Stretch,
};

/// Геометрия соединительной линии.
enum class BoardConnectionRouting {
	/// Прямая от точки соединения к точке соединения.
	Straight,
	/// Плавная кривая, выходящая из карточки по направлению её стороны.
	Curved,
	/// Ломаная только под прямыми углами.
	Orthogonal,
};

/// Начертание независимой линии.
enum class BoardLineStyle {
	Solid,
	Dashed,
};

/// Указатель в точке линии.
enum class BoardLinePointStyle {
	None,
	Dot,
	Diamond,
	Arrow,
};

/// Место действия на выделенной линии.
enum class BoardLineHandle {
	Start,
	End,
	Center,
};

/// Положение подписи относительно карточки.
enum class BoardCaptionPlacement {
	/// Внутри карточки, в её верхней части.
	Inside,
	/// Снаружи над карточкой.
	Above,
	/// Снаружи под карточкой.
	Below,
};

/// Место действия на обводке выделенной карточки.
///
/// Первые четыре значения — середины сторон: за них тянется соединительная
/// линия. Последние четыре — углы: за них карточка масштабируется.
enum class BoardCardHandle {
	TopConnection,
	RightConnection,
	BottomConnection,
	LeftConnection,
	TopLeftCorner,
	TopRightCorner,
	BottomRightCorner,
	BottomLeftCorner,
};

/// true для ручек-соединений (середины сторон).
inline bool boardIsConnectionHandle(BoardCardHandle handle) {
	return handle == BoardCardHandle::TopConnection
		|| handle == BoardCardHandle::RightConnection
		|| handle == BoardCardHandle::BottomConnection
		|| handle == BoardCardHandle::LeftConnection;
}

/// true для ручек-углов.
inline bool boardIsCornerHandle(BoardCardHandle handle) {
	return handle == BoardCardHandle::TopLeftCorner
		|| handle == BoardCardHandle::TopRightCorner
		|| handle == BoardCardHandle::BottomRightCorner
		|| handle == BoardCardHandle::BottomLeftCorner;
}

/// Точка угла карточки в координатах доски.
inline QPointF boardCardCornerPoint(const QRectF& rect, BoardCardHandle handle) {
	switch (handle) {
	case BoardCardHandle::TopLeftCorner:
		return rect.topLeft();
	case BoardCardHandle::TopRightCorner:
		return rect.topRight();
	case BoardCardHandle::BottomRightCorner:
		return rect.bottomRight();
	case BoardCardHandle::BottomLeftCorner:
		return rect.bottomLeft();
	default:
		return {};
	}
}

/// Точка соединения карточки в координатах доски.
inline QPointF boardCardConnectionPoint(const QRectF& rect, BoardCardHandle handle) {
	const QPointF center = rect.center();
	switch (handle) {
	case BoardCardHandle::TopConnection:
		return QPointF(center.x(), rect.top());
	case BoardCardHandle::RightConnection:
		return QPointF(rect.right(), center.y());
	case BoardCardHandle::BottomConnection:
		return QPointF(center.x(), rect.bottom());
	case BoardCardHandle::LeftConnection:
		return QPointF(rect.left(), center.y());
	default:
		return {};
	}
}

/// Направление выхода линии из точки соединения (единичный вектор).
inline QPointF boardConnectionDirection(BoardCardHandle handle) {
	switch (handle) {
	case BoardCardHandle::TopConnection:
		return QPointF(0.0, -1.0);
	case BoardCardHandle::RightConnection:
		return QPointF(1.0, 0.0);
	case BoardCardHandle::BottomConnection:
		return QPointF(0.0, 1.0);
	case BoardCardHandle::LeftConnection:
		return QPointF(-1.0, 0.0);
	default:
		return {};
	}
}

/// Флаги Qt для горизонтального выравнивания.
inline Qt::Alignment boardTextAlignment(BoardTextAlign align) {
	switch (align) {
	case BoardTextAlign::Left:
		return Qt::AlignLeft;
	case BoardTextAlign::Center:
		return Qt::AlignHCenter;
	case BoardTextAlign::Right:
		return Qt::AlignRight;
	}
	return Qt::AlignLeft;
}

/// Флаги Qt для вертикального выравнивания.
inline Qt::Alignment boardVerticalAlignment(BoardVerticalAlign align) {
	switch (align) {
	case BoardVerticalAlign::Top:
		return Qt::AlignTop;
	case BoardVerticalAlign::Middle:
		return Qt::AlignVCenter;
	case BoardVerticalAlign::Bottom:
		return Qt::AlignBottom;
	}
	return Qt::AlignTop;
}
