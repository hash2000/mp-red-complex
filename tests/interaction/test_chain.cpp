#include "test_framework.h"
#include "test_support.h"

#include <QString>

#include <memory>
#include <string>
#include <vector>

namespace {

class TestGroup : public Interaction::ToolControllerGroup {
public:
	explicit TestGroup(Interaction::Tool& groupTool)
		: ToolControllerGroup{groupTool} {
	}

	using ToolControllerGroup::addController;

	bool vetoDrag = false;
	bool vetoDrop = false;

protected:
	bool doShouldHandleMouseDrag(const Interaction::InputState&) const override {
		return !vetoDrag;
	}

	bool doShouldAcceptDrop(const Interaction::InputState&, QStringView) const override {
		return !vetoDrop;
	}
};

} // namespace

ITEST_CASE(test_chain_pick_fanout_in_order) {
	itest::SpyTool a{true};
	itest::SpyTool b{true};
	itest::SpyTool c{true};
	std::vector<std::string> log;

	auto ca = std::make_unique<itest::SpyController>("a", a, &log);
	auto cb = std::make_unique<itest::SpyController>("b", b, &log);
	auto cc = std::make_unique<itest::SpyController>("c", c, &log);
	itest::SpyController* pa = ca.get();
	itest::SpyController* pb = cb.get();
	itest::SpyController* pc = cc.get();

	Interaction::ToolChain chain;
	chain.append(std::move(ca));
	chain.append(std::move(cb));
	chain.append(std::move(cc));

	ITEST_CHECK_EQ(chain.size(), std::size_t{3});
	ITEST_CHECK(!chain.empty());

	Interaction::PickResult result;
	chain.pick(itest::makeInputState(), result);

	ITEST_CHECK_EQ(pa->counts.pick, 1);
	ITEST_CHECK_EQ(pb->counts.pick, 1);
	ITEST_CHECK_EQ(pc->counts.pick, 1);
	ITEST_CHECK_EQ(log.size(), std::size_t{3});
	ITEST_CHECK_EQ(log[0], std::string{"a.pick"});
	ITEST_CHECK_EQ(log[1], std::string{"b.pick"});
	ITEST_CHECK_EQ(log[2], std::string{"c.pick"});
}

ITEST_CASE(test_chain_void_handlers_fanout) {
	itest::SpyTool a{true};
	itest::SpyTool b{true};
	itest::SpyTool c{true};
	std::vector<std::string> log;

	auto ca = std::make_unique<itest::SpyController>("a", a, &log);
	auto cb = std::make_unique<itest::SpyController>("b", b, &log);
	auto cc = std::make_unique<itest::SpyController>("c", c, &log);
	itest::SpyController* pa = ca.get();
	itest::SpyController* pb = cb.get();
	itest::SpyController* pc = cc.get();

	Interaction::ToolChain chain;
	chain.append(std::move(ca));
	chain.append(std::move(cb));
	chain.append(std::move(cc));

	const Interaction::InputState inputState = itest::makeInputState();
	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;

	auto reset = [&]() {
		log.clear();
		pa->counts = itest::SpyController::Counts{};
		pb->counts = itest::SpyController::Counts{};
		pc->counts = itest::SpyController::Counts{};
	};

	auto checkFanout = [&](const char* method) {
		ITEST_CHECK_EQ(log.size(), std::size_t{3});
		ITEST_CHECK_EQ(log[0], std::string{"a."} + method);
		ITEST_CHECK_EQ(log[1], std::string{"b."} + method);
		ITEST_CHECK_EQ(log[2], std::string{"c."} + method);
	};

	reset();
	chain.mouseDown(inputState);
	ITEST_CHECK_EQ(pa->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pb->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pc->counts.mouseDown, 1);
	checkFanout("mouseDown");

	reset();
	chain.mouseUp(inputState);
	ITEST_CHECK_EQ(pa->counts.mouseUp, 1);
	ITEST_CHECK_EQ(pb->counts.mouseUp, 1);
	ITEST_CHECK_EQ(pc->counts.mouseUp, 1);
	checkFanout("mouseUp");

	reset();
	chain.mouseMove(inputState);
	ITEST_CHECK_EQ(pa->counts.mouseMove, 1);
	ITEST_CHECK_EQ(pb->counts.mouseMove, 1);
	ITEST_CHECK_EQ(pc->counts.mouseMove, 1);
	checkFanout("mouseMove");

	reset();
	chain.mouseScroll(inputState);
	ITEST_CHECK_EQ(pa->counts.mouseScroll, 1);
	ITEST_CHECK_EQ(pb->counts.mouseScroll, 1);
	ITEST_CHECK_EQ(pc->counts.mouseScroll, 1);
	checkFanout("mouseScroll");

	reset();
	chain.modifierKeyChange(inputState);
	ITEST_CHECK_EQ(pa->counts.modifierKeyChange, 1);
	ITEST_CHECK_EQ(pb->counts.modifierKeyChange, 1);
	ITEST_CHECK_EQ(pc->counts.modifierKeyChange, 1);
	checkFanout("modifierKeyChange");

	reset();
	chain.setRenderOptions(inputState, renderContext);
	ITEST_CHECK_EQ(pa->counts.setRenderOptions, 1);
	ITEST_CHECK_EQ(pb->counts.setRenderOptions, 1);
	ITEST_CHECK_EQ(pc->counts.setRenderOptions, 1);
	checkFanout("setRenderOptions");

	reset();
	chain.render(inputState, renderContext, renderBatch);
	ITEST_CHECK_EQ(pa->counts.render, 1);
	ITEST_CHECK_EQ(pb->counts.render, 1);
	ITEST_CHECK_EQ(pc->counts.render, 1);
	checkFanout("render");
}

