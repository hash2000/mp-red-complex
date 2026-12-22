#include "test_framework.h"
#include "test_support.h"

#include <QMetaObject>
#include <QObject>
#include <QPointF>
#include <QVector3D>

#include <string>
#include <vector>

ITEST_CASE(test_input_state_snapshot) {
	itest::TestCamera camera;
	Interaction::PickResult pickResult;
	pickResult.addHit(Interaction::Hit{
		Interaction::typeMask(Interaction::HitType::Scene),
		7.0,
		QVector3D(1.0f, 2.0f, 3.0f)});

	const Interaction::InputState state = Interaction::InputState::Builder{}
		.setMousePosition(10.0, 20.0)
		.setMouseDelta(1.5, -2.5)
		.setScroll(3.0, -4.0)
		.setModifierKeys(Qt::ControlModifier | Qt::ShiftModifier)
		.setMouseButtons(Qt::LeftButton | Qt::RightButton)
		.setPickRay(Interaction::Ray{QVector3D(1.0f, 2.0f, 3.0f), QVector3D(0.0f, 1.0f, 0.0f)})
		.setPickResult(pickResult)
		.setCamera(&camera)
		.setDragging(true)
		.build();

	ITEST_CHECK(state.mousePosition() == QPointF(10.0, 20.0));
	ITEST_CHECK(state.mouseDelta() == QPointF(1.5, -2.5));
	ITEST_CHECK(state.scrollDelta() == QPointF(3.0, -4.0));
	ITEST_CHECK_NEAR(state.mouseX(), 10.0, 1e-9);
	ITEST_CHECK_NEAR(state.mouseY(), 20.0, 1e-9);
	ITEST_CHECK_NEAR(state.mouseDX(), 1.5, 1e-9);
	ITEST_CHECK_NEAR(state.mouseDY(), -2.5, 1e-9);
	ITEST_CHECK_NEAR(state.scrollX(), 3.0, 1e-9);
	ITEST_CHECK_NEAR(state.scrollY(), -4.0, 1e-9);
	ITEST_CHECK(state.modifierKeys() == (Qt::ControlModifier | Qt::ShiftModifier));
	ITEST_CHECK(state.mouseButtons() == (Qt::LeftButton | Qt::RightButton));
	ITEST_CHECK(state.modifierKeysPressed(Qt::ControlModifier));
	ITEST_CHECK(state.modifierKeysPressed(Qt::ShiftModifier));
	ITEST_CHECK(!state.modifierKeysPressed(Qt::AltModifier));
	ITEST_CHECK(!state.modifierKeysPressed(Qt::NoModifier));
	ITEST_CHECK(state.mouseButtonPressed(Qt::LeftButton));
	ITEST_CHECK(state.mouseButtonPressed(Qt::RightButton));
	ITEST_CHECK(!state.mouseButtonPressed(Qt::MiddleButton));
	ITEST_CHECK(!state.mouseButtonPressed(Qt::NoButton));

	const Interaction::InputState bare;
	ITEST_CHECK(bare.modifierKeysPressed(Qt::NoModifier));
	ITEST_CHECK(bare.mouseButtonPressed(Qt::NoButton));
	ITEST_CHECK(state.camera() == &camera);
	ITEST_CHECK(state.dragging());
	ITEST_CHECK_EQ(state.pickResult().size(), std::size_t{1});
	ITEST_CHECK_NEAR(state.pickRay().origin.z(), 3.0, 1e-9);

	const QVector3D point = state.pickRay().pointAt(2.0f);
	ITEST_CHECK_NEAR(point.x(), 1.0, 1e-9);
	ITEST_CHECK_NEAR(point.y(), 4.0, 1e-9);

	// Снимок копируется по значению и не зависит от исходного Builder.
	Interaction::InputState::Builder builder;
	builder.setMousePosition(1.0, 2.0);
	const Interaction::InputState first = builder.build();
	builder.setMousePosition(3.0, 4.0);
	const Interaction::InputState second = builder.build();
	ITEST_CHECK_NEAR(first.mouseX(), 1.0, 1e-9);
	ITEST_CHECK_NEAR(second.mouseX(), 3.0, 1e-9);
}

