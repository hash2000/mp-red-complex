#include "test_framework.h"
#include "test_support.h"

#include <QString>

#include <memory>
#include <string>
#include <vector>

ITEST_CASE(test_exclusive_tool_group) {
	itest::SpyTool a{true};
	itest::SpyTool b{false};
	itest::SpyTool c{false};

	int deactivatedCount = 0;
	QMetaObject::Connection connection = QObject::connect(
		&a,
		&Interaction::Tool::toolDeactivated,
		[&deactivatedCount](Interaction::Tool*) {
			deactivatedCount++;
		});

	Interaction::ToolBox box;
	box.addExclusiveToolGroup(a, b, c);

	ITEST_CHECK(a.active());
	ITEST_CHECK(b.activate());
	ITEST_CHECK(!a.active());
	ITEST_CHECK(b.active());
	ITEST_CHECK(!c.active());
	ITEST_CHECK_EQ(deactivatedCount, 1);

	ITEST_CHECK(c.activate());
	ITEST_CHECK(!b.active());
	ITEST_CHECK(c.active());
	ITEST_CHECK_EQ(deactivatedCount, 1);

	QObject::disconnect(connection);
}

ITEST_CASE(test_suppress_while_active_restores_previous_state) {
	itest::SpyTool primary{false};
	itest::SpyTool suppressed{true};
	itest::SpyTool background{false};

	Interaction::ToolBox box;
	box.addTool(primary);
	box.addTool(suppressed);
	box.addTool(background);
	box.suppressWhileActive(primary, suppressed, background);

	ITEST_CHECK(primary.activate());
	ITEST_CHECK(primary.active());
	ITEST_CHECK(!suppressed.active());
	ITEST_CHECK(!background.active());

	ITEST_CHECK(primary.deactivate());
	ITEST_CHECK(!primary.active());
	ITEST_CHECK(suppressed.active());
	ITEST_CHECK(!background.active());

	// Повторная активация снова подавляет и снова восстанавливает.
	ITEST_CHECK(primary.activate());
	ITEST_CHECK(!suppressed.active());
	ITEST_CHECK(primary.deactivate());
	ITEST_CHECK(suppressed.active());
}

ITEST_CASE(test_suppressed_tool_cannot_stay_active) {
	itest::SpyTool primary{true};
	itest::SpyTool suppressed{true};

	Interaction::ToolBox box;
	box.addTool(primary);
	box.addTool(suppressed);

	// Регистрация при уже активном ведущем применяет подавление сразу.
	box.suppressWhileActive(primary, suppressed);
	ITEST_CHECK(!suppressed.active());

	// Попытка активировать подавленный инструмент немедленно откатывается.
	suppressed.activate();
	ITEST_CHECK(!suppressed.active());

	ITEST_CHECK(primary.deactivate());
	ITEST_CHECK(suppressed.active());
}

ITEST_CASE(test_toggle_tool_twice_empties_modal_stack) {
	itest::SpyTool tool{false};
	Interaction::ToolBox box;
	box.addTool(tool);

	box.toggleTool(tool);
	ITEST_CHECK(tool.active());
	box.toggleTool(tool);
	ITEST_CHECK(!tool.active());

	// Стек модальных пуст: деактивировать больше нечего.
	ITEST_CHECK(!box.deactivateCurrentTool());
}