ITEST_CASE(test_chain_inactive_controller_is_invisible) {
	itest::SpyTool a{true};
	itest::SpyTool b{false};
	itest::SpyTool c{true};
	std::vector<std::string> log;

	auto ca = std::make_unique<itest::SpyController>("a", a, &log);
	auto cb = std::make_unique<itest::SpyController>("b", b, &log);
	auto cc = std::make_unique<itest::SpyController>("c", c, &log);
	itest::SpyController* pa = ca.get();
	itest::SpyController* pb = cb.get();
	itest::SpyController* pc = cc.get();

	Interaction::ToolChain chain;
	chain.append(std::move(ca));
	chain.append(std::move(cb));
	chain.append(std::move(cc));

	const Interaction::InputState inputState = itest::makeInputState();
	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;

	Interaction::PickResult result;
	chain.pick(inputState, result);
	chain.mouseDown(inputState);
	chain.mouseUp(inputState);
	chain.mouseMove(inputState);
	chain.mouseScroll(inputState);
	chain.modifierKeyChange(inputState);
	chain.setRenderOptions(inputState, renderContext);
	chain.render(inputState, renderContext, renderBatch);
	chain.mouseClick(inputState);
	chain.mouseDoubleClick(inputState);
	chain.acceptMouseDrag(inputState);
	chain.acceptGesture(inputState);
	chain.shouldAcceptDrop(inputState, QStringLiteral("payload"));
	chain.cancel();

	ITEST_CHECK_EQ(pa->counts.pick, 1);
	ITEST_CHECK_EQ(pc->counts.pick, 1);
	ITEST_CHECK_EQ(pa->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pc->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pa->counts.mouseUp, 1);
	ITEST_CHECK_EQ(pc->counts.mouseUp, 1);

	ITEST_CHECK_EQ(pb->counts.pick, 0);
	ITEST_CHECK_EQ(pb->counts.modifierKeyChange, 0);
	ITEST_CHECK_EQ(pb->counts.mouseDown, 0);
	ITEST_CHECK_EQ(pb->counts.mouseUp, 0);
	ITEST_CHECK_EQ(pb->counts.mouseClick, 0);
	ITEST_CHECK_EQ(pb->counts.mouseDoubleClick, 0);
	ITEST_CHECK_EQ(pb->counts.mouseMove, 0);
	ITEST_CHECK_EQ(pb->counts.mouseScroll, 0);
	ITEST_CHECK_EQ(pb->counts.acceptMouseDrag, 0);
	ITEST_CHECK_EQ(pb->counts.acceptGesture, 0);
	ITEST_CHECK_EQ(pb->counts.shouldAcceptDrop, 0);
	ITEST_CHECK_EQ(pb->counts.acceptDrop, 0);
	ITEST_CHECK_EQ(pb->counts.setRenderOptions, 0);
	ITEST_CHECK_EQ(pb->counts.render, 0);
	ITEST_CHECK_EQ(pb->counts.cancel, 0);

	for (const std::string& entry : log) {
		ITEST_CHECK(entry.rfind("b.", 0) != 0);
	}
}

