#include "Libs/Interaction/views/view_connector.h"
#include "Libs/Interaction/tools/tool_box.h"

#include <QtGlobal>

namespace Interaction {

namespace {
constexpr qreal kDragThreshold = 3.0;
}

ViewConnector::ViewConnector() = default;
ViewConnector::~ViewConnector() = default;

void ViewConnector::setToolBox(ToolBox& toolBox) {
	Q_ASSERT_X(_toolBox == nullptr, "ViewConnector::setToolBox", "must be called once");
	_toolBox = &toolBox;
}

ToolBox* ViewConnector::toolBox() const {
	return _toolBox;
}

void ViewConnector::addToolController(std::unique_ptr<ToolController> controller) {
	_chain.append(std::move(controller));
}

ToolChain& ViewConnector::toolChain() {
	return _chain;
}

const Ray& ViewConnector::pickRay() const {
	return _pickRay;
}

const PickResult& ViewConnector::pickResult() const {
	return _pickResult;
}

void ViewConnector::updatePickResult() {
	const PickRequest request = pickRequest(_mousePosition);
	_pickRay = request.ray;
	_camera = request.camera;

	// Правило G: базовые хиты вида, затем хиты активных инструментов.
	_pickResult = pick(_pickRay);
	if (_toolBox) {
		// InputState на этом шаге содержит уже собранный базовый результат;
		// контроллеры добавляют в него свои хэндлы.
		_toolBox->pick(_chain, makeInputState(), _pickResult);
	}
}

InputState ViewConnector::makeInputState() const {
	return InputState::Builder{}
		.setMousePosition(_mousePosition)
		.setMouseDelta(_mouseDelta)
		.setScroll(_scrollDelta)
		.setModifierKeys(_modifierKeys)
		.setMouseButtons(_mouseButtons)
		.setPickRay(_pickRay)
		.setPickResult(_pickResult)
		.setCamera(_camera)
		.setDragging(_toolBox ? _toolBox->dragging() : false)
		.build();
}

void ViewConnector::updateMousePosition(const MouseEvent& event) {
	const QPointF oldPosition = _mousePosition;
	_mousePosition = event.position;

	if (!event.delta.isNull()) {
		_mouseDelta = event.delta;
	}
	else {
		_mouseDelta = _mousePosition - oldPosition;
	}
}

void ViewConnector::processEvent(const MouseEvent& event) {
	if (event.type == MouseEvent::Type::Move) {
		updateMousePosition(event);
		_modifierKeys = event.modifiers;
		updatePickResult();

		if (!_toolBox) {
			return;
		}

		if (_toolBox->dragging()) {
			_toolBox->mouseDrag(makeInputState());
			return;
		}

		// Drag начинается не на press, а после порога движения: так клик не
		// превращается в микроперетаскивание.
		if (_pressValid && _mouseButtons != Qt::NoButton && !_dragStarted) {
			const QPointF delta = _mousePosition - _pressPosition;
			if (QPointF::dotProduct(delta, delta) >= kDragThreshold * kDragThreshold) {
				const QPointF currentPosition = _mousePosition;

				// §8.4: на drag-start возвращаем курсор в точку клика и
				// пере-пикиваем, чтобы тащился тот объект, который был под
				// курсором при нажатии.
				_mousePosition = _pressPosition;
				updatePickResult();
				const InputState pressState = makeInputState();
				_toolBox->startMouseDrag(_chain, pressState);

				_mousePosition = currentPosition;
				updatePickResult();

				if (_toolBox->dragging()) {
					_dragStarted = true;
					_toolBox->mouseDrag(makeInputState());
					return;
				}
			}
		}

		_toolBox->mouseMove(_chain, makeInputState());
		return;
	}

	if (event.type == MouseEvent::Type::Press) {
		if (event.button == Qt::NoButton) {
			return;
		}

		updateMousePosition(event);
		_modifierKeys = event.modifiers;
		_mouseButtons |= Qt::MouseButtons(event.button);
		_pressPosition = _mousePosition;
		_pressButton = event.button;
		_pressValid = true;
		_dragStarted = false;

		// §8.4: на press пикинг обновляется ДО mouseDown.
		updatePickResult();
		if (_toolBox) {
			_toolBox->mouseDown(_chain, makeInputState());
		}
		return;
	}

	if (event.type == MouseEvent::Type::DoubleClick) {
		updateMousePosition(event);
		_modifierKeys = event.modifiers;
		updatePickResult();
		if (_toolBox) {
			_toolBox->mouseDoubleClick(_chain, makeInputState());
		}
		return;
	}

	// Release.
	updateMousePosition(event);
	_modifierKeys = event.modifiers;
	if (event.button != Qt::NoButton) {
		_mouseButtons &= ~Qt::MouseButtons(event.button);
	}

	if (_toolBox && _toolBox->dragging()) {
		_toolBox->endMouseDrag(makeInputState());
		_pressValid = false;
		_dragStarted = false;
		return;
	}

	updatePickResult();
	if (!_toolBox) {
		_pressValid = false;
		_dragStarted = false;
		return;
	}

	_toolBox->mouseUp(_chain, makeInputState());

	const bool sameButton = _pressValid && event.button != Qt::NoButton && _pressButton == event.button;
	const QPointF delta = _mousePosition - _pressPosition;
	const bool withinThreshold = QPointF::dotProduct(delta, delta) < kDragThreshold * kDragThreshold;

	if (sameButton && withinThreshold && !_dragStarted) {
		_toolBox->mouseClick(_chain, makeInputState());
	}

	_pressValid = false;
	_dragStarted = false;
}

void ViewConnector::processEvent(const ScrollEvent& event) {
	_mousePosition = event.position;
	_modifierKeys = event.modifiers;
	_scrollDelta = event.delta;

	updatePickResult();
	if (_toolBox) {
		_toolBox->mouseScroll(_chain, makeInputState());
	}

	_scrollDelta = QPointF{};
}

void ViewConnector::processEvent(const GestureEvent& event) {
	_mousePosition = event.position;
	_mouseDelta = event.delta;
	_modifierKeys = event.modifiers;
	updatePickResult();

	if (!_toolBox) {
		return;
	}

	if (event.type == GestureType::End) {
		_toolBox->gestureEnd(makeInputState());
		_gestureActive = false;
		return;
	}

	if (!_gestureActive) {
		_toolBox->startGesture(_chain, makeInputState());
		_gestureActive = true;
	}

	switch (event.type) {
	case GestureType::Pan:
		_toolBox->gesturePan(makeInputState());
		break;
	case GestureType::Zoom:
		_toolBox->gestureZoom(makeInputState());
		break;
	case GestureType::Rotate:
		_toolBox->gestureRotate(makeInputState());
		break;
	case GestureType::End:
		break;
	}
}

void ViewConnector::processEvent(const KeyEvent& event) {
	// Инструменты не обрабатывают клавиатуру; событие нужно только для
	// своевременного modifierKeyChange.
	_modifierKeys = event.modifiers;
	if (_toolBox) {
		_toolBox->modifierKeyChange(_chain, makeInputState());
	}
}

void ViewConnector::processEvent(const CancelEvent&) {
	cancel();
}

bool ViewConnector::cancel() {
	return _toolBox ? _toolBox->cancel(_chain) : false;
}

bool ViewConnector::cancelDrag() {
	if (!_toolBox || !_toolBox->dragging()) {
		return false;
	}

	_toolBox->cancelMouseDrag();
	return true;
}

void ViewConnector::setRenderOptions(RenderContext& context) {
	if (!_toolBox) {
		return;
	}
	_toolBox->setRenderOptions(_chain, makeInputState(), context);
}

void ViewConnector::renderTools(RenderContext& context, RenderBatch& batch) {
	if (!_toolBox) {
		return;
	}
	_toolBox->renderTools(_chain, makeInputState(), context, batch);
}

bool ViewConnector::dragEnter(const QPointF& position, QStringView payload) {
	_mouseDelta = position - _mousePosition;
	_mousePosition = position;
	updatePickResult();

	if (!_toolBox) {
		return false;
	}
	return _toolBox->dragEnter(_chain, makeInputState(), payload);
}

void ViewConnector::dragMove(const QPointF& position) {
	_mouseDelta = position - _mousePosition;
	_mousePosition = position;
	updatePickResult();

	if (_toolBox) {
		_toolBox->dragMove(makeInputState());
	}
}

void ViewConnector::dragLeave() {
	if (_toolBox) {
		_toolBox->dragLeave(makeInputState());
	}
}

bool ViewConnector::dragDrop(const QPointF& position) {
	_mouseDelta = position - _mousePosition;
	_mousePosition = position;
	updatePickResult();

	if (!_toolBox) {
		return false;
	}
	return _toolBox->dragDrop(makeInputState());
}

void ViewConnector::doShowPopupMenu() {
}

} // namespace Interaction
