#pragma once
#include "Libs/Board/board_types.h"
#include "Libs/Interaction/tools/tool_controller.h"

#include <QList>
#include <QPointF>
#include <QRectF>

class BoardCard;
class BoardItem;
class BoardLine;
class BoardView;

/// Инструмент доски. Активен всегда: выделение, перемещение, масштабирование,
/// соединения и рамка — это разные режимы одного инструмента.
class BoardInteractionTool final : public Interaction::Tool {
public:
	BoardInteractionTool();
};

/// Контроллер объектов доски для Libs/Interaction.
///
/// ViewConnector доставляет сюда события мыши и результаты пикинга, ToolBox
/// управляет активностью инструмента. Панорама, зум, контекстное меню и
/// редактирование текста остаются в BoardView: это свойства вида, а не
/// инструмента.
class BoardInteractionController final : public Interaction::ToolController {
public:
	BoardInteractionController(BoardView& view, Interaction::Tool& tool);

	Interaction::Tool& tool() override;
	const Interaction::Tool& tool() const override;

	void pick(const Interaction::InputState& inputState,
		Interaction::PickResult& pickResult) override;
	void mouseDown(const Interaction::InputState& inputState) override;
	void mouseMove(const Interaction::InputState& inputState) override;
	void mouseUp(const Interaction::InputState& inputState) override;
	bool mouseDoubleClick(const Interaction::InputState& inputState) override;
	bool cancel() override;

	/// Предпросмотр соединения для отрисовки в BoardView.
	bool connectionPreviewActive() const;
	BoardCard* connectionSourceCard() const;
	QPointF connectionStartScreen() const;
	QPointF connectionEndScreen() const;
	bool connectionTargetFound() const;

	/// Рамка выделения в экранных координатах.
	bool rubberBandActive() const;
	bool isInteracting() const;
	QRectF rubberBandScreenRect() const;

	/// Обновить курсор вне события Interaction (например, после панорамы).
	void refreshCursor(const QPointF& screenPoint);

private:
	enum class Mode {
		None,
		Move,
		Scale,
		LinePoint,
		Connection,
		RubberBand,
	};

	struct HandleHit {
		BoardCard* card = nullptr;
		int handle = 0;
		qreal distance = 0.0;
	};

	struct LineHandleHit {
		BoardLine* line = nullptr;
		BoardLineHandle handle = BoardLineHandle::Center;
		qreal distance = 0.0;
	};

	BoardView& _view;
	Interaction::Tool& _tool;

	Mode _mode = Mode::None;
	QPointF _pressScreen;
	QPointF _pressBoard;
	QPointF _lastBoard;
	QPointF _pointerScreen;
	bool _dragged = false;
	bool _pressCtrl = false;
	BoardItem* _pressItem = nullptr;
	bool _pressWasSelected = false;

	BoardCard* _scaleCard = nullptr;
	int _scaleHandle = 0;
	QRectF _scaleOriginalRect;

	BoardLine* _line = nullptr;
	BoardLineHandle _lineHandle = BoardLineHandle::Center;

	BoardCard* _connectionSource = nullptr;
	int _connectionSourceHandle = 0;
	BoardCard* _connectionTarget = nullptr;
	int _connectionTargetHandle = 0;

	QPointF _rubberStartScreen;
	QList<BoardItem*> _rubberBaseSelection;

	void startScale(BoardCard* card, int handle);
	void updateScale(const QPointF& boardPoint);
	void finishScale();

	void startConnection(BoardCard* card, int handle);
	void updateConnectionTarget(const QPointF& screenPoint);
	void finishConnection(const QPointF& screenPoint);

	void beginRubberBand(bool additive);
	void updateRubberBand(const QPointF& screenPoint);
	void finishRubberBand();

	void resetInteraction();
	void updateCursor(const Interaction::InputState& inputState);
	HandleHit handleAtScreen(const QPointF& screenPoint) const;
	LineHandleHit lineHandleAtScreen(const QPointF& screenPoint) const;
	HandleHit connectionPointAtScreen(const QPointF& screenPoint,
		const BoardCard* exclude) const;
	void requestRepaint();
};
