#pragma once
#include "Libs/Interaction/tools/drop_tracker.h"
#include "Libs/Interaction/tools/gesture_tracker.h"
#include "Libs/Interaction/core/input_state.h"
#include "Libs/Interaction/core/render.h"
#include "Libs/Interaction/tools/tool.h"

#include <QStringView>

#include <memory>

namespace Interaction {

/// Адаптер Tool к событиям одного вида. Контроллер НЕ владеет Tool: он хранит
/// ссылку/указатель, а жизненным циклом инструмента управляет ToolBox или
/// приложение. Контроллеры принадлежат владельцу вида (ViewConnector).
///
/// Семантика возвратов:
///   - void-методы — fan-out (Правило A);
///   - bool/unique_ptr-методы — short-circuit (Правило B).
class ToolController {
public:
	virtual ~ToolController();

	ToolController(const ToolController&) = delete;
	ToolController& operator=(const ToolController&) = delete;
	ToolController(ToolController&&) = delete;
	ToolController& operator=(ToolController&&) = delete;

	virtual Tool& tool() = 0;
	virtual const Tool& tool() const = 0;

	virtual void pick(const InputState&, PickResult&) {
	}

	virtual void modifierKeyChange(const InputState&) {
	}

	virtual void mouseDown(const InputState&) {
	}

	virtual void mouseUp(const InputState&) {
	}

	virtual bool mouseClick(const InputState&) {
		return false;
	}

	virtual bool mouseDoubleClick(const InputState&) {
		return false;
	}

	virtual void mouseMove(const InputState&) {
	}

	virtual void mouseScroll(const InputState&) {
	}

	virtual std::unique_ptr<GestureTracker> acceptMouseDrag(const InputState&) {
		return nullptr;
	}

	virtual std::unique_ptr<GestureTracker> acceptGesture(const InputState&) {
		return nullptr;
	}

	virtual bool shouldAcceptDrop(const InputState&, QStringView) const {
		return false;
	}

	virtual std::unique_ptr<DropTracker> acceptDrop(const InputState&, QStringView) {
		return nullptr;
	}

	virtual void setRenderOptions(const InputState&, RenderContext&) const {
	}

	virtual void render(const InputState&, RenderContext&, RenderBatch&) {
	}

	virtual bool cancel() {
		return false;
	}

protected:
	ToolController() = default;

	/// Просит вид перерисоваться через владельца инструмента.
	void refreshViews();
};

} // namespace Interaction
