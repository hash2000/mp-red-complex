#include "test_framework.h"
#include "test_support.h"

#include <QPointF>
#include <QString>
#include <QVector3D>

#include <memory>

ITEST_CASE(test_view_pick_result_rule_g) {
	itest::SpyTool tool{true};
	Interaction::ToolBox box;
	box.addTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("gizmo", tool);
	itest::SpyController* controller = controllerOwner.get();
	Interaction::Hit handle;
	handle.typeMask = Interaction::typeMask(Interaction::HitType::Handle);
	handle.distance = 5.0;
	handle.hitPoint = QVector3D(1.0f, 2.0f, 3.0f);
	handle.id = 77;
	controller->addedHit = handle;
	view.add(std::move(controllerOwner));

	view.baseHits.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 10.0, {}, 0.0, 100});
	view.baseHits.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 20.0, {}, 0.0, 101});

	view.processEvent(itest::makeMouseEvent(Interaction::MouseEvent::Type::Move, QPointF(12.0, 34.0)));
	ITEST_CHECK_NEAR(view.pickRay().origin.x(), 12.0, 1e-9);
	ITEST_CHECK_NEAR(view.pickRay().origin.y(), 34.0, 1e-9);
	ITEST_CHECK_EQ(view.pickResult().size(), std::size_t{3});
	ITEST_CHECK_EQ(view.pickResult().hits()[0].id, 77);
	ITEST_CHECK_EQ(view.pickResult().hits()[1].id, 100);
	ITEST_CHECK_EQ(view.pickResult().hits()[2].id, 101);

	const Interaction::Hit* firstAny = view.pickResult().first(Interaction::kAllTypes);
	ITEST_CHECK(firstAny != nullptr);
	ITEST_CHECK_EQ(firstAny->id, 77);

	const Interaction::Hit* firstScene = view.pickResult().first(Interaction::typeMask(Interaction::HitType::Scene));
	ITEST_CHECK(firstScene != nullptr);
	ITEST_CHECK_EQ(firstScene->id, 100);

	ITEST_CHECK_EQ(controller->counts.pick, 1);
}

ITEST_CASE(test_view_click_and_double_click) {
	itest::SpyTool tool{true};
	Interaction::ToolBox box;
	box.addTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("click", tool);
	itest::SpyController* controller = controllerOwner.get();
	view.add(std::move(controllerOwner));

	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Press,
		QPointF(10.0, 10.0),
		{},
		Qt::LeftButton));
	ITEST_CHECK_EQ(controller->counts.mouseDown, 1);
	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Release,
		QPointF(10.0, 10.0),
		{},
		Qt::LeftButton));
	ITEST_CHECK_EQ(controller->counts.mouseUp, 1);
	ITEST_CHECK_EQ(controller->counts.mouseClick, 1);

	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::DoubleClick,
		QPointF(10.0, 10.0),
		{},
		Qt::LeftButton));
	ITEST_CHECK_EQ(controller->counts.mouseDoubleClick, 1);

	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Move,
		QPointF(30.0, 40.0),
		QPointF(20.0, 30.0)));
	ITEST_CHECK_EQ(controller->counts.mouseMove, 1);
	ITEST_CHECK_NEAR(view.pickRay().origin.x(), 30.0, 1e-9);
	ITEST_CHECK_NEAR(view.pickRay().origin.y(), 40.0, 1e-9);

	Interaction::RenderContext renderContext;
	Interaction::RenderBatch renderBatch;
	view.setRenderOptions(renderContext);
	view.renderTools(renderContext, renderBatch);
	ITEST_CHECK_EQ(controller->counts.setRenderOptions, 1);
	ITEST_CHECK_EQ(controller->counts.render, 1);
}

