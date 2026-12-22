#include "Libs/Interaction/tools/tool_controller.h"

namespace Interaction {

ToolController::~ToolController() = default;

void ToolController::refreshViews() {
	tool().refreshViews();
}

} // namespace Interaction
