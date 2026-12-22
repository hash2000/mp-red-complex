#pragma once
#include "Libs/Interaction/core/camera.h"
#include "Libs/Interaction/core/hit.h"

#include <QPointF>
#include <Qt>

namespace Interaction {

/// Неизменяемый снимок ввода для одного события.
///
/// Снимок собирается backend-адаптером через Builder и передаётся в
/// ToolBox/ToolChain по значению/константной ссылке. Инструменты не могут
/// изменить снимок: это исключает скрытые межсобытийные зависимости и делает
/// обработку детерминированной.
class InputState {
public:
	class Builder;

	InputState() = default;

	const QPointF& mousePosition() const {
		return _mousePosition;
	}

	const QPointF& mouseDelta() const {
		return _mouseDelta;
	}

	const QPointF& scrollDelta() const {
		return _scrollDelta;
	}

	qreal mouseX() const {
		return _mousePosition.x();
	}

	qreal mouseY() const {
		return _mousePosition.y();
	}

	qreal mouseDX() const {
		return _mouseDelta.x();
	}

	qreal mouseDY() const {
		return _mouseDelta.y();
	}

	qreal scrollX() const {
		return _scrollDelta.x();
	}

	qreal scrollY() const {
		return _scrollDelta.y();
	}

	Qt::KeyboardModifiers modifierKeys() const {
		return _modifierKeys;
	}

	Qt::MouseButtons mouseButtons() const {
		return _mouseButtons;
	}

	/// Qt::NoModifier означает «ни один модификатор не нажат» (полезно для
	/// проверки «голого» клика); для остальных значений проверяются все биты.
	bool modifierKeysPressed(Qt::KeyboardModifiers keys) const {
		if (keys == Qt::NoModifier) {
			return _modifierKeys == Qt::NoModifier;
		}
		return (_modifierKeys & keys) == keys;
	}

	/// Аналогично modifierKeysPressed: Qt::NoButton — «ни одна кнопка не нажата».
	bool mouseButtonPressed(Qt::MouseButtons buttons) const {
		if (buttons == Qt::NoButton) {
			return _mouseButtons == Qt::NoButton;
		}
		return (_mouseButtons & buttons) == buttons;
	}

	const Ray& pickRay() const {
		return _pickRay;
	}

	const PickResult& pickResult() const {
		return _pickResult;
	}

	const Camera* camera() const {
		return _camera;
	}

	bool dragging() const {
		return _dragging;
	}

private:
	QPointF _mousePosition;
	QPointF _mouseDelta;
	QPointF _scrollDelta;
	Qt::KeyboardModifiers _modifierKeys = Qt::NoModifier;
	Qt::MouseButtons _mouseButtons = Qt::NoButton;
	Ray _pickRay;
	PickResult _pickResult;
	const Camera* _camera = nullptr;
	bool _dragging = false;
};

/// Builder вынесен за пределы класса, чтобы хранить готовый InputState по
/// значению: на момент объявления члена тип уже должен быть полным.
class InputState::Builder {
public:
	Builder() = default;

	Builder& setMousePosition(const QPointF& position) {
		_state._mousePosition = position;
		return *this;
	}

	Builder& setMousePosition(qreal x, qreal y) {
		return setMousePosition(QPointF{x, y});
	}

	Builder& setMouseDelta(const QPointF& delta) {
		_state._mouseDelta = delta;
		return *this;
	}

	Builder& setMouseDelta(qreal dx, qreal dy) {
		return setMouseDelta(QPointF{dx, dy});
	}

	Builder& setScroll(const QPointF& delta) {
		_state._scrollDelta = delta;
		return *this;
	}

	Builder& setScroll(qreal x, qreal y) {
		return setScroll(QPointF{x, y});
	}

	Builder& setModifierKeys(Qt::KeyboardModifiers keys) {
		_state._modifierKeys = keys;
		return *this;
	}

	Builder& setMouseButtons(Qt::MouseButtons buttons) {
		_state._mouseButtons = buttons;
		return *this;
	}

	Builder& setPickRay(const Ray& ray) {
		_state._pickRay = ray;
		return *this;
	}

	Builder& setPickResult(const PickResult& result) {
		_state._pickResult = result;
		return *this;
	}

	Builder& setCamera(const Camera* camera) {
		_state._camera = camera;
		return *this;
	}

	Builder& setDragging(bool dragging) {
		_state._dragging = dragging;
		return *this;
	}

	InputState build() const {
		return _state;
	}

private:
	InputState _state;
};

} // namespace Interaction