ITEST_CASE(test_drag_lifecycle_update_and_end) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->dragEnabled = true;
	controller->dragUpdateResult = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	const Interaction::InputState startState = itest::makeInputState(QPointF(1.0, 2.0));
	box.startMouseDrag(chain, startState);
	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);

	const Interaction::InputState moveState = itest::makeInputState(QPointF(3.0, 4.0), QPointF(), Qt::NoModifier, Qt::LeftButton, true);
	ITEST_CHECK(box.mouseDrag(moveState));
	ITEST_CHECK_EQ(tracker->updates, 1);
	ITEST_CHECK_EQ(tracker->ends, 0);

	box.endMouseDrag(moveState);
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->ends, 1);

	// update() == false означает завершение: ToolBox сам вызывает end().
	controller->dragUpdateResult = false;
	box.startMouseDrag(chain, startState);
	auto failingTracker = controller->lastGestureStats;
	ITEST_CHECK(failingTracker != nullptr);
	ITEST_CHECK(!box.mouseDrag(moveState));
	ITEST_CHECK_EQ(failingTracker->updates, 1);
	ITEST_CHECK_EQ(failingTracker->ends, 1);
	ITEST_CHECK(!box.dragging());
}

ITEST_CASE(test_deactivate_owner_cancels_drag_first) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->dragEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	box.startMouseDrag(chain, itest::makeInputState());
	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);

	ITEST_CHECK(box.deactivateTool(tool));
	ITEST_CHECK(!tool.active());
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->cancels, 1);
	ITEST_CHECK_EQ(tracker->ends, 0);
}

ITEST_CASE(test_direct_tool_deactivate_cancels_drag) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->dragEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	box.startMouseDrag(chain, itest::makeInputState());
	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);

	// Прямой вызов Tool::deactivate(), без ToolBox::deactivateTool().
	ITEST_CHECK(tool.deactivate());
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->cancels, 1);
}

ITEST_CASE(test_box_mouse_handlers_enabled) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("mouse", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->clickResult = true;
	controller->doubleClickResult = true;
	controller->dragEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	const Interaction::InputState inputState = itest::makeInputState();
	Interaction::PickResult result;
	box.pick(chain, inputState, result);
	box.mouseDown(chain, inputState);
	box.mouseUp(chain, inputState);
	box.mouseMove(chain, inputState);
	box.mouseScroll(chain, inputState);
	box.modifierKeyChange(chain, inputState);
	ITEST_CHECK(box.mouseClick(chain, inputState));
	ITEST_CHECK(box.mouseDoubleClick(chain, inputState));

	ITEST_CHECK_EQ(controller->counts.pick, 1);
	ITEST_CHECK_EQ(controller->counts.mouseDown, 1);
	ITEST_CHECK_EQ(controller->counts.mouseUp, 1);
	ITEST_CHECK_EQ(controller->counts.mouseMove, 1);
	ITEST_CHECK_EQ(controller->counts.mouseScroll, 1);
	ITEST_CHECK_EQ(controller->counts.modifierKeyChange, 1);
	ITEST_CHECK_EQ(controller->counts.mouseClick, 1);
	ITEST_CHECK_EQ(controller->counts.mouseDoubleClick, 1);

	// Прямая отмена drag, без участия цепочки.
	box.startMouseDrag(chain, inputState);
	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);
	box.cancelMouseDrag();
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->cancels, 1);
}