ITEST_CASE(test_chain_click_short_circuit) {
	itest::SpyTool a{true};
	itest::SpyTool b{true};
	itest::SpyTool c{true};
	std::vector<std::string> log;

	auto ca = std::make_unique<itest::SpyController>("a", a, &log);
	auto cb = std::make_unique<itest::SpyController>("b", b, &log);
	auto cc = std::make_unique<itest::SpyController>("c", c, &log);
	itest::SpyController* pa = ca.get();
	itest::SpyController* pb = cb.get();
	itest::SpyController* pc = cc.get();
	pa->clickResult = false;
	pb->clickResult = true;
	pc->clickResult = true;

	Interaction::ToolChain chain;
	chain.append(std::move(ca));
	chain.append(std::move(cb));
	chain.append(std::move(cc));

	const Interaction::InputState inputState = itest::makeInputState();
	ITEST_CHECK(chain.mouseClick(inputState));

	ITEST_CHECK_EQ(pa->counts.mouseClick, 1);
	ITEST_CHECK_EQ(pb->counts.mouseClick, 1);
	ITEST_CHECK_EQ(pc->counts.mouseClick, 0);
	ITEST_CHECK_EQ(log.size(), std::size_t{2});
	ITEST_CHECK_EQ(log[0], std::string{"a.mouseClick"});
	ITEST_CHECK_EQ(log[1], std::string{"b.mouseClick"});

	log.clear();
	pa->doubleClickResult = false;
	pb->doubleClickResult = false;
	pc->doubleClickResult = true;
	ITEST_CHECK(chain.mouseDoubleClick(inputState));
	ITEST_CHECK_EQ(pa->counts.mouseDoubleClick, 1);
	ITEST_CHECK_EQ(pb->counts.mouseDoubleClick, 1);
	ITEST_CHECK_EQ(pc->counts.mouseDoubleClick, 1);
}