ITEST_CASE(test_view_dnd_convenience) {
	itest::SpyTool tool{true};
	Interaction::ToolBox box;
	box.addTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("drop", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->shouldDrop = true;
	controller->acceptDropEnabled = true;
	view.add(std::move(controllerOwner));

	ITEST_CHECK(view.dragEnter(QPointF(10.0, 10.0), QStringLiteral("entity:light")));
	auto tracker = controller->lastDropStats;
	ITEST_CHECK(tracker != nullptr);

	view.dragMove(QPointF(20.0, 30.0));
	ITEST_CHECK_EQ(tracker->moves, 1);
	view.dragLeave();
	ITEST_CHECK_EQ(tracker->leaves, 1);

	ITEST_CHECK(view.dragEnter(QPointF(10.0, 10.0), QStringLiteral("entity:light")));
	tracker = controller->lastDropStats;
	ITEST_CHECK(tracker != nullptr);
	ITEST_CHECK(view.dragDrop(QPointF(20.0, 30.0)));
	ITEST_CHECK_EQ(tracker->drops, 1);
}

ITEST_CASE(test_view_drag_lifecycle) {
	itest::SpyTool tool{true};
	Interaction::ToolBox box;
	box.addTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("drag", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->dragEnabled = true;
	view.add(std::move(controllerOwner));

	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Press,
		QPointF(100.0, 100.0),
		{},
		Qt::LeftButton));
	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Move,
		QPointF(110.0, 115.0),
		QPointF(10.0, 15.0)));

	ITEST_CHECK(box.dragging());
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);
	ITEST_CHECK_EQ(tracker->updates, 1);
	ITEST_CHECK_EQ(controller->counts.mouseUp, 0);
	ITEST_CHECK_EQ(controller->counts.mouseClick, 0);

	// §8.4: drag начался в точке нажатия и пере-пикнул её, а не текущий пиксель.
	ITEST_CHECK_NEAR(controller->lastAcceptDragMouseX, 100.0, 1e-9);
	ITEST_CHECK_NEAR(controller->lastAcceptDragRay.origin.x(), 100.0, 1e-9);
	ITEST_CHECK_NEAR(controller->lastAcceptDragRay.origin.y(), 100.0, 1e-9);

	// Scroll во время drag идёт в трекер, а не в цепочку (Правило E).
	view.processEvent(itest::makeScrollEvent(QPointF(110.0, 115.0), QPointF(0.0, 120.0)));
	ITEST_CHECK_EQ(tracker->updates, 2);
	ITEST_CHECK_EQ(controller->counts.mouseScroll, 0);

	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Release,
		QPointF(110.0, 115.0),
		{},
		Qt::LeftButton));
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(tracker->ends, 1);
	ITEST_CHECK_EQ(controller->counts.mouseUp, 0);
	ITEST_CHECK_EQ(controller->counts.mouseClick, 0);

	// cancelDrag() отменяет захват, не доводя до end().
	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Press,
		QPointF(10.0, 10.0),
		{},
		Qt::LeftButton));
	view.processEvent(itest::makeMouseEvent(
		Interaction::MouseEvent::Type::Move,
		QPointF(40.0, 40.0),
		QPointF(30.0, 30.0)));
	ITEST_CHECK(box.dragging());
	auto cancelledTracker = controller->lastGestureStats;
	ITEST_CHECK(cancelledTracker != nullptr);
	ITEST_CHECK(view.cancelDrag());
	ITEST_CHECK(!box.dragging());
	ITEST_CHECK_EQ(cancelledTracker->cancels, 1);
	ITEST_CHECK(!view.cancelDrag());
}

ITEST_CASE(test_view_gesture_key_and_scroll) {
	itest::SpyTool tool{true};
	Interaction::ToolBox box;
	box.addTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("gesture", tool);
	itest::SpyController* controller = controllerOwner.get();
	controller->gestureEnabled = true;
	view.add(std::move(controllerOwner));

	view.processEvent(itest::makeGestureEvent(
		Interaction::GestureType::Pan,
		QPointF(10.0, 10.0),
		QPointF(1.0, 2.0)));
	auto tracker = controller->lastGestureStats;
	ITEST_CHECK(tracker != nullptr);
	ITEST_CHECK_EQ(tracker->updates, 1);

	view.processEvent(itest::makeGestureEvent(
		Interaction::GestureType::Zoom,
		QPointF(10.0, 10.0),
		{},
		1.5));
	view.processEvent(itest::makeGestureEvent(
		Interaction::GestureType::Rotate,
		QPointF(10.0, 10.0),
		{},
		1.0,
		45.0));
	ITEST_CHECK_EQ(tracker->updates, 3);

	view.processEvent(itest::makeGestureEvent(Interaction::GestureType::End));
	ITEST_CHECK_EQ(tracker->ends, 1);

	view.processEvent(Interaction::KeyEvent{0, true, Qt::ShiftModifier});
	ITEST_CHECK_EQ(controller->counts.modifierKeyChange, 1);

	view.processEvent(itest::makeScrollEvent(QPointF(20.0, 30.0), QPointF(0.0, -1.0)));
	ITEST_CHECK_EQ(controller->counts.mouseScroll, 1);
}

ITEST_CASE(test_view_cancel_and_cancel_event) {
	itest::SpyTool tool{false};
	Interaction::ToolBox box;
	box.addTool(tool);
	box.toggleTool(tool);

	itest::TestView view{box};
	auto controllerOwner = std::make_unique<itest::SpyController>("cancel", tool);
	itest::SpyController* controller = controllerOwner.get();
	view.add(std::move(controllerOwner));

	// chain.cancel() никто не взял -> деактивируется верхний модальный.
	ITEST_CHECK(view.cancel());
	ITEST_CHECK(!tool.active());
	ITEST_CHECK_EQ(controller->counts.cancel, 1);
	ITEST_CHECK(!view.cancel());

	box.toggleTool(tool);
	ITEST_CHECK(tool.active());
	view.processEvent(Interaction::CancelEvent{});
	ITEST_CHECK(!tool.active());
}

ITEST_CASE(test_view_no_toolbox_is_safe) {
	// Без ToolBox вид всё равно строит луч и снимок, но не диспетчеризует.
	class BareView : public Interaction::ViewConnector {
	public:
		itest::TestCamera camera;

	private:
		Interaction::PickRequest pickRequest(const QPointF& position) const override {
			return Interaction::PickRequest{camera.ray(position), &camera};
		}

		Interaction::PickResult pick(const Interaction::Ray&) const override {
			Interaction::PickResult result;
			result.addHit(Interaction::Hit{
				Interaction::typeMask(Interaction::HitType::Scene),
				1.0,
				QVector3D(),
				0.0,
				-1});
			return result;
		}
	};

	BareView view;
	view.processEvent(itest::makeMouseEvent(Interaction::MouseEvent::Type::Move, QPointF(5.0, 6.0)));
	ITEST_CHECK(!view.cancel());
	ITEST_CHECK(!view.cancelDrag());
	ITEST_CHECK_NEAR(view.pickRay().origin.x(), 5.0, 1e-9);
	ITEST_CHECK_EQ(view.pickResult().size(), std::size_t{1});
}
