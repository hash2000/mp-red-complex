#pragma once
#include "Libs/Interaction/tools/tool.h"
#include "Libs/Interaction/tools/tool_chain.h"

#include <QStringView>

#include <memory>

namespace Interaction {

/// Композитный контроллер: для внешнего вида он выглядит как один
/// ToolController, внутри держит собственную ToolChain с тем же контрактом
/// приоритета.
///
/// Собственный Tool группы — это её «выключатель»: пока он неактивен, внешняя
/// цепочка не вызывает группу вовсе. Если Tool не передан снаружи, группа
/// создаёт собственный активный Tool.
class ToolControllerGroup : public ToolController {
public:
	ToolControllerGroup();
	explicit ToolControllerGroup(Tool& tool);
	~ToolControllerGroup() override;

	Tool& tool() override;
	const Tool& tool() const override;

	void pick(const InputState& inputState, PickResult& pickResult) override;
	void modifierKeyChange(const InputState& inputState) override;
	void mouseDown(const InputState& inputState) override;
	void mouseUp(const InputState& inputState) override;
	bool mouseClick(const InputState& inputState) override;
	bool mouseDoubleClick(const InputState& inputState) override;
	void mouseMove(const InputState& inputState) override;
	void mouseScroll(const InputState& inputState) override;
	std::unique_ptr<GestureTracker> acceptMouseDrag(const InputState& inputState) override;
	std::unique_ptr<GestureTracker> acceptGesture(const InputState& inputState) override;
	bool shouldAcceptDrop(const InputState& inputState, QStringView payload) const override;
	std::unique_ptr<DropTracker> acceptDrop(const InputState& inputState, QStringView payload) override;
	void setRenderOptions(const InputState& inputState, RenderContext& context) const override;
	void render(const InputState& inputState, RenderContext& context, RenderBatch& batch) override;
	bool cancel() override;

protected:
	/// Внутренний приоритет: порядок вызовов тот же, что и в ToolChain.
	void addController(std::unique_ptr<ToolController> controller);

	/// Хук: разрешает ли группа начать drag. Полезен, если группа хочет
	/// пропустить drag к внешним инструментам (например, при активном
	/// модификаторе).
	virtual bool doShouldHandleMouseDrag(const InputState&) const {
		return true;
	}

	/// Хук: разрешает ли группа принимать DnD. Вызывается до внутренней
	/// цепочки; по умолчанию — разрешено.
	virtual bool doShouldAcceptDrop(const InputState&, QStringView) const;

private:
	std::unique_ptr<Tool> _ownedTool;
	Tool* _tool = nullptr;
	ToolChain _chain;
};

} // namespace Interaction