ITEST_CASE(test_chain_short_circuit_handlers) {
	const Interaction::InputState inputState = itest::makeInputState();

	{
		itest::SpyTool a{true};
		itest::SpyTool b{true};
		itest::SpyTool c{true};
		std::vector<std::string> log;
		auto ca = std::make_unique<itest::SpyController>("a", a, &log);
		auto cb = std::make_unique<itest::SpyController>("b", b, &log);
		auto cc = std::make_unique<itest::SpyController>("c", c, &log);
		itest::SpyController* pa = ca.get();
		itest::SpyController* pb = cb.get();
		itest::SpyController* pc = cc.get();
		pb->dragEnabled = true;
		pc->dragEnabled = true;

		Interaction::ToolChain chain;
		chain.append(std::move(ca));
		chain.append(std::move(cb));
		chain.append(std::move(cc));

		auto tracker = chain.acceptMouseDrag(inputState);
		ITEST_CHECK(tracker != nullptr);
		ITEST_CHECK_EQ(pa->counts.acceptMouseDrag, 1);
		ITEST_CHECK_EQ(pb->counts.acceptMouseDrag, 1);
		ITEST_CHECK_EQ(pc->counts.acceptMouseDrag, 0);
		ITEST_CHECK(pb->lastGestureStats != nullptr);
	}

	{
		itest::SpyTool a{true};
		itest::SpyTool b{true};
		itest::SpyTool c{true};
		std::vector<std::string> log;
		auto ca = std::make_unique<itest::SpyController>("a", a, &log);
		auto cb = std::make_unique<itest::SpyController>("b", b, &log);
		auto cc = std::make_unique<itest::SpyController>("c", c, &log);
		itest::SpyController* pa = ca.get();
		itest::SpyController* pb = cb.get();
		itest::SpyController* pc = cc.get();
		pb->gestureEnabled = true;
		pc->gestureEnabled = true;

		Interaction::ToolChain chain;
		chain.append(std::move(ca));
		chain.append(std::move(cb));
		chain.append(std::move(cc));

		auto tracker = chain.acceptGesture(inputState);
		ITEST_CHECK(tracker != nullptr);
		ITEST_CHECK_EQ(pa->counts.acceptGesture, 1);
		ITEST_CHECK_EQ(pb->counts.acceptGesture, 1);
		ITEST_CHECK_EQ(pc->counts.acceptGesture, 0);
	}

	{
		itest::SpyTool a{true};
		itest::SpyTool b{true};
		itest::SpyTool c{true};
		std::vector<std::string> log;
		auto ca = std::make_unique<itest::SpyController>("a", a, &log);
		auto cb = std::make_unique<itest::SpyController>("b", b, &log);
		auto cc = std::make_unique<itest::SpyController>("c", c, &log);
		itest::SpyController* pa = ca.get();
		itest::SpyController* pb = cb.get();
		itest::SpyController* pc = cc.get();
		pb->shouldDrop = true;
		pc->shouldDrop = true;

		Interaction::ToolChain chain;
		chain.append(std::move(ca));
		chain.append(std::move(cb));
		chain.append(std::move(cc));

		ITEST_CHECK(chain.shouldAcceptDrop(inputState, QStringLiteral("entity:light")));
		ITEST_CHECK_EQ(pa->counts.shouldAcceptDrop, 1);
		ITEST_CHECK_EQ(pb->counts.shouldAcceptDrop, 1);
		ITEST_CHECK_EQ(pc->counts.shouldAcceptDrop, 0);
	}

	{
		itest::SpyTool a{true};
		itest::SpyTool b{true};
		itest::SpyTool c{true};
		std::vector<std::string> log;
		auto ca = std::make_unique<itest::SpyController>("a", a, &log);
		auto cb = std::make_unique<itest::SpyController>("b", b, &log);
		auto cc = std::make_unique<itest::SpyController>("c", c, &log);
		itest::SpyController* pa = ca.get();
		itest::SpyController* pb = cb.get();
		itest::SpyController* pc = cc.get();
		pa->shouldDrop = false;
		pb->shouldDrop = true;
		pb->acceptDropEnabled = true;
		pc->shouldDrop = true;
		pc->acceptDropEnabled = true;

		Interaction::ToolChain chain;
		chain.append(std::move(ca));
		chain.append(std::move(cb));
		chain.append(std::move(cc));

		auto tracker = chain.dragEnter(inputState, QStringLiteral("entity:light"));
		ITEST_CHECK(tracker != nullptr);
		ITEST_CHECK_EQ(pa->counts.shouldAcceptDrop, 1);
		ITEST_CHECK_EQ(pa->counts.acceptDrop, 0);
		ITEST_CHECK_EQ(pb->counts.shouldAcceptDrop, 1);
		ITEST_CHECK_EQ(pb->counts.acceptDrop, 1);
		ITEST_CHECK_EQ(pc->counts.shouldAcceptDrop, 0);
		ITEST_CHECK_EQ(pc->counts.acceptDrop, 0);
	}

	{
		itest::SpyTool a{true};
		itest::SpyTool b{true};
		itest::SpyTool c{true};
		std::vector<std::string> log;
		auto ca = std::make_unique<itest::SpyController>("a", a, &log);
		auto cb = std::make_unique<itest::SpyController>("b", b, &log);
		auto cc = std::make_unique<itest::SpyController>("c", c, &log);
		itest::SpyController* pa = ca.get();
		itest::SpyController* pb = cb.get();
		itest::SpyController* pc = cc.get();
		pb->cancelResult = true;
		pc->cancelResult = true;

		Interaction::ToolChain chain;
		chain.append(std::move(ca));
		chain.append(std::move(cb));
		chain.append(std::move(cc));

		ITEST_CHECK(chain.cancel());
		ITEST_CHECK_EQ(pa->counts.cancel, 1);
		ITEST_CHECK_EQ(pb->counts.cancel, 1);
		ITEST_CHECK_EQ(pc->counts.cancel, 0);
	}
}

ITEST_CASE(test_chain_move_and_default_group) {
	itest::SpyTool tool{true};
	auto controllerOwner = std::make_unique<itest::SpyController>("move", tool);
	itest::SpyController* controller = controllerOwner.get();

	Interaction::ToolChain first;
	first.append(std::move(controllerOwner));

	Interaction::ToolChain moved{std::move(first)};
	ITEST_CHECK_EQ(moved.size(), std::size_t{1});
	Interaction::PickResult result;
	moved.pick(itest::makeInputState(), result);
	ITEST_CHECK_EQ(controller->counts.pick, 1);

	Interaction::ToolChain assigned;
	assigned = std::move(moved);
	ITEST_CHECK_EQ(assigned.size(), std::size_t{1});
	assigned.pick(itest::makeInputState(), result);
	ITEST_CHECK_EQ(controller->counts.pick, 2);

	// Группа по умолчанию владеет собственным активным Tool.
	Interaction::ToolControllerGroup defaultGroup;
	ITEST_CHECK(defaultGroup.tool().active());
	ITEST_CHECK(defaultGroup.acceptMouseDrag(itest::makeInputState()) == nullptr);
	ITEST_CHECK(defaultGroup.acceptGesture(itest::makeInputState()) == nullptr);
	ITEST_CHECK(!defaultGroup.shouldAcceptDrop(itest::makeInputState(), QStringLiteral("payload")));
	ITEST_CHECK(!defaultGroup.mouseClick(itest::makeInputState()));
	ITEST_CHECK(!defaultGroup.cancel());
	ITEST_CHECK(defaultGroup.tool().deactivate());
	ITEST_CHECK(!defaultGroup.tool().active());
	defaultGroup.pick(itest::makeInputState(), result);

	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;
	defaultGroup.setRenderOptions(itest::makeInputState(), renderContext);
	defaultGroup.render(itest::makeInputState(), renderContext, renderBatch);
}