ITEST_CASE(test_cancel_order_drag_chain_modal) {
	{
		itest::SpyTool tool{true};
		auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
		itest::SpyController* controller = controllerOwner.get();
		controller->dragEnabled = true;

		Interaction::ToolBox box;
		box.addTool(tool);
		Interaction::ToolChain chain;
		chain.append(std::move(controllerOwner));

		box.startMouseDrag(chain, itest::makeInputState());
		auto tracker = controller->lastGestureStats;
		ITEST_CHECK(tracker != nullptr);
		ITEST_CHECK(box.cancel(chain));
		ITEST_CHECK_EQ(tracker->cancels, 1);
		ITEST_CHECK(!box.dragging());
		ITEST_CHECK(tool.active());
	}

	{
		itest::SpyTool tool{true};
		auto controllerOwner = std::make_unique<itest::SpyController>("chain", tool);
		itest::SpyController* controller = controllerOwner.get();
		controller->cancelResult = true;

		Interaction::ToolBox box;
		box.addTool(tool);
		Interaction::ToolChain chain;
		chain.append(std::move(controllerOwner));

		ITEST_CHECK(box.cancel(chain));
		ITEST_CHECK(tool.active());
		ITEST_CHECK_EQ(controller->counts.cancel, 1);
	}

	{
		itest::SpyTool first{false};
		itest::SpyTool second{false};
		auto firstOwner = std::make_unique<itest::SpyController>("first", first);
		auto secondOwner = std::make_unique<itest::SpyController>("second", second);
		itest::SpyController* firstController = firstOwner.get();
		itest::SpyController* secondController = secondOwner.get();

		Interaction::ToolBox box;
		box.addTool(first);
		box.addTool(second);
		box.toggleTool(first);
		box.toggleTool(second);
		Interaction::ToolChain chain;
		chain.append(std::move(firstOwner));
		chain.append(std::move(secondOwner));

		ITEST_CHECK(first.active());
		ITEST_CHECK(second.active());
		ITEST_CHECK(box.cancel(chain));
		ITEST_CHECK_EQ(firstController->counts.cancel, 1);
		ITEST_CHECK_EQ(secondController->counts.cancel, 1);
		ITEST_CHECK(first.active());
		ITEST_CHECK(!second.active());
	}
}

ITEST_CASE(test_disable_ignores_everything) {
	itest::SpyTool tool{true};
	tool.ownsSelectionValue = true;
	auto controllerOwner = std::make_unique<itest::SpyController>("spy", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->clickResult = true;
	controller->doubleClickResult = true;
	controller->dragEnabled = true;
	controller->gestureEnabled = true;
	controller->shouldDrop = true;
	controller->acceptDropEnabled = true;
	controller->cancelResult = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	box.disable();
	ITEST_CHECK(!box.enabled());
	ITEST_CHECK(!box.selectionOwnedByTool());

	const Interaction::InputState inputState = itest::makeInputState(QPointF(), QPointF(), Qt::NoModifier, Qt::LeftButton);
	Interaction::PickResult result;
	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;

	box.pick(chain, inputState, result);
	box.mouseDown(chain, inputState);
	box.mouseUp(chain, inputState);
	box.mouseMove(chain, inputState);
	box.mouseScroll(chain, inputState);
	box.modifierKeyChange(chain, inputState);
	ITEST_CHECK(!box.mouseClick(chain, inputState));
	ITEST_CHECK(!box.mouseDoubleClick(chain, inputState));
	box.startMouseDrag(chain, inputState);
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK(!box.mouseDrag(inputState));
	box.endMouseDrag(inputState);
	box.cancelMouseDrag();
	box.startGesture(chain, inputState);
	box.gesturePan(inputState);
	box.gestureZoom(inputState);
	box.gestureRotate(inputState);
	box.gestureEnd(inputState);
	ITEST_CHECK(!box.dragEnter(chain, inputState, QStringLiteral("payload")));
	box.dragMove(inputState);
	box.dragLeave(inputState);
	ITEST_CHECK(!box.dragDrop(inputState));
	box.setRenderOptions(chain, inputState, renderContext);
	box.renderTools(chain, inputState, renderContext, renderBatch);
	box.startMouseDrag(chain, inputState);
	ITEST_CHECK(!box.cancel(chain));
	box.toggleTool(tool);
	ITEST_CHECK(tool.active());

	ITEST_CHECK_EQ(controller->counts.pick, 0);
	ITEST_CHECK_EQ(controller->counts.modifierKeyChange, 0);
	ITEST_CHECK_EQ(controller->counts.mouseDown, 0);
	ITEST_CHECK_EQ(controller->counts.mouseUp, 0);
	ITEST_CHECK_EQ(controller->counts.mouseClick, 0);
	ITEST_CHECK_EQ(controller->counts.mouseDoubleClick, 0);
	ITEST_CHECK_EQ(controller->counts.mouseMove, 0);
	ITEST_CHECK_EQ(controller->counts.mouseScroll, 0);
	ITEST_CHECK_EQ(controller->counts.acceptMouseDrag, 0);
	ITEST_CHECK_EQ(controller->counts.acceptGesture, 0);
	ITEST_CHECK_EQ(controller->counts.shouldAcceptDrop, 0);
	ITEST_CHECK_EQ(controller->counts.acceptDrop, 0);
	ITEST_CHECK_EQ(controller->counts.setRenderOptions, 0);
	ITEST_CHECK_EQ(controller->counts.render, 0);
	ITEST_CHECK_EQ(controller->counts.cancel, 0);

	box.enable();
	ITEST_CHECK(box.enabled());
	ITEST_CHECK(box.selectionOwnedByTool());
	box.mouseDown(chain, inputState);
	ITEST_CHECK_EQ(controller->counts.mouseDown, 1);
}

ITEST_CASE(test_drop_rejected_by_all_keeps_state) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drop", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->shouldDrop = false;
	controller->acceptDropEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	const Interaction::InputState inputState = itest::makeInputState();
	ITEST_CHECK(!box.dragEnter(chain, inputState, QStringLiteral("entity:light")));
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(controller->counts.shouldAcceptDrop, 1);
	ITEST_CHECK_EQ(controller->counts.acceptDrop, 0);

	// Состояние не меняется: move/leave/drop не доходят ни до кого.
	box.dragMove(inputState);
	box.dragLeave(inputState);
	ITEST_CHECK(!box.dragDrop(inputState));

	ITEST_CHECK(chain.dragEnter(inputState, QStringLiteral("entity:light")) == nullptr);
}

