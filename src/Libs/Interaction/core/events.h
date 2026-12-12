#pragma once
#include <QPointF>
#include <Qt>

namespace Interaction {

/// Платформо-независимые события. Backend-адаптер переводит в них QMouseEvent,
/// QWheelEvent и т. п.; сами события используют типы Qt (QPointF,
/// Qt::MouseButton, Qt::KeyboardModifiers).

struct MouseEvent {
	enum class Type {
		Press,
		Release,
		Move,
		DoubleClick,
	};

	Type type = Type::Move;
	QPointF position;
	QPointF delta;
	Qt::MouseButton button = Qt::NoButton;
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

struct ScrollEvent {
	QPointF position;
	QPointF delta;
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

enum class GestureType {
	Pan,
	Zoom,
	Rotate,
	End,
};

struct GestureEvent {
	GestureType type = GestureType::Pan;
	QPointF position;
	QPointF delta;
	qreal scale = 1.0;
	qreal angle = 0.0;
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

/// Клавиатура намеренно не обслуживается инструментами (это слой actions).
/// KeyEvent нужен только для modifierKeyChange.
struct KeyEvent {
	int key = 0;
	bool pressed = false;
	Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

struct CancelEvent {
};

/// Интерфейс приёмника событий платформы. ViewConnector реализует его, а
/// backend-адаптер лишь конвертирует события и вызывает processEvent.
class EventProcessor {
public:
	virtual ~EventProcessor() = default;

	virtual void processEvent(const MouseEvent&) = 0;
	virtual void processEvent(const ScrollEvent&) = 0;
	virtual void processEvent(const GestureEvent&) = 0;
	virtual void processEvent(const KeyEvent&) = 0;
	virtual void processEvent(const CancelEvent&) = 0;
};

} // namespace Interaction
