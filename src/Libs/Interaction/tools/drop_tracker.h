#pragma once

namespace Interaction {

class InputState;

/// Захват DnD-сессии. Создаётся ToolController::acceptDrop() и живёт в
/// ToolBox до drop/leave.
class DropTracker {
public:
	virtual ~DropTracker() = default;

	virtual void move(const InputState& inputState) = 0;
	virtual void leave(const InputState& inputState) = 0;
	virtual void drop(const InputState& inputState) = 0;
};

} // namespace Interaction
