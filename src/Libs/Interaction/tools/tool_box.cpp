#include "Libs/Interaction/tools/tool_box.h"

#include <QtGlobal>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Interaction {

ToolBox::ToolBox(QObject* parent)
	: QObject(parent) {
}

ToolBox::~ToolBox() = default;

void ToolBox::addTool(Tool& tool) {
	ensureTool(tool);
}

Tool& ToolBox::addTool(std::unique_ptr<Tool> tool) {
	if (!tool) {
		throw std::invalid_argument("ToolBox::addTool: tool must not be null");
	}

	Tool& reference = *tool;
	_ownedTools.push_back(std::move(tool));
	ensureTool(reference);
	return reference;
}

void ToolBox::ensureTool(Tool& tool) {
	if (std::find(_tools.begin(), _tools.end(), &tool) != _tools.end()) {
		return;
	}

	_tools.push_back(&tool);

	connect(&tool, &Tool::toolActivated, this, [this](Tool* activated) {
		onToolActivated(*activated);
	});
	connect(&tool, &Tool::toolDeactivated, this, [this](Tool* deactivated) {
		onToolDeactivated(*deactivated);
	});

	// Инструмент мог быть активирован до регистрации.
	if (tool.active() && !tool.initiallyActive()) {
		pushModal(tool);
	}
}

void ToolBox::onToolActivated(Tool& tool) {
	// Эксклюзивная группа может деактивировать сам tool (например, если он
	// подавлен другим участником), поэтому состояние перепроверяется.
	enforceExclusiveGroups(tool);
	if (!tool.active()) {
		return;
	}

	// Подавленный инструмент не может остаться активным, пока его ведущий
	// активен: иначе suppressWhileActive перестал бы быть контрактом.
	if (isSuppressedByActive(tool)) {
		tool.deactivate();
		return;
	}

	applySuppression(tool);
	if (!tool.active()) {
		return;
	}

	// Модальность задаётся при создании инструмента: Tool{false} — модальный,
	// Tool{true} — фоновый (камера/навигация) и в стек не попадает.
	if (!tool.initiallyActive()) {
		pushModal(tool);
	}
}

void ToolBox::onToolDeactivated(Tool& tool) {
	// Инвариант 5 действует и при прямом Tool::deactivate(): активный захват
	// не должен пережить деактивацию владеющего инструмента.
	if (_dragging) {
		cancelDragInternal();
	}

	removeModal(&tool);
	restoreSuppressed(tool);
}

void ToolBox::enforceExclusiveGroups(Tool& tool) {
	for (const auto& group : _exclusiveGroups) {
		if (std::find(group.begin(), group.end(), &tool) == group.end()) {
			continue;
		}

		for (Tool* member : group) {
			if (member != &tool && member->active()) {
				member->deactivate();
			}
		}
	}
}

bool ToolBox::isSuppressedByActive(const Tool& tool) const {
	for (const Suppression& suppression : _suppressions) {
		if (!suppression.primary->active()) {
			continue;
		}
		if (std::find(suppression.suppressed.begin(), suppression.suppressed.end(), &tool) != suppression.suppressed.end()) {
			return true;
		}
	}
	return false;
}

void ToolBox::applySuppression(Tool& tool) {
	for (const Suppression& suppression : _suppressions) {
		if (suppression.primary != &tool) {
			continue;
		}

		SuppressionState state;
		state.primary = &tool;
		for (Tool* suppressed : suppression.suppressed) {
			if (suppressed->active()) {
				state.wasActive.push_back(suppressed);
				suppressed->deactivate();
			}
		}

		if (!state.wasActive.empty()) {
			_suppressedActive.push_back(std::move(state));
		}
	}
}

void ToolBox::restoreSuppressed(Tool& tool) {
	// У одного ведущего может быть несколько зарегистрированных подавлений,
	// поэтому собираем и удаляем все его записи, а не только первую.
	std::vector<Tool*> toRestore;
	for (auto it = _suppressedActive.begin(); it != _suppressedActive.end();) {
		if (it->primary != &tool) {
			++it;
			continue;
		}

		toRestore.insert(toRestore.end(), it->wasActive.begin(), it->wasActive.end());
		it = _suppressedActive.erase(it);
	}

	if (_deactivatingAll) {
		return;
	}

	for (Tool* suppressed : toRestore) {
		if (!suppressed->active()) {
			suppressed->activate();
		}
	}
}

void ToolBox::pushModal(Tool& tool) {
	if (std::find(_modalStack.begin(), _modalStack.end(), &tool) == _modalStack.end()) {
		_modalStack.push_back(&tool);
	}
}

