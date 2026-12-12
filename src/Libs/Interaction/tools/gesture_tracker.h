#pragma once

namespace Interaction {

class InputState;
class RenderContext;
class RenderBatch;

/// Захват drag/жеста. Возвращается из ToolController::acceptMouseDrag() или
/// acceptGesture() и монопольно принадлежит ToolBox до end/cancel.
///
/// Контракт update(): false означает «захват завершён»; ToolBox сам вызовет
/// end(inputState) и освободит трекер. Возвращать false из update и не ждать
/// end — типичная ошибка, из-за которой drag «не завершается».
class GestureTracker {
public:
	virtual ~GestureTracker() = default;

	virtual bool update(const InputState& inputState) = 0;
	virtual void end(const InputState& inputState) = 0;
	virtual void cancel() = 0;

	virtual void setRenderOptions(const InputState&, RenderContext&) const {
	}

	virtual void render(const InputState&, RenderContext&, RenderBatch&) {
	}
};

} // namespace Interaction