ITEST_CASE(test_pick_result_sorting_and_error) {
	Interaction::PickResult result = Interaction::PickResult::byDistance();
	ITEST_CHECK(result.empty());
	ITEST_CHECK_EQ(result.size(), std::size_t{0});

	result.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 20.0, {}, 0.0, 1});
	result.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Handle), 5.0, {}, 0.0, 2});
	result.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 10.0, {}, 0.0, 3});

	ITEST_CHECK_EQ(result.size(), std::size_t{3});
	ITEST_CHECK_EQ(result.hits()[0].id, 2);
	ITEST_CHECK_EQ(result.hits()[1].id, 3);
	ITEST_CHECK_EQ(result.hits()[2].id, 1);

	const Interaction::Hit* any = result.first(Interaction::kAllTypes);
	ITEST_CHECK(any != nullptr);
	ITEST_CHECK_EQ(any->id, 2);

	const Interaction::Hit* scene = result.first(Interaction::typeMask(Interaction::HitType::Scene));
	ITEST_CHECK(scene != nullptr);
	ITEST_CHECK_EQ(scene->id, 3);
	ITEST_CHECK(result.first(Interaction::HitType::Scene) == scene);

	ITEST_CHECK(result.first(Interaction::typeMask(Interaction::HitType::Gizmo)) == nullptr);

	// first() выбирает по error, а не по distance.
	Interaction::PickResult errorOrder;
	errorOrder.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 1.0, {}, 1.0, 10});
	errorOrder.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Scene), 100.0, {}, 0.01, 11});
	const Interaction::Hit* byError = errorOrder.first(Interaction::kAllTypes);
	ITEST_CHECK(byError != nullptr);
	ITEST_CHECK_EQ(byError->id, 11);

	// Равные ключи сохраняют порядок вставки.
	Interaction::PickResult stable;
	stable.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Handle), 4.0, {}, 0.0, 100});
	stable.addHit(Interaction::Hit{Interaction::typeMask(Interaction::HitType::Handle), 4.0, {}, 0.0, 101});
	ITEST_CHECK_EQ(stable.hits()[0].id, 100);
	ITEST_CHECK_EQ(stable.hits()[1].id, 101);

	stable.clear();
	ITEST_CHECK(stable.empty());
	ITEST_CHECK_EQ(stable.size(), std::size_t{0});
}

ITEST_CASE(test_tool_signals) {
	itest::SpyTool tool{false};
	std::vector<std::string> log;

	QMetaObject::Connection first = QObject::connect(
		&tool,
		&Interaction::Tool::toolActivated,
		[&log](Interaction::Tool*) {
			log.push_back("first");
		});
	ITEST_CHECK(first);

	{
		QMetaObject::Connection second = QObject::connect(
			&tool,
			&Interaction::Tool::toolActivated,
			[&log](Interaction::Tool*) {
				log.push_back("second");
			});
		ITEST_CHECK(tool.activate());
		ITEST_CHECK_EQ(log.size(), std::size_t{2});
		ITEST_CHECK_EQ(log[0], std::string{"first"});
		ITEST_CHECK_EQ(log[1], std::string{"second"});
		QObject::disconnect(second);
	}

	ITEST_CHECK(tool.deactivate());
	log.clear();
	ITEST_CHECK(tool.activate());
	ITEST_CHECK_EQ(log.size(), std::size_t{1});
	ITEST_CHECK_EQ(log[0], std::string{"first"});

	QObject::disconnect(first);
	log.clear();
	ITEST_CHECK(tool.deactivate());
	ITEST_CHECK(tool.activate());
	ITEST_CHECK(log.empty());

	int refreshCount = 0;
	QMetaObject::Connection refresh = QObject::connect(
		&tool,
		&Interaction::Tool::refreshViewsRequested,
		[&refreshCount]() {
			refreshCount++;
		});
	tool.refreshViews();
	ITEST_CHECK_EQ(refreshCount, 1);

	int selectionCount = 0;
	QMetaObject::Connection selection = QObject::connect(
		&tool,
		&Interaction::Tool::toolHandleSelectionChanged,
		[&selectionCount]() {
			selectionCount++;
		});
	ITEST_CHECK(QMetaObject::invokeMethod(&tool, "toolHandleSelectionChanged"));
	ITEST_CHECK_EQ(selectionCount, 1);

	QObject::disconnect(refresh);
	QObject::disconnect(selection);

	// Отключение всех исходящих подписок инструмента.
	int total = 0;
	QObject::connect(&tool, &Interaction::Tool::toolActivated, [&total](Interaction::Tool*) {
		total++;
	});
	QObject::connect(&tool, &Interaction::Tool::toolActivated, [&total](Interaction::Tool*) {
		total++;
	});
	tool.disconnect();
	tool.deactivate();
	ITEST_CHECK(tool.activate());
	ITEST_CHECK_EQ(total, 0);
}

