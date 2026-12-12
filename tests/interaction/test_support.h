#pragma once
#include "Libs/Interaction/interaction.h"

#include <QStringView>
#include <QVector3D>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace itest {

class SpyTool : public Interaction::Tool {
public:
	explicit SpyTool(bool initiallyActive = false)
		: Tool{initiallyActive} {
	}

	bool ownsSelectionValue = false;
	bool allowActivate = true;
	bool allowDeactivate = true;
	int doActivateCalls = 0;
	int doDeactivateCalls = 0;

	bool ownsSelection() const override {
		return ownsSelectionValue;
	}

private:
	bool doActivate() override {
		doActivateCalls++;
		return allowActivate;
	}

	bool doDeactivate() override {
		doDeactivateCalls++;
		return allowDeactivate;
	}
};

// Счётчики трекера живут дольше самого трекера: ToolBox уничтожает захват
// сразу после end/cancel, а тесту нужно проверить, что именно произошло.
struct SpyTrackerStats {
	std::string name;
	bool updateResult = true;
	std::vector<std::string>* log = nullptr;
	int updates = 0;
	int ends = 0;
	int cancels = 0;
	mutable int renderOptionsCalls = 0;
	int renderCalls = 0;
};

class SpyGestureTracker : public Interaction::GestureTracker {
public:
	explicit SpyGestureTracker(std::shared_ptr<SpyTrackerStats> stats)
		: _stats{std::move(stats)} {
	}

	bool update(const Interaction::InputState&) override {
		_stats->updates++;
		record("update");
		return _stats->updateResult;
	}

	void end(const Interaction::InputState&) override {
		_stats->ends++;
		record("end");
	}

	void cancel() override {
		_stats->cancels++;
		record("cancel");
	}

	void setRenderOptions(const Interaction::InputState&, Interaction::RenderContext&) const override {
		_stats->renderOptionsCalls++;
	}

	void render(const Interaction::InputState&, Interaction::RenderContext&, Interaction::RenderBatch&) override {
		_stats->renderCalls++;
	}

private:
	void record(std::string_view method) const {
		if (_stats->log) {
			_stats->log->push_back(_stats->name + "." + std::string{method});
		}
	}

	std::shared_ptr<SpyTrackerStats> _stats;
};

struct SpyDropStats {
	std::string name;
	std::vector<std::string>* log = nullptr;
	int moves = 0;
	int leaves = 0;
	int drops = 0;
};

class SpyDropTracker : public Interaction::DropTracker {
public:
	explicit SpyDropTracker(std::shared_ptr<SpyDropStats> stats)
		: _stats{std::move(stats)} {
	}

	void move(const Interaction::InputState&) override {
		_stats->moves++;
		record("move");
	}

	void leave(const Interaction::InputState&) override {
		_stats->leaves++;
		record("leave");
	}

	void drop(const Interaction::InputState&) override {
		_stats->drops++;
		record("drop");
	}

private:
	void record(std::string_view method) const {
		if (_stats->log) {
			_stats->log->push_back(_stats->name + "." + std::string{method});
		}
	}

	std::shared_ptr<SpyDropStats> _stats;
};

class SpyController : public Interaction::ToolController {
public:
	struct Counts {
		int pick = 0;
		int modifierKeyChange = 0;
		int mouseDown = 0;
		int mouseUp = 0;
		int mouseClick = 0;
		int mouseDoubleClick = 0;
		int mouseMove = 0;
		int mouseScroll = 0;
		int acceptMouseDrag = 0;
		int acceptGesture = 0;
		int shouldAcceptDrop = 0;
		int acceptDrop = 0;
		int setRenderOptions = 0;
		int render = 0;
		int cancel = 0;
	};

	SpyController(std::string name, Interaction::Tool& tool, std::vector<std::string>* log = nullptr)
		: _name{std::move(name)}
		, _tool{tool}
		, _log{log} {
	}

	mutable Counts counts;

	bool clickResult = false;
	bool doubleClickResult = false;
	bool cancelResult = false;

	bool dragEnabled = false;
	bool gestureEnabled = false;
	bool dragUpdateResult = true;
	bool gestureUpdateResult = true;

	bool shouldDrop = false;
	bool acceptDropEnabled = false;

	std::optional<Interaction::Hit> addedHit;
	std::shared_ptr<SpyTrackerStats> lastGestureStats;
	std::shared_ptr<SpyDropStats> lastDropStats;
	qreal lastAcceptDragMouseX = 0.0;
	Interaction::Ray lastAcceptDragRay;

	Interaction::Tool& tool() override {
		return _tool;
	}

	const Interaction::Tool& tool() const override {
		return _tool;
	}

	void pick(const Interaction::InputState&, Interaction::PickResult& pickResult) override {
		counts.pick++;
		record("pick");
		if (addedHit) {
			pickResult.addHit(*addedHit);
		}
	}

	void modifierKeyChange(const Interaction::InputState&) override {
		counts.modifierKeyChange++;
		record("modifierKeyChange");
	}

	void mouseDown(const Interaction::InputState&) override {
		counts.mouseDown++;
		record("mouseDown");
	}

	void mouseUp(const Interaction::InputState&) override {
		counts.mouseUp++;
		record("mouseUp");
	}

	bool mouseClick(const Interaction::InputState&) override {
		counts.mouseClick++;
		record("mouseClick");
		return clickResult;
	}

