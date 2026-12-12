#pragma once
#include "Libs/Interaction/core/events.h"
#include "Libs/Interaction/core/input_state.h"
#include "Libs/Interaction/tools/tool_chain.h"

#include <QPointF>
#include <QStringView>

#include <memory>

namespace Interaction {

class ToolBox;

/// Мост «платформенные события -> ToolBox/ToolChain» для одного вида.
///
/// ViewConnector владеет цепочкой контроллеров и снимком InputState. Он не
/// знает бизнес-логику инструментов: вид сообщает только, как построить луч
/// (pickRequest) и как собрать базовые хиты сцены (pick).
///
/// Порядок обработки события мыши:
///   Move:   обновить позицию -> updatePickResult() -> ToolBox::mouseMove
///           (при активном drag — ToolBox::mouseDrag);
///   Press:  updatePickResult() -> ToolBox::mouseDown;
///   Release: ToolBox::mouseUp -> ToolBox::mouseClick (если это был клик).
/// На старте drag курсор возвращается в точку нажатия и пере-пикивается, чтобы
/// тащился именно тот объект, который был под курсором при нажатии.
class ViewConnector : public EventProcessor {
public:
	~ViewConnector() override;

	ViewConnector(const ViewConnector&) = delete;
	ViewConnector& operator=(const ViewConnector&) = delete;

	const Ray& pickRay() const;
	const PickResult& pickResult() const;

	/// Правило F. Возвращает true, если отмена кем-то обработана.
	bool cancel();

	void processEvent(const MouseEvent& event) override;
	void processEvent(const ScrollEvent& event) override;
	void processEvent(const GestureEvent& event) override;
	void processEvent(const KeyEvent& event) override;
	void processEvent(const CancelEvent& event) override;

	/// Отменяет активный drag, если он есть.
	bool cancelDrag();

	/// Удобные точки входа для backend-а: кадр и DnD без ручной сборки
	/// InputState. Для событий мыши используйте processEvent().
	void setRenderOptions(RenderContext& context);
	void renderTools(RenderContext& context, RenderBatch& batch);

	bool dragEnter(const QPointF& position, QStringView payload);
	void dragMove(const QPointF& position);
	void dragLeave();
	bool dragDrop(const QPointF& position);

protected:
	ViewConnector();

	void setToolBox(ToolBox& toolBox);
	ToolBox* toolBox() const;

	void addToolController(std::unique_ptr<ToolController> controller);

	/// Вызывается backend-ом перед press и внутри move/press/release.
	/// Базовый pick(ray) + chain.pick(...) активных инструментов.
	void updatePickResult();

	ToolChain& toolChain();

private:
	virtual PickRequest pickRequest(const QPointF& position) const = 0;
	virtual PickResult pick(const Ray& ray) const = 0;
	virtual void doShowPopupMenu();

	InputState makeInputState() const;
	void updateMousePosition(const MouseEvent& event);

	ToolBox* _toolBox = nullptr;
	ToolChain _chain;

	QPointF _mousePosition;
	QPointF _mouseDelta;
	QPointF _scrollDelta;
	Qt::KeyboardModifiers _modifierKeys = Qt::NoModifier;
	Qt::MouseButtons _mouseButtons = Qt::NoButton;

	Ray _pickRay;
	PickResult _pickResult;
	const Camera* _camera = nullptr;

	QPointF _pressPosition;
	Qt::MouseButton _pressButton = Qt::NoButton;
	bool _pressValid = false;
	bool _dragStarted = false;
	bool _gestureActive = false;
};

} // namespace Interaction