ITEST_CASE(test_drop_tracker_lifecycle) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drop", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->shouldDrop = true;
	controller->acceptDropEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	const Interaction::InputState inputState = itest::makeInputState();
	ITEST_CHECK(box.dragEnter(chain, inputState, QStringLiteral("entity:light")));
	auto tracker = controller->lastDropStats;
	ITEST_CHECK(tracker != nullptr);

	box.dragMove(inputState);
	box.dragMove(inputState);
	ITEST_CHECK_EQ(tracker->moves, 2);

	// Отвергнутый повторный dragEnter не сбрасывает текущую сессию.
	controller->shouldDrop = false;
	ITEST_CHECK(!box.dragEnter(chain, inputState, QStringLiteral("entity:other")));
	box.dragMove(inputState);
	ITEST_CHECK_EQ(tracker->moves, 3);
	controller->shouldDrop = true;

	ITEST_CHECK(box.dragDrop(inputState));
	ITEST_CHECK_EQ(tracker->drops, 1);
	ITEST_CHECK(!box.dragDrop(inputState));

	ITEST_CHECK(box.dragEnter(chain, inputState, QStringLiteral("entity:light")));
	tracker = controller->lastDropStats;
	ITEST_CHECK(tracker != nullptr);
	box.dragLeave(inputState);
	ITEST_CHECK_EQ(tracker->leaves, 1);
	ITEST_CHECK(!box.dragDrop(inputState));
}

ITEST_CASE(test_gesture_lifecycle_and_tracker_rendering) {
	itest::SpyTool tool{true};
	std::vector<std::string> log;
	auto controllerOwner = std::make_unique<itest::SpyController>("gesture", tool, &log);
	itest::SpyController* controller = controllerOwner.get();
	controller->gestureEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	const Interaction::InputState inputState = itest::makeInputState();
	box.startGesture(chain, inputState);
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);

	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;
	box.setRenderOptions(chain, inputState, renderContext);
	box.renderTools(chain, inputState, renderContext, renderBatch);
	ITEST_CHECK_EQ(tracker->renderOptionsCalls, 1);
	ITEST_CHECK_EQ(tracker->renderCalls, 1);

	box.gesturePan(inputState);
	box.gestureZoom(inputState);
	box.gestureRotate(inputState);
	ITEST_CHECK_EQ(tracker->updates, 3);
	ITEST_CHECK_EQ(tracker->ends, 0);

	box.gestureEnd(inputState);
	ITEST_CHECK_EQ(tracker->ends, 1);

	// update() == false завершает жест и вызывает end().
	controller->gestureUpdateResult = false;
	box.startGesture(chain, inputState);
	ITEST_CHECK(controller->lastGestureStats != nullptr);
	log.clear();
	box.gesturePan(inputState);
	ITEST_CHECK_EQ(log.size(), std::size_t{2});
	ITEST_CHECK_EQ(log[0], std::string{"gesture.gesture.update"});
	ITEST_CHECK_EQ(log[1], std::string{"gesture.gesture.end"});

	log.clear();
	box.gestureZoom(inputState);
	ITEST_CHECK(log.empty());
}