	bool mouseDoubleClick(const Interaction::InputState&) override {
		counts.mouseDoubleClick++;
		record("mouseDoubleClick");
		return doubleClickResult;
	}

	void mouseMove(const Interaction::InputState&) override {
		counts.mouseMove++;
		record("mouseMove");
	}

	void mouseScroll(const Interaction::InputState&) override {
		counts.mouseScroll++;
		record("mouseScroll");
	}

	std::unique_ptr<Interaction::GestureTracker> acceptMouseDrag(const Interaction::InputState& inputState) override {
		counts.acceptMouseDrag++;
		lastAcceptDragMouseX = inputState.mouseX();
		lastAcceptDragRay = inputState.pickRay();
		record("acceptMouseDrag");
		if (!dragEnabled) {
			return nullptr;
		}
		lastGestureStats = std::make_shared<SpyTrackerStats>(
			SpyTrackerStats{_name + ".drag", dragUpdateResult, _log});
		return std::make_unique<SpyGestureTracker>(lastGestureStats);
	}

	std::unique_ptr<Interaction::GestureTracker> acceptGesture(const Interaction::InputState&) override {
		counts.acceptGesture++;
		record("acceptGesture");
		if (!gestureEnabled) {
			return nullptr;
		}
		lastGestureStats = std::make_shared<SpyTrackerStats>(
			SpyTrackerStats{_name + ".gesture", gestureUpdateResult, _log});
		return std::make_unique<SpyGestureTracker>(lastGestureStats);
	}

	bool shouldAcceptDrop(const Interaction::InputState&, QStringView) const override {
		counts.shouldAcceptDrop++;
		record("shouldAcceptDrop");
		return shouldDrop;
	}

	std::unique_ptr<Interaction::DropTracker> acceptDrop(const Interaction::InputState&, QStringView) override {
		counts.acceptDrop++;
		record("acceptDrop");
		if (!acceptDropEnabled) {
			return nullptr;
		}
		lastDropStats = std::make_shared<SpyDropStats>(SpyDropStats{_name + ".drop", _log});
		return std::make_unique<SpyDropTracker>(lastDropStats);
	}

	void setRenderOptions(const Interaction::InputState&, Interaction::RenderContext&) const override {
		counts.setRenderOptions++;
		record("setRenderOptions");
	}

	void render(const Interaction::InputState&, Interaction::RenderContext&, Interaction::RenderBatch&) override {
		counts.render++;
		record("render");
	}

	bool cancel() override {
		counts.cancel++;
		record("cancel");
		return cancelResult;
	}

	void refreshViewsFromController() {
		refreshViews();
	}

private:
	void record(std::string_view method) const {
		if (_log) {
			_log->push_back(_name + "." + std::string{method});
		}
	}

	std::string _name;
	Interaction::Tool& _tool;
	std::vector<std::string>* _log = nullptr;
};

class TestCamera : public Interaction::Camera {
public:
	Interaction::Ray ray(const QPointF& position) const {
		return Interaction::Ray{QVector3D(position.x(), position.y(), 0.0), QVector3D(0.0, 0.0, -1.0)};
	}
};

inline Interaction::MouseEvent makeMouseEvent(
	Interaction::MouseEvent::Type type,
	const QPointF& position,
	const QPointF& delta = {},
	Qt::MouseButton button = Qt::NoButton,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	return Interaction::MouseEvent{type, position, delta, button, modifiers};
}

inline Interaction::ScrollEvent makeScrollEvent(
	const QPointF& position,
	const QPointF& delta,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	return Interaction::ScrollEvent{position, delta, modifiers};
}

inline Interaction::GestureEvent makeGestureEvent(
	Interaction::GestureType type,
	const QPointF& position = {},
	const QPointF& delta = {},
	qreal scale = 1.0,
	qreal angle = 0.0,
	Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
	return Interaction::GestureEvent{type, position, delta, scale, angle, modifiers};
}

inline Interaction::InputState makeInputState(
	const QPointF& position = {},
	const QPointF& delta = {},
	Qt::KeyboardModifiers modifiers = Qt::NoModifier,
	Qt::MouseButtons buttons = Qt::NoButton,
	bool dragging = false) {
	return Interaction::InputState::Builder{}
		.setMousePosition(position)
		.setMouseDelta(delta)
		.setModifierKeys(modifiers)
		.setMouseButtons(buttons)
		.setDragging(dragging)
		.build();
}

// Минимальный вид без GUI: сам строит луч, отдаёт базовые хиты и владеет
// цепочкой контроллеров.
class TestView : public Interaction::ViewConnector {
public:
	explicit TestView(Interaction::ToolBox& toolBox) {
		setToolBox(toolBox);
	}

	void add(std::unique_ptr<Interaction::ToolController> controller) {
		addToolController(std::move(controller));
	}

	void refreshPick() {
		updatePickResult();
	}

	Interaction::ToolChain& chain() {
		return toolChain();
	}

	TestCamera camera;
	Interaction::PickResult baseHits;

private:
	Interaction::PickRequest pickRequest(const QPointF& position) const override {
		return Interaction::PickRequest{camera.ray(position), &camera};
	}

	Interaction::PickResult pick(const Interaction::Ray&) const override {
		return baseHits;
	}
};

} // namespace itest
