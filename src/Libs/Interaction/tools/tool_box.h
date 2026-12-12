#pragma once
#include "Libs/Interaction/core/input_state.h"
#include "Libs/Interaction/tools/tool.h"
#include "Libs/Interaction/tools/tool_chain.h"

#include <QObject>
#include <QStringView>

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace Interaction {

/// Реестр инструментов и единственный владелец состояния активации.
///
/// Отвечает за:
///   - exclusive-группы (взаимоисключающие инструменты);
///   - suppressWhileActive (временное подавление «фоновых» инструментов);
///   - стек модальных инструментов (Tool{false});
///   - монопольное владение GestureTracker/DropTracker;
///   - глобальный флаг enabled.
///
/// ToolBox не знает ни одного конкретного вида. Виды регистрируют свои
/// контроллеры в собственных ToolChain, а ToolBox диспетчеризует в переданную
/// цепочку.
///
/// Владение: ToolController владеет только ссылкой на Tool. Сами Tool должны
/// пережить ToolBox, если добавлены через addTool(Tool&) (borrowed); вариант
/// addTool(std::unique_ptr<Tool>) передаёт владение ToolBox.
///
/// Потокобезопасность: не потокобезопасен, как и вся библиотека; вызовы должны
/// идти из потока UI.
class ToolBox : public QObject {
	Q_OBJECT

public:
	explicit ToolBox(QObject* parent = nullptr);
	~ToolBox() override;

	/// Регистрирует инструмент, не забирая владение. Повторная регистрация
	/// игнорируется.
	void addTool(Tool& tool);

	/// Регистрирует инструмент с передачей владения. Возвращает ссылку на него.
	Tool& addTool(std::unique_ptr<Tool> tool);

	/// Взаимоисключающая группа: активация любого участника деактивирует
	/// остальных активных участников. Участники автоматически регистрируются.
	template <typename... T>
	void addExclusiveToolGroup(T&... tools) {
		static_assert(sizeof...(T) > 0, "exclusive group must not be empty");
		static_assert((std::is_convertible_v<T*, Tool*> && ...), "all arguments must derive from Tool");

		std::vector<Tool*> group;
		group.reserve(sizeof...(T));
		(group.push_back(static_cast<Tool*>(&tools)), ...);
		for (Tool* tool : group) {
			ensureTool(*tool);
		}
		_exclusiveGroups.push_back(std::move(group));
	}

	/// Пока primary активен, перечисленные инструменты деактивированы.
	/// После деактивации primary они восстанавливаются, если были активны до
	/// подавления. Участники автоматически регистрируются.
	template <typename... T>
	void suppressWhileActive(Tool& primary, T&... suppressed) {
		static_assert((std::is_convertible_v<T*, Tool*> && ...), "all suppressed arguments must derive from Tool");

		ensureTool(primary);
		std::vector<Tool*> list;
		list.reserve(sizeof...(T));
		(list.push_back(static_cast<Tool*>(&suppressed)), ...);
		for (Tool* tool : list) {
			ensureTool(*tool);
		}
		_suppressions.push_back(Suppression{&primary, std::move(list)});

		// Если ведущий уже активен, подавление применяется немедленно.
		if (primary.active()) {
			applySuppression(primary);
		}
	}

	/// Правило G: добавить хиты активных инструментов поверх базового результата.
	void pick(ToolChain& chain, const InputState& inputState, PickResult& pickResult);

	/// Правило A: fan-out. Все методы игнорируются при enabled() == false.
	void mouseDown(ToolChain& chain, const InputState& inputState) const;
	void mouseUp(ToolChain& chain, const InputState& inputState) const;
	void mouseMove(ToolChain& chain, const InputState& inputState);
	void mouseScroll(ToolChain& chain, const InputState& inputState);
	void modifierKeyChange(ToolChain& chain, const InputState& inputState) const;

	/// Правило B: short-circuit.
	bool mouseClick(ToolChain& chain, const InputState& inputState) const;
	bool mouseDoubleClick(ToolChain& chain, const InputState& inputState) const;

	/// Правило E: захват drag. Пока drag активен, mouseMove/mouseScroll идут
	/// в трекер, а не в цепочку.
	void startMouseDrag(ToolChain& chain, const InputState& inputState);
	bool mouseDrag(const InputState& inputState);
	void endMouseDrag(const InputState& inputState);
	void cancelMouseDrag();

	/// Жесты тачпада подчиняются тем же правилам, что и drag.
	void startGesture(ToolChain& chain, const InputState& inputState);
	void gesturePan(const InputState& inputState);
	void gestureZoom(const InputState& inputState);
	void gestureRotate(const InputState& inputState);
	void gestureEnd(const InputState& inputState);

	/// DnD. dragEnter возвращает false, если ни один активный контроллер не
	/// принял payload; в этом случае состояние ToolBox не меняется.
	bool dragEnter(ToolChain& chain, const InputState& inputState, QStringView payload);
	void dragMove(const InputState& inputState);
	void dragLeave(const InputState& inputState);
	bool dragDrop(const InputState& inputState);

	void setRenderOptions(ToolChain& chain, const InputState& inputState, RenderContext& context);
	void renderTools(ToolChain& chain, const InputState& inputState, RenderContext& context, RenderBatch& batch);

	/// Активация/деактивация через реестр. toggleTool учитывает эксклюзивные
	/// группы и подавление через сигналы Tool.
	void toggleTool(Tool& tool);
	bool deactivateTool(Tool& tool);
	bool deactivateCurrentTool();
	void deactivateAllTools();

	bool enabled() const;
	void enable();
	/// Запрещено во время drag: контракт требует сначала завершить/отменить drag.
	void disable();

	bool selectionOwnedByTool() const;
	bool dragging() const;

	/// Правило F: активный drag -> chain.cancel() -> верхний модальный инструмент.
	bool cancel(ToolChain& chain);

private:
	struct Suppression {
		Tool* primary = nullptr;
		std::vector<Tool*> suppressed;
	};

	struct SuppressionState {
		Tool* primary = nullptr;
		std::vector<Tool*> wasActive;
	};

	void ensureTool(Tool& tool);
	void onToolActivated(Tool& tool);
	void onToolDeactivated(Tool& tool);
	void enforceExclusiveGroups(Tool& tool);
	bool isSuppressedByActive(const Tool& tool) const;
	void applySuppression(Tool& tool);
	void restoreSuppressed(Tool& tool);
	void pushModal(Tool& tool);
	void removeModal(const Tool* tool);
	Tool* topModal();

	bool updateDrag(const InputState& inputState);
	bool updateGesture(const InputState& inputState);
	void cancelDragInternal();

	std::vector<Tool*> _tools;
	std::vector<std::unique_ptr<Tool>> _ownedTools;

	std::vector<std::vector<Tool*>> _exclusiveGroups;
	std::vector<Suppression> _suppressions;
	std::vector<SuppressionState> _suppressedActive;
	std::vector<Tool*> _modalStack;

	std::unique_ptr<GestureTracker> _dragTracker;
	std::unique_ptr<GestureTracker> _gestureTracker;
	std::unique_ptr<DropTracker> _dropTracker;

	bool _dragging = false;
	bool _enabled = true;
	bool _deactivatingAll = false;
};

} // namespace Interaction