void ToolBox::removeModal(const Tool* tool) {
	const auto it = std::find(_modalStack.begin(), _modalStack.end(), tool);
	if (it != _modalStack.end()) {
		_modalStack.erase(it);
	}
}

Tool* ToolBox::topModal() {
	while (!_modalStack.empty() && !_modalStack.back()->active()) {
		_modalStack.pop_back();
	}
	return _modalStack.empty() ? nullptr : _modalStack.back();
}

void ToolBox::pick(ToolChain& chain, const InputState& inputState, PickResult& pickResult) {
	if (!_enabled) {
		return;
	}
	chain.pick(inputState, pickResult);
}

void ToolBox::mouseDown(ToolChain& chain, const InputState& inputState) const {
	if (!_enabled || _dragging) {
		return;
	}
	chain.mouseDown(inputState);
}

void ToolBox::mouseUp(ToolChain& chain, const InputState& inputState) const {
	if (!_enabled || _dragging) {
		return;
	}
	chain.mouseUp(inputState);
}

void ToolBox::mouseMove(ToolChain& chain, const InputState& inputState) {
	if (!_enabled) {
		return;
	}

	// Пока drag активен, движение принадлежит трекеру (Правило E).
	if (_dragTracker) {
		updateDrag(inputState);
		return;
	}

	chain.mouseMove(inputState);
}

void ToolBox::mouseScroll(ToolChain& chain, const InputState& inputState) {
	if (!_enabled) {
		return;
	}

	// Явное требование Правила E: scroll во время drag не попадает в цепочку.
	if (_dragTracker) {
		updateDrag(inputState);
		return;
	}

	chain.mouseScroll(inputState);
}

void ToolBox::modifierKeyChange(ToolChain& chain, const InputState& inputState) const {
	if (!_enabled) {
		return;
	}
	chain.modifierKeyChange(inputState);
}

bool ToolBox::mouseClick(ToolChain& chain, const InputState& inputState) const {
	if (!_enabled || _dragging) {
		return false;
	}
	return chain.mouseClick(inputState);
}

bool ToolBox::mouseDoubleClick(ToolChain& chain, const InputState& inputState) const {
	if (!_enabled || _dragging) {
		return false;
	}
	return chain.mouseDoubleClick(inputState);
}

void ToolBox::startMouseDrag(ToolChain& chain, const InputState& inputState) {
	if (!_enabled || _dragTracker || _gestureTracker) {
		return;
	}

	auto tracker = chain.acceptMouseDrag(inputState);
	if (!tracker) {
		return;
	}

	_dragTracker = std::move(tracker);
	_dragging = true;
}

bool ToolBox::mouseDrag(const InputState& inputState) {
	if (!_enabled) {
		return false;
	}
	return updateDrag(inputState);
}

bool ToolBox::updateDrag(const InputState& inputState) {
	if (!_dragTracker) {
		return false;
	}

	const bool keepGoing = _dragTracker->update(inputState);
	if (keepGoing) {
		return true;
	}

	// Контракт GestureTracker::update: false = завершение. ToolBox сам
	// вызывает end(), чтобы инструмент гарантированно освободил ресурсы.
	// Состояние сбрасывается до end(): end() вправе деактивировать Tool, и
	// вложенная нотификация не должна повторно отменять тот же захват.
	auto tracker = std::move(_dragTracker);
	_dragging = false;
	tracker->end(inputState);
	return false;
}

void ToolBox::endMouseDrag(const InputState& inputState) {
	if (!_enabled) {
		return;
	}

	if (_dragTracker) {
		auto tracker = std::move(_dragTracker);
		_dragging = false;
		tracker->end(inputState);
	}
	_dragging = false;
}

void ToolBox::cancelMouseDrag() {
	cancelDragInternal();
}

void ToolBox::cancelDragInternal() {
	if (_dragTracker) {
		auto tracker = std::move(_dragTracker);
		_dragging = false;
		tracker->cancel();
		return;
	}
	_dragging = false;
}

void ToolBox::startGesture(ToolChain& chain, const InputState& inputState) {
	if (!_enabled || _gestureTracker || _dragTracker) {
		return;
	}

	_gestureTracker = chain.acceptGesture(inputState);
}

bool ToolBox::updateGesture(const InputState& inputState) {
	if (!_enabled || !_gestureTracker) {
		return false;
	}

	if (_gestureTracker->update(inputState)) {
		return true;
	}

	// Тот же контракт, что и у drag: false завершает захват.
	auto tracker = std::move(_gestureTracker);
	tracker->end(inputState);
	return false;
}

void ToolBox::gesturePan(const InputState& inputState) {
	updateGesture(inputState);
}

void ToolBox::gestureZoom(const InputState& inputState) {
	updateGesture(inputState);
}

