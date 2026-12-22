#include "Libs/Interaction/tools/tool_controller_group.h"

#include <utility>

namespace Interaction {

ToolControllerGroup::ToolControllerGroup()
	: _ownedTool{std::make_unique<Tool>(true)}
	, _tool{_ownedTool.get()} {
}

ToolControllerGroup::ToolControllerGroup(Tool& tool)
	: _tool{&tool} {
}

ToolControllerGroup::~ToolControllerGroup() = default;

Tool& ToolControllerGroup::tool() {
	return *_tool;
}

const Tool& ToolControllerGroup::tool() const {
	return *_tool;
}

void ToolControllerGroup::addController(std::unique_ptr<ToolController> controller) {
	_chain.append(std::move(controller));
}

void ToolControllerGroup::pick(const InputState& inputState, PickResult& pickResult) {
	if (_tool->active()) {
		_chain.pick(inputState, pickResult);
	}
}

void ToolControllerGroup::modifierKeyChange(const InputState& inputState) {
	if (_tool->active()) {
		_chain.modifierKeyChange(inputState);
	}
}

void ToolControllerGroup::mouseDown(const InputState& inputState) {
	if (_tool->active()) {
		_chain.mouseDown(inputState);
	}
}

void ToolControllerGroup::mouseUp(const InputState& inputState) {
	if (_tool->active()) {
		_chain.mouseUp(inputState);
	}
}

bool ToolControllerGroup::mouseClick(const InputState& inputState) {
	return _tool->active() && _chain.mouseClick(inputState);
}

bool ToolControllerGroup::mouseDoubleClick(const InputState& inputState) {
	return _tool->active() && _chain.mouseDoubleClick(inputState);
}

void ToolControllerGroup::mouseMove(const InputState& inputState) {
	if (_tool->active()) {
		_chain.mouseMove(inputState);
	}
}

void ToolControllerGroup::mouseScroll(const InputState& inputState) {
	if (_tool->active()) {
		_chain.mouseScroll(inputState);
	}
}

std::unique_ptr<GestureTracker> ToolControllerGroup::acceptMouseDrag(const InputState& inputState) {
	if (!_tool->active() || !doShouldHandleMouseDrag(inputState)) {
		return nullptr;
	}
	return _chain.acceptMouseDrag(inputState);
}

std::unique_ptr<GestureTracker> ToolControllerGroup::acceptGesture(const InputState& inputState) {
	if (!_tool->active()) {
		return nullptr;
	}
	return _chain.acceptGesture(inputState);
}

bool ToolControllerGroup::shouldAcceptDrop(const InputState& inputState, QStringView payload) const {
	if (!_tool->active() || !doShouldAcceptDrop(inputState, payload)) {
		return false;
	}
	return _chain.shouldAcceptDrop(inputState, payload);
}

std::unique_ptr<DropTracker> ToolControllerGroup::acceptDrop(const InputState& inputState, QStringView payload) {
	if (!_tool->active() || !doShouldAcceptDrop(inputState, payload)) {
		return nullptr;
	}
	return _chain.dragEnter(inputState, payload);
}

void ToolControllerGroup::setRenderOptions(const InputState& inputState, RenderContext& context) const {
	if (_tool->active()) {
		_chain.setRenderOptions(inputState, context);
	}
}

void ToolControllerGroup::render(const InputState& inputState, RenderContext& context, RenderBatch& batch) {
	if (_tool->active()) {
		_chain.render(inputState, context, batch);
	}
}

bool ToolControllerGroup::cancel() {
	return _tool->active() && _chain.cancel();
}

bool ToolControllerGroup::doShouldAcceptDrop(const InputState&, QStringView) const {
	return true;
}

} // namespace Interaction
