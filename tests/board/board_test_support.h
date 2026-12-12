#pragma once
#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QWidget>

/// Отправить событие мыши виджету в локальных координатах.
inline void sendMouseEvent(QWidget* widget, QEvent::Type type,
	const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	QMouseEvent event(type, position,
		QPointF(widget->mapToGlobal(position.toPoint())),
		button, buttons, modifiers);
	QApplication::sendEvent(widget, &event);
}

inline void clickWidget(QWidget* widget, const QPointF& position,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	sendMouseEvent(widget, QEvent::MouseButtonPress, position,
		Qt::LeftButton, Qt::LeftButton, modifiers);
	sendMouseEvent(widget, QEvent::MouseButtonRelease, position,
		Qt::LeftButton, Qt::NoButton, modifiers);
}

inline void dragWidget(QWidget* widget, const QPointF& from, const QPointF& to,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	sendMouseEvent(widget, QEvent::MouseButtonPress, from,
		Qt::LeftButton, Qt::LeftButton, modifiers);
	sendMouseEvent(widget, QEvent::MouseMove, to,
		Qt::NoButton, Qt::LeftButton, modifiers);
	sendMouseEvent(widget, QEvent::MouseButtonRelease, to,
		Qt::LeftButton, Qt::NoButton, modifiers);
}

inline void sendWheelEvent(QWidget* widget, const QPointF& position,
	int angleDelta) {
	QWheelEvent event(position,
		QPointF(widget->mapToGlobal(position.toPoint())),
		QPoint(), QPoint(0, angleDelta),
		Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
	QApplication::sendEvent(widget, &event);
}