ITEST_CASE(test_owned_tool_registration) {
	Interaction::ToolBox box;
	auto owned = std::make_unique<itest::SpyTool>(true);
	itest::SpyTool* raw = owned.get();

	Interaction::Tool& reference = box.addTool(std::move(owned));
	ITEST_CHECK(&reference == raw);
	ITEST_CHECK(reference.active());
	ITEST_CHECK_EQ(raw->doActivateCalls, 0);

	box.deactivateAllTools();
	ITEST_CHECK(!reference.active());
	ITEST_CHECK_EQ(raw->doDeactivateCalls, 1);
}

ITEST_CASE(test_deactivate_all_cancels_drag) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->dragEnabled = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	Interaction::ToolChain chain;
	chain.append(std::move(controllerOwner));

	box.startMouseDrag(chain, itest::makeInputState());
	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);

	box.deactivateAllTools();
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->cancels, 1);
	ITEST_CHECK(!tool.active());
}

ITEST_CASE(test_modal_stack_uses_initially_active) {
	itest::SpyTool modal{false};
	itest::SpyTool background{true};

	Interaction::ToolBox box;
	box.addTool(modal);
	box.addTool(background);

	ITEST_CHECK(modal.activate());
	ITEST_CHECK(box.deactivateCurrentTool());
	ITEST_CHECK(!modal.active());
	ITEST_CHECK(background.active());

	// Фоновый Tool{true} в модальный стек не попадает.
	ITEST_CHECK(!box.deactivateCurrentTool());
	ITEST_CHECK(background.active());

	// Модальный инструмент, активированный до регистрации, тоже учитывается.
	itest::SpyTool preActivated{false};
	ITEST_CHECK(preActivated.activate());
	box.addTool(preActivated);
	ITEST_CHECK(box.deactivateCurrentTool());
	ITEST_CHECK(!preActivated.active());
}

ITEST_CASE(test_selection_ownership) {
	itest::SpyTool tool{true};
	tool.ownsSelectionValue = true;

	Interaction::ToolBox box;
	box.addTool(tool);
	ITEST_CHECK(box.selectionOwnedByTool());

	box.deactivateTool(tool);
	ITEST_CHECK(!box.selectionOwnedByTool());

	tool.ownsSelectionValue = false;
	tool.activate();
	ITEST_CHECK(!box.selectionOwnedByTool());
}

ITEST_CASE(test_deactivate_all_tools) {
	itest::SpyTool primary{false};
	itest::SpyTool suppressed{true};
	itest::SpyTool other{false};

	Interaction::ToolBox box;
	box.addTool(primary);
	box.addTool(suppressed);
	box.addTool(other);
	box.suppressWhileActive(primary, suppressed);

	primary.activate();
	ITEST_CHECK(!suppressed.active());
	other.activate();
	ITEST_CHECK(other.active());

	box.deactivateAllTools();
	ITEST_CHECK(!primary.active());
	ITEST_CHECK(!suppressed.active());
	ITEST_CHECK(!other.active());
	ITEST_CHECK(!box.deactivateCurrentTool());
}