void ToolBox::gestureRotate(const InputState& inputState) {
	updateGesture(inputState);
}

void ToolBox::gestureEnd(const InputState& inputState) {
	if (!_enabled) {
		return;
	}

	if (_gestureTracker) {
		auto tracker = std::move(_gestureTracker);
		tracker->end(inputState);
	}
}

bool ToolBox::dragEnter(ToolChain& chain, const InputState& inputState, QStringView payload) {
	if (!_enabled) {
		return false;
	}

	auto tracker = chain.dragEnter(inputState, payload);
	if (!tracker) {
		// Отказ не трогает уже существующую DnD-сессию.
		return false;
	}

	if (_dropTracker) {
		_dropTracker->leave(inputState);
		_dropTracker.reset();
	}

	_dropTracker = std::move(tracker);
	return true;
}

void ToolBox::dragMove(const InputState& inputState) {
	if (!_enabled || !_dropTracker) {
		return;
	}
	_dropTracker->move(inputState);
}

void ToolBox::dragLeave(const InputState& inputState) {
	if (!_enabled || !_dropTracker) {
		return;
	}

	auto tracker = std::move(_dropTracker);
	tracker->leave(inputState);
}

bool ToolBox::dragDrop(const InputState& inputState) {
	if (!_enabled || !_dropTracker) {
		return false;
	}

	auto tracker = std::move(_dropTracker);
	tracker->drop(inputState);
	return true;
}

void ToolBox::setRenderOptions(ToolChain& chain, const InputState& inputState, RenderContext& context) {
	if (!_enabled) {
		return;
	}

	chain.setRenderOptions(inputState, context);

	if (_dragTracker) {
		_dragTracker->setRenderOptions(inputState, context);
	}

	if (_gestureTracker) {
		_gestureTracker->setRenderOptions(inputState, context);
	}
}

void ToolBox::renderTools(ToolChain& chain, const InputState& inputState, RenderContext& context, RenderBatch& batch) {
	if (!_enabled) {
		return;
	}

	chain.render(inputState, context, batch);

	if (_dragTracker) {
		_dragTracker->render(inputState, context, batch);
	}

	if (_gestureTracker) {
		_gestureTracker->render(inputState, context, batch);
	}
}

void ToolBox::toggleTool(Tool& tool) {
	if (!_enabled) {
		return;
	}

	ensureTool(tool);
	if (tool.active()) {
		deactivateTool(tool);
		return;
	}

	// Модальный стек пополняется в onToolActivated() по признаку
	// initiallyActive; повторный push здесь не нужен.
	tool.activate();
}

bool ToolBox::deactivateTool(Tool& tool) {
	if (!tool.active()) {
		return false;
	}

	// Инвариант: деактивация во время drag сначала отменяет drag.
	if (_dragging) {
		cancelDragInternal();
	}

	return tool.deactivate();
}

bool ToolBox::deactivateCurrentTool() {
	Tool* tool = topModal();
	if (!tool) {
		return false;
	}
	return deactivateTool(*tool);
}

void ToolBox::deactivateAllTools() {
	// Инвариант 5: любая деактивация во время drag сначала отменяет захват.
	if (_dragging) {
		cancelDragInternal();
	}

	_deactivatingAll = true;

	while (!_modalStack.empty()) {
		Tool* tool = _modalStack.back();
		_modalStack.pop_back();
		if (tool->active()) {
			tool->deactivate();
		}
	}

	for (Tool* tool : _tools) {
		if (tool->active()) {
			tool->deactivate();
		}
	}

	_suppressedActive.clear();
	_deactivatingAll = false;
}

bool ToolBox::enabled() const {
	return _enabled;
}

void ToolBox::enable() {
	_enabled = true;
}

void ToolBox::disable() {
	Q_ASSERT_X(!dragging(), "ToolBox::disable", "forbidden while dragging");
	if (dragging()) {
		return;
	}
	_enabled = false;
}

bool ToolBox::selectionOwnedByTool() const {
	if (!_enabled) {
		return false;
	}

	for (Tool* tool : _tools) {
		if (tool->active() && tool->ownsSelection()) {
			return true;
		}
	}
	return false;
}

bool ToolBox::dragging() const {
	return _dragging;
}

bool ToolBox::cancel(ToolChain& chain) {
	if (!_enabled) {
		return false;
	}

	// Правило F, шаг 1: активный drag отменяется до любых других действий.
	if (_dragTracker) {
		cancelDragInternal();
		return true;
	}

	// Шаг 2: цепочка может обработать отмену (short-circuit).
	if (chain.cancel()) {
		return true;
	}

	// Шаг 3: иначе гасим верхний модальный инструмент.
	return deactivateCurrentTool();
}

} // namespace Interaction