ITEST_CASE(test_tool_activation_contract) {
	Interaction::Tool background{true};
	ITEST_CHECK(background.initiallyActive());
	ITEST_CHECK(background.active());

	Interaction::Tool tool{false};
	ITEST_CHECK(!tool.initiallyActive());
	ITEST_CHECK(!tool.active());
	ITEST_CHECK(!tool.deactivate());
	ITEST_CHECK(tool.activate());
	ITEST_CHECK(tool.active());
	ITEST_CHECK(!tool.activate());
	ITEST_CHECK(tool.deactivate());
	ITEST_CHECK(!tool.active());
	ITEST_CHECK(!tool.deactivate());
	ITEST_CHECK(!tool.ownsSelection());

	itest::SpyTool vetoActivate{false};
	vetoActivate.allowActivate = false;
	int activated = 0;
	QMetaObject::Connection activatedConnection = QObject::connect(
		&vetoActivate,
		&Interaction::Tool::toolActivated,
		[&activated](Interaction::Tool*) {
			activated++;
		});
	ITEST_CHECK(!vetoActivate.activate());
	ITEST_CHECK(!vetoActivate.active());
	ITEST_CHECK_EQ(activated, 0);
	ITEST_CHECK_EQ(vetoActivate.doActivateCalls, 1);

	itest::SpyTool vetoDeactivate{true};
	vetoDeactivate.allowDeactivate = false;
	int deactivated = 0;
	QMetaObject::Connection deactivatedConnection = QObject::connect(
		&vetoDeactivate,
		&Interaction::Tool::toolDeactivated,
		[&deactivated](Interaction::Tool*) {
			deactivated++;
		});
	ITEST_CHECK(!vetoDeactivate.deactivate());
	ITEST_CHECK(vetoDeactivate.active());
	ITEST_CHECK_EQ(deactivated, 0);
	ITEST_CHECK_EQ(vetoDeactivate.doDeactivateCalls, 1);

	vetoDeactivate.ownsSelectionValue = true;
	ITEST_CHECK(vetoDeactivate.ownsSelection());

	QObject::disconnect(activatedConnection);
	QObject::disconnect(deactivatedConnection);
}

ITEST_CASE(test_tool_controller_refresh_and_camera) {
	itest::SpyTool tool{true};
	itest::SpyController controller{"camera", tool};

	int refreshCount = 0;
	QMetaObject::Connection connection = QObject::connect(
		&tool,
		&Interaction::Tool::refreshViewsRequested,
		[&refreshCount]() {
			refreshCount++;
		});

	controller.refreshViewsFromController();
	ITEST_CHECK_EQ(refreshCount, 1);
	ITEST_CHECK(&controller.tool() == &tool);
	const itest::SpyController& constController = controller;
	ITEST_CHECK(&constController.tool() == &tool);

	const itest::TestCamera camera;
	const Interaction::Ray ray = camera.ray(QPointF(4.0, 5.0));
	ITEST_CHECK_NEAR(ray.origin.x(), 4.0, 1e-9);
	ITEST_CHECK_NEAR(ray.origin.y(), 5.0, 1e-9);
	ITEST_CHECK_NEAR(ray.direction.z(), -1.0, 1e-9);
	ITEST_CHECK(ray.isValid());

	QObject::disconnect(connection);
}

ITEST_CASE(test_ray_and_qt_vector_types) {
	const Interaction::Ray ray{QVector3D(1.0f, 2.0f, 3.0f), QVector3D(0.0f, 1.0f, 0.0f)};
	ITEST_CHECK(ray.isValid());

	const QVector3D point = ray.pointAt(2.0f);
	ITEST_CHECK_NEAR(point.x(), 1.0, 1e-9);
	ITEST_CHECK_NEAR(point.y(), 4.0, 1e-9);
	ITEST_CHECK_NEAR(point.z(), 3.0, 1e-9);

	const Interaction::Ray empty;
	ITEST_CHECK(!empty.isValid());
}

ITEST_CASE(test_modifier_and_mouse_button_masks) {
	const Qt::KeyboardModifiers modifiers = Qt::ControlModifier | Qt::AltModifier;
	ITEST_CHECK(modifiers != Qt::NoModifier);
	ITEST_CHECK(modifiers.testFlag(Qt::ControlModifier));
	ITEST_CHECK(modifiers.testFlag(Qt::AltModifier));
	ITEST_CHECK(!modifiers.testFlag(Qt::ShiftModifier));

	const Qt::MouseButtons buttons = Qt::LeftButton | Qt::MiddleButton;
	ITEST_CHECK(buttons != Qt::NoButton);
	ITEST_CHECK(buttons.testFlag(Qt::LeftButton));
	ITEST_CHECK(buttons.testFlag(Qt::MiddleButton));

	const Interaction::TypeMask combined = Interaction::HitType::Scene | Interaction::HitType::Handle;
	ITEST_CHECK((combined & Interaction::typeMask(Interaction::HitType::Scene)) != 0);
	ITEST_CHECK((combined & Interaction::typeMask(Interaction::HitType::Gizmo)) == 0);
}
