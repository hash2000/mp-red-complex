#pragma once
#include "Libs/Interaction/tools/tool_controller.h"

#include <QStringView>

#include <cstddef>
#include <memory>
#include <vector>

namespace Interaction {

/// Упорядоченная цепочка контроллеров одного вида.
///
/// ПУБЛИЧНЫЙ КОНТРАКТ ПРИОРИТЕТА (Правило D): порядок добавления — это
/// приоритет. Первый добавленный контроллер получает значимые события раньше
/// остальных; для fan-out методов он также вызывается первым. «Жадные»
/// инструменты (gizmo, кисти) добавляются последними, камера — первой.
///
/// В цепочке не может быть nullptr; добавление возможно только в конец.
/// Цепочка не владеет Tool, но владеет контроллерами.
class ToolChain {
public:
	ToolChain();
	~ToolChain();

	ToolChain(const ToolChain&) = delete;
	ToolChain& operator=(const ToolChain&) = delete;

	ToolChain(ToolChain&&) noexcept;
	ToolChain& operator=(ToolChain&&) noexcept;

	void append(std::unique_ptr<ToolController> controller);

	std::size_t size() const noexcept {
		return _controllers.size();
	}

	bool empty() const noexcept {
		return _controllers.empty();
	}

	/// Правило A: fan-out среди активных контроллеров.
	void pick(const InputState& inputState, PickResult& pickResult);
	void modifierKeyChange(const InputState& inputState);
	void mouseDown(const InputState& inputState);
	void mouseUp(const InputState& inputState);
	void mouseMove(const InputState& inputState);
	void mouseScroll(const InputState& inputState);
	void setRenderOptions(const InputState& inputState, RenderContext& context) const;
	void render(const InputState& inputState, RenderContext& context, RenderBatch& batch);

	/// Правило B: short-circuit на первом успехе.
	bool mouseClick(const InputState& inputState);
	bool mouseDoubleClick(const InputState& inputState);
	std::unique_ptr<GestureTracker> acceptMouseDrag(const InputState& inputState);
	std::unique_ptr<GestureTracker> acceptGesture(const InputState& inputState);
	bool shouldAcceptDrop(const InputState& inputState, QStringView payload) const;
	std::unique_ptr<DropTracker> dragEnter(const InputState& inputState, QStringView payload);
	bool cancel();

private:
	std::vector<std::unique_ptr<ToolController>> _controllers;
};

} // namespace Interaction