ITEST_CASE(test_tool_controller_group_delegates_with_inner_priority) {
	itest::SpyTool groupTool{true};
	itest::SpyTool innerToolA{true};
	itest::SpyTool innerToolB{true};
	std::vector<std::string> log;

	auto innerA = std::make_unique<itest::SpyController>("a", innerToolA, &log);
	auto innerB = std::make_unique<itest::SpyController>("b", innerToolB, &log);
	itest::SpyController* pa = innerA.get();
	itest::SpyController* pb = innerB.get();

	auto groupOwner = std::make_unique<TestGroup>(groupTool);
	TestGroup* group = groupOwner.get();
	group->addController(std::move(innerA));
	group->addController(std::move(innerB));

	Interaction::ToolChain outer;
	outer.append(std::move(groupOwner));

	const Interaction::InputState inputState = itest::makeInputState();
	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;

	Interaction::PickResult result;
	outer.pick(inputState, result);
	ITEST_CHECK_EQ(pa->counts.pick, 1);
	ITEST_CHECK_EQ(pb->counts.pick, 1);
	ITEST_CHECK_EQ(log[0], std::string{"a.pick"});
	ITEST_CHECK_EQ(log[1], std::string{"b.pick"});

	log.clear();
	outer.mouseDown(inputState);
	outer.mouseUp(inputState);
	outer.mouseMove(inputState);
	outer.mouseScroll(inputState);
	outer.modifierKeyChange(inputState);
	outer.setRenderOptions(inputState, renderContext);
	outer.render(inputState, renderContext, renderBatch);
	ITEST_CHECK_EQ(pa->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pb->counts.mouseDown, 1);
	ITEST_CHECK_EQ(pa->counts.render, 1);
	ITEST_CHECK_EQ(pb->counts.render, 1);

	pa->clickResult = true;
	pb->clickResult = true;
	log.clear();
	ITEST_CHECK(outer.mouseClick(inputState));
	ITEST_CHECK_EQ(pa->counts.mouseClick, 1);
	ITEST_CHECK_EQ(pb->counts.mouseClick, 0);
	ITEST_CHECK_EQ(log.size(), std::size_t{1});

	// Хук группы может не пускать drag во внутреннюю цепочку.
	group->vetoDrag = true;
	ITEST_CHECK(outer.acceptMouseDrag(inputState) == nullptr);
	ITEST_CHECK_EQ(pa->counts.acceptMouseDrag, 0);
	ITEST_CHECK_EQ(pb->counts.acceptMouseDrag, 0);

	group->vetoDrag = false;
	pb->dragEnabled = true;
	auto dragTracker = outer.acceptMouseDrag(inputState);
	ITEST_CHECK(dragTracker != nullptr);
	ITEST_CHECK_EQ(pa->counts.acceptMouseDrag, 1);
	ITEST_CHECK_EQ(pb->counts.acceptMouseDrag, 1);

	// DnD-хук и внутренний short-circuit.
	group->vetoDrop = true;
	ITEST_CHECK(!outer.shouldAcceptDrop(inputState, QStringLiteral("payload")));
	ITEST_CHECK_EQ(pa->counts.shouldAcceptDrop, 0);

	group->vetoDrop = false;
	pb->shouldDrop = true;
	pb->acceptDropEnabled = true;
	ITEST_CHECK(outer.shouldAcceptDrop(inputState, QStringLiteral("payload")));
	auto dropTracker = outer.dragEnter(inputState, QStringLiteral("payload"));
	ITEST_CHECK(dropTracker != nullptr);

	// Неактивная группа полностью невидима для внешней цепочки.
	groupTool.deactivate();
	log.clear();
	outer.pick(inputState, result);
	ITEST_CHECK(log.empty());

	ITEST_CHECK(&group->tool() == &groupTool);
}
