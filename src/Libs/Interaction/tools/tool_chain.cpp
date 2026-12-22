#include "Libs/Interaction/tools/tool_chain.h"

#include <QtGlobal>

#include <utility>

namespace Interaction {

namespace {

template <typename Controllers, typename Function>
void forEachActive(Controllers& controllers, Function&& function) {
	for (auto& controller : controllers) {
		if (controller && controller->tool().active()) {
			function(*controller);
		}
	}
}

} // namespace

ToolChain::ToolChain() = default;
ToolChain::~ToolChain() = default;

ToolChain::ToolChain(ToolChain&&) noexcept = default;
ToolChain& ToolChain::operator=(ToolChain&&) noexcept = default;

void ToolChain::append(std::unique_ptr<ToolController> controller) {
	Q_ASSERT_X(controller, "ToolChain::append", "ToolChain cannot contain nullptr");
	if (!controller) {
		return;
	}
	_controllers.push_back(std::move(controller));
}

void ToolChain::pick(const InputState& inputState, PickResult& pickResult) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.pick(inputState, pickResult);
	});
}

void ToolChain::modifierKeyChange(const InputState& inputState) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.modifierKeyChange(inputState);
	});
}

void ToolChain::mouseDown(const InputState& inputState) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.mouseDown(inputState);
	});
}

void ToolChain::mouseUp(const InputState& inputState) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.mouseUp(inputState);
	});
}

void ToolChain::mouseMove(const InputState& inputState) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.mouseMove(inputState);
	});
}

void ToolChain::mouseScroll(const InputState& inputState) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.mouseScroll(inputState);
	});
}

void ToolChain::setRenderOptions(const InputState& inputState, RenderContext& context) const {
	forEachActive(_controllers, [&](const ToolController& controller) {
		controller.setRenderOptions(inputState, context);
	});
}

void ToolChain::render(const InputState& inputState, RenderContext& context, RenderBatch& batch) {
	forEachActive(_controllers, [&](ToolController& controller) {
		controller.render(inputState, context, batch);
	});
}

bool ToolChain::mouseClick(const InputState& inputState) {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (controller->mouseClick(inputState)) {
			return true;
		}
	}
	return false;
}

bool ToolChain::mouseDoubleClick(const InputState& inputState) {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (controller->mouseDoubleClick(inputState)) {
			return true;
		}
	}
	return false;
}

std::unique_ptr<GestureTracker> ToolChain::acceptMouseDrag(const InputState& inputState) {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (auto tracker = controller->acceptMouseDrag(inputState)) {
			return tracker;
		}
	}
	return nullptr;
}

std::unique_ptr<GestureTracker> ToolChain::acceptGesture(const InputState& inputState) {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (auto tracker = controller->acceptGesture(inputState)) {
			return tracker;
		}
	}
	return nullptr;
}

bool ToolChain::shouldAcceptDrop(const InputState& inputState, QStringView payload) const {
	for (const auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (controller->shouldAcceptDrop(inputState, payload)) {
			return true;
		}
	}
	return false;
}

std::unique_ptr<DropTracker> ToolChain::dragEnter(const InputState& inputState, QStringView payload) {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}

		// shouldAcceptDrop — дешёвая проверка готовности; acceptDrop создаёт
		// трекер. Оба обработчика подчиняются Правилу B.
		if (!controller->shouldAcceptDrop(inputState, payload)) {
			continue;
		}

		if (auto tracker = controller->acceptDrop(inputState, payload)) {
			return tracker;
		}
	}
	return nullptr;
}

bool ToolChain::cancel() {
	for (auto& controller : _controllers) {
		if (!controller || !controller->tool().active()) {
			continue;
		}
		if (controller->cancel()) {
			return true;
		}
	}
	return false;
}

} // namespace Interaction
