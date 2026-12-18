#include "Libs/Board/view/board_view/board_interaction_controller.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/model/board_connection_path.h"
#include "Libs/Board/view/board_view.h"

#include <QSet>

#include <cmath>
#include <limits>

namespace {

constexpr qreal kHandleHitRadius = 9.0;
constexpr qreal kLineHandleHitRadius = 12.0;
constexpr qreal kConnectionHitRadius = 12.0;
constexpr qreal kDragThreshold = 3.0;
constexpr qreal kMinCardWidth = 32.0;
constexpr qreal kMinCardHeight = 20.0;
constexpr Interaction::TypeMask kConnectionHitType = 1u << 4;
constexpr Interaction::TypeMask kLineHandleHitType = 1u << 5;

constexpr BoardCardHandle kCornerHandles[] = {
	BoardCardHandle::TopLeftCorner,
	BoardCardHandle::TopRightCorner,
	BoardCardHandle::BottomRightCorner,
	BoardCardHandle::BottomLeftCorner,
};

constexpr BoardCardHandle kConnectionHandles[] = {
	BoardCardHandle::TopConnection,
	BoardCardHandle::RightConnection,
	BoardCardHandle::BottomConnection,
	BoardCardHandle::LeftConnection,
};

constexpr BoardLineHandle kLineHandles[] = {
	BoardLineHandle::Start,
	BoardLineHandle::End,
	BoardLineHandle::Center,
};

qreal distance(const QPointF& left, const QPointF& right) {
	return std::hypot(left.x() - right.x(), left.y() - right.y());
}

QRectF scaledCardRect(const QRectF& original, BoardCardHandle corner,
	const QPointF& pointer, BoardScaleMode mode, bool verticalAllowed) {
	QPointF anchor;
	qreal width = 0.0;
	qreal height = 0.0;
	switch (corner) {
	case BoardCardHandle::TopLeftCorner:
		anchor = original.bottomRight();
		width = anchor.x() - pointer.x();
		height = anchor.y() - pointer.y();
		break;
	case BoardCardHandle::TopRightCorner:
		anchor = original.bottomLeft();
		width = pointer.x() - anchor.x();
		height = anchor.y() - pointer.y();
		break;
	case BoardCardHandle::BottomRightCorner:
		anchor = original.topLeft();
		width = pointer.x() - anchor.x();
		height = pointer.y() - anchor.y();
		break;
	case BoardCardHandle::BottomLeftCorner:
		anchor = original.topRight();
		width = anchor.x() - pointer.x();
		height = pointer.y() - anchor.y();
		break;
	default:
		return original;
	}

	width = qMax(kMinCardWidth, width);
	if (!verticalAllowed) {
		height = original.height();
	}
	else {
		height = qMax(kMinCardHeight, height);
	}

	if (verticalAllowed && mode == BoardScaleMode::PreserveAspect) {
		const qreal originalWidth = qMax(1.0, original.width());
		const qreal originalHeight = qMax(1.0, original.height());
		const qreal scaleX = width / originalWidth;
		const qreal scaleY = height / originalHeight;
		qreal factor = qAbs(scaleX - 1.0) >= qAbs(scaleY - 1.0) ? scaleX : scaleY;
		factor = qMax(factor, kMinCardWidth / originalWidth);
		factor = qMax(factor, kMinCardHeight / originalHeight);
		width = originalWidth * factor;
		height = originalHeight * factor;
	}

	switch (corner) {
	case BoardCardHandle::TopLeftCorner:
		return verticalAllowed
			? QRectF(anchor.x() - width, anchor.y() - height, width, height)
			: QRectF(anchor.x() - width, original.y(), width, original.height());
	case BoardCardHandle::TopRightCorner:
		return verticalAllowed
			? QRectF(anchor.x(), anchor.y() - height, width, height)
			: QRectF(anchor.x(), original.y(), width, original.height());
	case BoardCardHandle::BottomRightCorner:
		return verticalAllowed
			? QRectF(anchor.x(), anchor.y(), width, height)
			: QRectF(anchor.x(), original.y(), width, original.height());
	case BoardCardHandle::BottomLeftCorner:
		return verticalAllowed
			? QRectF(anchor.x() - width, anchor.y(), width, height)
			: QRectF(anchor.x() - width, original.y(), width, original.height());
	default:
		return original;
	}
}

Qt::CursorShape cursorForCorner(int handle, bool verticalAllowed) {
	if (!verticalAllowed) {
		return Qt::SizeHorCursor;
	}
	switch (static_cast<BoardCardHandle>(handle)) {
	case BoardCardHandle::TopLeftCorner:
	case BoardCardHandle::BottomRightCorner:
		return Qt::SizeFDiagCursor;
	case BoardCardHandle::TopRightCorner:
	case BoardCardHandle::BottomLeftCorner:
		return Qt::SizeBDiagCursor;
	default:
		return Qt::ArrowCursor;
	}
}

QPointF handleBoardPoint(BoardCard* card, BoardCardHandle handle) {
	return boardIsCornerHandle(handle)
		? boardCardCornerPoint(card->rect(), handle)
		: boardCardConnectionPoint(card->rect(), handle);
}

QPointF lineHandleBoardPoint(const BoardLine* line, BoardLineHandle handle) {
	switch (handle) {
	case BoardLineHandle::Start:
		return line->start();
	case BoardLineHandle::End:
		return line->end();
	case BoardLineHandle::Center:
		return (line->start() + line->end()) / 2.0;
	}
	return {};
}

} // namespace

BoardInteractionTool::BoardInteractionTool()
	: Tool(true) {
}

BoardInteractionController::BoardInteractionController(BoardView& view,
	Interaction::Tool& tool)
	: _view(view)
	, _tool(tool) {
}

Interaction::Tool& BoardInteractionController::tool() {
	return _tool;
}

const Interaction::Tool& BoardInteractionController::tool() const {
	return _tool;
}

void BoardInteractionController::requestRepaint() {
	_view.update();
}

void BoardInteractionController::pick(const Interaction::InputState& inputState,
	Interaction::PickResult& pickResult) {
	const QPointF boardPoint(inputState.pickRay().origin.x(),
		inputState.pickRay().origin.y());
	const qreal tolerance = 4.0 / _view.zoom();
	Board& board = *_view.board();

	// Ручки выбранных карточек: ближайшая определяется по error (расстоянию
	// в экранных пикселях), поэтому их можно запрашивать отдельным фильтром.
	const QList<BoardItem*> selected = board.selectedItems();
	for (BoardItem* item : selected) {
		auto* card = dynamic_cast<BoardCard*>(item);
		if (!card) {
			continue;
		}
		for (const BoardCardHandle handle : kConnectionHandles) {
			const QPointF point = _view.toScreen(handleBoardPoint(card, handle));
			const qreal error = distance(point, inputState.mousePosition());
			Interaction::Hit hit;
			hit.typeMask = Interaction::typeMask(Interaction::HitType::Handle);
			hit.error = error;
			hit.hitPoint = QVector3D(float(handleBoardPoint(card, handle).x()),
				float(handleBoardPoint(card, handle).y()), 0.0f);
			hit.id = static_cast<int>(handle);
			hit.userData = card;
			pickResult.addHit(hit);
		}
		for (const BoardCardHandle handle : kCornerHandles) {
			const QPointF point = _view.toScreen(handleBoardPoint(card, handle));
			const qreal error = distance(point, inputState.mousePosition());
			Interaction::Hit hit;
			hit.typeMask = Interaction::typeMask(Interaction::HitType::Handle);
			hit.error = error;
			hit.hitPoint = QVector3D(float(handleBoardPoint(card, handle).x()),
				float(handleBoardPoint(card, handle).y()), 0.0f);
			hit.id = static_cast<int>(handle);
			hit.userData = card;
			pickResult.addHit(hit);
		}
	}
	for (BoardItem* item : selected) {
		auto* line = dynamic_cast<BoardLine*>(item);
		if (!line || line->locked()) {
			continue;
		}
		for (const BoardLineHandle handle : kLineHandles) {
			const QPointF boardPoint = lineHandleBoardPoint(line, handle);
			const QPointF point = _view.toScreen(boardPoint);
			Interaction::Hit hit;
			hit.typeMask = kLineHandleHitType;
			hit.error = distance(point, inputState.mousePosition());
			hit.hitPoint = QVector3D(float(boardPoint.x()),
				float(boardPoint.y()), 0.0f);
			hit.id = static_cast<int>(handle);
			hit.userData = line;
			pickResult.addHit(hit);
		}
	}

	// Связи: отдельный тип хита, чтобы клик по линии не превращался в клик по
	// карточке под ней. Индекс устойчив до ближайшего изменения списка.
	const auto& connections = board.connections();
	for (int index = connections.size() - 1; index >= 0; index--) {
		const BoardConnection& connection = connections[index];
		const BoardCard* from = board.cardById(connection.fromCardId);
		const BoardCard* to = board.cardById(connection.toCardId);
		if (!from || !to) {
			continue;
		}
		if (!boardConnectionHitTest(connection, from->rect(), to->rect(),
			boardPoint, tolerance)) {
			continue;
		}
		Interaction::Hit hit;
		hit.typeMask = kConnectionHitType;
		hit.hitPoint = QVector3D(float(boardPoint.x()), float(boardPoint.y()), 0.0f);
		hit.id = index;
		pickResult.addHit(hit);
		break;
	}

	// Верхний элемент под точкой (включая заблокированный): контроллер сам
	// решает, можно ли его выделять.
	if (BoardItem* top = board.itemAt(boardPoint, tolerance)) {
		Interaction::Hit hit;
		hit.typeMask = Interaction::typeMask(Interaction::HitType::Scene);
		hit.hitPoint = QVector3D(float(boardPoint.x()), float(boardPoint.y()), 0.0f);
		hit.error = 0.0;
		hit.id = 0;
		hit.userData = top;
		pickResult.addHit(hit);
	}
}

BoardInteractionController::HandleHit
BoardInteractionController::handleAtScreen(const QPointF& screenPoint) const {
	HandleHit best;
	best.distance = std::numeric_limits<qreal>::max();
	const QList<BoardItem*> selected = _view.board()->selectedItems();
	for (BoardItem* item : selected) {
		auto* card = dynamic_cast<BoardCard*>(item);
		if (!card) {
			continue;
		}
		for (const BoardCardHandle handle : kCornerHandles) {
			const QPointF point = _view.toScreen(handleBoardPoint(card, handle));
			const qreal value = distance(point, screenPoint);
			if (value <= kHandleHitRadius && value < best.distance) {
				best.card = card;
				best.handle = static_cast<int>(handle);
				best.distance = value;
			}
		}
		for (const BoardCardHandle handle : kConnectionHandles) {
			const QPointF point = _view.toScreen(handleBoardPoint(card, handle));
			const qreal value = distance(point, screenPoint);
			if (value <= kHandleHitRadius && value < best.distance) {
				best.card = card;
				best.handle = static_cast<int>(handle);
				best.distance = value;
			}
		}
	}
	return best;
}

BoardInteractionController::LineHandleHit
BoardInteractionController::lineHandleAtScreen(const QPointF& screenPoint) const {
	LineHandleHit best;
	best.distance = std::numeric_limits<qreal>::max();
	for (BoardItem* item : _view.board()->selectedItems()) {
		auto* line = dynamic_cast<BoardLine*>(item);
		if (!line || line->locked()) {
			continue;
		}
		for (const BoardLineHandle handle : kLineHandles) {
			const QPointF point = _view.toScreen(lineHandleBoardPoint(line, handle));
			const qreal value = distance(point, screenPoint);
			if (value <= kLineHandleHitRadius && value < best.distance) {
				best.line = line;
				best.handle = handle;
				best.distance = value;
			}
		}
	}
	return best;
}

BoardInteractionController::HandleHit
BoardInteractionController::connectionPointAtScreen(const QPointF& screenPoint,
	const BoardCard* exclude) const {
	HandleHit best;
	best.distance = kConnectionHitRadius + 1.0;
	const auto& items = _view.board()->items();
	for (auto iterator = items.rbegin(); iterator != items.rend(); iterator++) {
		auto* card = dynamic_cast<BoardCard*>(iterator->get());
		if (!card || card == exclude) {
			continue;
		}
		if (!card->connectionsAllowed()) {
			continue;
		}
		for (const BoardCardHandle handle : kConnectionHandles) {
			const QPointF point = _view.toScreen(card->connectionPoint(handle));
			const qreal value = distance(point, screenPoint);
			if (value <= kConnectionHitRadius && value < best.distance) {
				best.card = card;
				best.handle = static_cast<int>(handle);
				best.distance = value;
			}
		}
	}
	return best;
}

void BoardInteractionController::updateCursor(
	const Interaction::InputState& inputState) {
	if (_mode == Mode::Scale) {
		const bool vertical = _scaleCard && _scaleCard->verticalResizeAllowed();
		_view.setCursor(cursorForCorner(_scaleHandle, vertical));
		return;
	}
	if (_mode == Mode::Connection) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}
	if (_mode == Mode::Move) {
		_view.setCursor(Qt::SizeAllCursor);
		return;
	}
	if (_mode == Mode::LinePoint) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}
	if (_mode == Mode::RubberBand) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}

	const Interaction::Hit* lineHandle = inputState.pickResult().first(
		kLineHandleHitType);
	if (lineHandle && lineHandle->error <= kLineHandleHitRadius
		&& lineHandle->userData) {
		_view.setCursor(static_cast<BoardLineHandle>(lineHandle->id)
			== BoardLineHandle::Center
			? Qt::SizeAllCursor : Qt::CrossCursor);
		return;
	}
	const Interaction::Hit* handle = inputState.pickResult().first(
		Interaction::HitType::Handle);
	if (handle && handle->error <= kHandleHitRadius && handle->userData) {
		const auto* card = static_cast<const BoardCard*>(handle->userData);
		_view.setCursor(boardIsCornerHandle(static_cast<BoardCardHandle>(handle->id))
			? cursorForCorner(handle->id, card->verticalResizeAllowed())
			: Qt::CrossCursor);
		return;
	}
	const Interaction::Hit* connection = inputState.pickResult().first(
		kConnectionHitType);
	if (connection) {
		_view.setCursor(Qt::PointingHandCursor);
		return;
	}
	const Interaction::Hit* scene = inputState.pickResult().first(
		Interaction::HitType::Scene);
	if (scene && scene->userData) {
		const auto* item = static_cast<const BoardItem*>(scene->userData);
		_view.setCursor(item->locked() ? Qt::ArrowCursor : Qt::SizeAllCursor);
		return;
	}
	_view.setCursor(Qt::ArrowCursor);
}

void BoardInteractionController::refreshCursor(const QPointF& screenPoint) {
	if (_mode == Mode::Scale) {
		const bool vertical = _scaleCard && _scaleCard->verticalResizeAllowed();
		_view.setCursor(cursorForCorner(_scaleHandle, vertical));
		return;
	}
	if (_mode == Mode::Connection) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}
	if (_mode == Mode::Move) {
		_view.setCursor(Qt::SizeAllCursor);
		return;
	}
	if (_mode == Mode::LinePoint) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}
	if (_mode == Mode::RubberBand) {
		_view.setCursor(Qt::CrossCursor);
		return;
	}
	const LineHandleHit lineHandle = lineHandleAtScreen(screenPoint);
	if (lineHandle.line) {
		_view.setCursor(lineHandle.handle == BoardLineHandle::Center
			? Qt::SizeAllCursor : Qt::CrossCursor);
		return;
	}
	const HandleHit handle = handleAtScreen(screenPoint);
	if (handle.card) {
		_view.setCursor(boardIsCornerHandle(static_cast<BoardCardHandle>(handle.handle))
			? cursorForCorner(handle.handle, handle.card->verticalResizeAllowed())
			: Qt::CrossCursor);
		return;
	}
	if (_view.board()->connectionAt(_view.toBoard(screenPoint),
		4.0 / _view.zoom())) {
		_view.setCursor(Qt::PointingHandCursor);
		return;
	}
	const BoardItem* item = _view.board()->itemAt(
		_view.toBoard(screenPoint), 4.0 / _view.zoom());
	if (item) {
		_view.setCursor(item->locked() ? Qt::ArrowCursor : Qt::SizeAllCursor);
		return;
	}
	_view.setCursor(Qt::ArrowCursor);
}

void BoardInteractionController::mouseDown(
	const Interaction::InputState& inputState) {
	_view.commitEditing();
	_pressScreen = inputState.mousePosition();
	_pointerScreen = _pressScreen;
	_pressBoard = _view.toBoard(_pressScreen);
	_lastBoard = _pressBoard;
	_dragged = false;
	_pressCtrl = inputState.modifierKeysPressed(Qt::ControlModifier);
	_pressItem = nullptr;
	_pressWasSelected = false;

	const Interaction::Hit* handleHit = inputState.pickResult().first(
		Interaction::HitType::Handle);
	const Interaction::Hit* lineHandleHit = inputState.pickResult().first(
		kLineHandleHitType);
	if (lineHandleHit && lineHandleHit->error <= kLineHandleHitRadius
		&& lineHandleHit->userData) {
		auto* line = static_cast<BoardLine*>(lineHandleHit->userData);
		const auto handle = static_cast<BoardLineHandle>(lineHandleHit->id);
		if (line->locked()) {
			updateCursor(inputState);
			return;
		}
		_pressItem = line;
		_pressWasSelected = true;
		if (handle == BoardLineHandle::Center) {
			_mode = Mode::Move;
		}
		else {
			_mode = Mode::LinePoint;
			_line = line;
			_lineHandle = handle;
		}
		_view.board()->beginBatch();
		updateCursor(inputState);
		return;
	}
	if (handleHit && handleHit->error <= kHandleHitRadius
		&& handleHit->userData) {
		auto* card = static_cast<BoardCard*>(handleHit->userData);
		const auto handle = static_cast<BoardCardHandle>(handleHit->id);
		if (boardIsCornerHandle(handle)) {
			startScale(card, handleHit->id);
		}
		else {
			startConnection(card, handleHit->id);
		}
		updateCursor(inputState);
		return;
	}

	const Interaction::Hit* connectionHit = inputState.pickResult().first(
		kConnectionHitType);
	if (connectionHit) {
		const auto& connections = _view.board()->connections();
		if (connectionHit->id >= 0 && connectionHit->id < connections.size()) {
			const QString id = connections.at(connectionHit->id).id;
			if (_view.board()->selectedConnectionId() == id) {
				_view.board()->clearConnectionSelection();
			}
			else {
				_view.board()->selectConnection(id);
			}
		}
		resetInteraction();
		updateCursor(inputState);
		requestRepaint();
		return;
	}
	const Interaction::Hit* scene = inputState.pickResult().first(
		Interaction::HitType::Scene);
	BoardItem* item = scene && scene->userData
		? static_cast<BoardItem*>(scene->userData) : nullptr;
	if (item && item->locked()) {
		updateCursor(inputState);
		return;
	}

	if (item) {
		_pressItem = item;
		_pressWasSelected = item->selected();
		Board& board = *_view.board();
		if (_pressCtrl) {
			if (_pressWasSelected) {
				board.deselectItem(item);
				_pressItem = nullptr;
				updateCursor(inputState);
				return;
			}
			board.selectItem(item, true);
		}
		else if (!_pressWasSelected) {
			board.selectOnly(QList<BoardItem*>{ item });
		}
		_mode = Mode::Move;
		board.beginBatch();
		updateCursor(inputState);
		return;
	}

	beginRubberBand(_pressCtrl);
	updateCursor(inputState);
}

void BoardInteractionController::beginRubberBand(bool additive) {
	_mode = Mode::RubberBand;
	_rubberStartScreen = _pressScreen;
	_rubberBaseSelection = additive
		? _view.board()->selectedItems() : QList<BoardItem*>{};
	if (!additive) {
		_view.board()->clearSelection();
	}
}

void BoardInteractionController::mouseMove(
	const Interaction::InputState& inputState) {
	_pointerScreen = inputState.mousePosition();

	switch (_mode) {
	case Mode::Move: {
		const qreal movement = distance(_pressScreen, _pointerScreen);
		if (!_dragged && movement < kDragThreshold) {
			return;
		}
		_dragged = true;
		const QPointF boardPoint = _view.toBoard(_pointerScreen);
		const QPointF delta = boardPoint - _lastBoard;
		_lastBoard = boardPoint;
		if (!delta.isNull()) {
			_view.board()->moveSelection(delta);
			requestRepaint();
		}
		return;
	}
	case Mode::Scale:
		updateScale(_view.toBoard(_pointerScreen));
		return;
	case Mode::LinePoint: {
		if (!_line) {
			return;
		}
		const QPointF boardPoint = _view.toBoard(_pointerScreen);
		if (_lineHandle == BoardLineHandle::Start) {
			_line->setStart(boardPoint);
		}
		else {
			_line->setEnd(boardPoint);
		}
		_dragged = true;
		requestRepaint();
		return;
	}
	case Mode::Connection:
		updateConnectionTarget(_pointerScreen);
		return;
	case Mode::RubberBand: {
		if (!_dragged && distance(_pressScreen, _pointerScreen) < kDragThreshold) {
			return;
		}
		_dragged = true;
		updateRubberBand(_pointerScreen);
		return;
	}
	case Mode::None:
		updateCursor(inputState);
		return;
	}
}

void BoardInteractionController::mouseUp(
	const Interaction::InputState& inputState) {
	_pointerScreen = inputState.mousePosition();

	switch (_mode) {
	case Mode::Move:
		_view.board()->endBatch();
		if (!_dragged && _pressItem && _pressWasSelected && !_pressCtrl) {
			_view.board()->deselectItem(_pressItem);
		}
		resetInteraction();
		break;
	case Mode::Scale:
		finishScale();
		break;
	case Mode::LinePoint:
		_view.board()->endBatch();
		resetInteraction();
		break;
	case Mode::Connection:
		finishConnection(_pointerScreen);
		break;
	case Mode::RubberBand:
		finishRubberBand();
		break;
	case Mode::None:
		break;
	}
	refreshCursor(_pointerScreen);
	requestRepaint();
}

bool BoardInteractionController::mouseDoubleClick(
	const Interaction::InputState& inputState) {
	// Ctrl+клик — это добавление/снятие объекта в групповом выделении.
	// Второй клик Qt приходит как DoubleClick: обрабатываем его как обычное
	// переключение, не сбрасывая остальную группу на одном объекте.
	if (inputState.modifierKeysPressed(Qt::ControlModifier)) {
		const Interaction::Hit* scene = inputState.pickResult().first(
			Interaction::HitType::Scene);
		if (scene && scene->userData) {
			auto* item = static_cast<BoardItem*>(scene->userData);
			if (!item->locked()) {
				_view.board()->toggleSelected(item);
			}
		}
		return true;
	}
	_view.commitEditing();
	const Interaction::Hit* scene = inputState.pickResult().first(
		Interaction::HitType::Scene);
	if (!scene || !scene->userData) {
		return false;
	}
	auto* card = dynamic_cast<BoardCard*>(static_cast<BoardItem*>(scene->userData));
	if (!card || card->locked()) {
		return false;
	}
	_view.board()->selectOnly(QList<BoardItem*>{ card });
	_view.beginEditing(card);
	return true;
}

bool BoardInteractionController::cancel() {
	if (_mode == Mode::None) {
		return false;
	}
	switch (_mode) {
	case Mode::Move:
	case Mode::Scale:
	case Mode::Connection:
		_view.board()->abortBatch();
		break;
	case Mode::RubberBand:
		_view.board()->selectOnly(_rubberBaseSelection);
		break;
	case Mode::None:
		break;
	}
	resetInteraction();
	refreshCursor(_pointerScreen);
	requestRepaint();
	return true;
}

void BoardInteractionController::resetInteraction() {
	_mode = Mode::None;
	_dragged = false;
	_pressItem = nullptr;
	_pressWasSelected = false;
	_scaleCard = nullptr;
	_line = nullptr;
	_lineHandle = BoardLineHandle::Center;
	_connectionSource = nullptr;
	_connectionTarget = nullptr;
	_connectionTargetHandle = 0;
	_rubberBaseSelection.clear();
}

void BoardInteractionController::startScale(BoardCard* card, int handle) {
	if (!card) {
		return;
	}
	_mode = Mode::Scale;
	_scaleCard = card;
	_scaleHandle = handle;
	_scaleOriginalRect = card->rect();
	_view.board()->beginBatch();
}

void BoardInteractionController::updateScale(const QPointF& boardPoint) {
	if (!_scaleCard) {
		return;
	}
	const QRectF candidate = scaledCardRect(_scaleOriginalRect,
		static_cast<BoardCardHandle>(_scaleHandle), boardPoint,
		_scaleCard->scaleMode(), _scaleCard->verticalResizeAllowed());
	if (candidate == _scaleCard->rect()) {
		return;
	}
	_scaleCard->setRect(candidate);
	_dragged = true;
	requestRepaint();
}

void BoardInteractionController::finishScale() {
	_view.board()->endBatch();
	resetInteraction();
	requestRepaint();
}

void BoardInteractionController::startConnection(BoardCard* card, int handle) {
	if (!card || !card->connectionsAllowed()) {
		return;
	}
	_mode = Mode::Connection;
	_connectionSource = card;
	_connectionSourceHandle = handle;
	_connectionTarget = nullptr;
	_connectionTargetHandle = 0;
	_view.board()->beginBatch();
	requestRepaint();
}

void BoardInteractionController::updateConnectionTarget(const QPointF& screenPoint) {
	const HandleHit target = connectionPointAtScreen(screenPoint, _connectionSource);
	_connectionTarget = target.card;
	_connectionTargetHandle = target.handle;
	if (target.card) {
		_dragged = true;
	}
	requestRepaint();
}

void BoardInteractionController::finishConnection(const QPointF& screenPoint) {
	updateConnectionTarget(screenPoint);
	if (_connectionSource && _connectionTarget) {
		_view.board()->connectCards(_connectionSource,
			static_cast<BoardCardHandle>(_connectionSourceHandle),
			_connectionTarget,
			static_cast<BoardCardHandle>(_connectionTargetHandle));
	}
	_view.board()->endBatch();
	resetInteraction();
	requestRepaint();
}

void BoardInteractionController::updateRubberBand(const QPointF& screenPoint) {
	const QRectF screenRect = QRectF(_rubberStartScreen, screenPoint).normalized();
	const QRectF boardRect = QRectF(_view.toBoard(screenRect.topLeft()),
		_view.toBoard(screenRect.bottomRight())).normalized();
	QList<BoardItem*> enclosed = _view.board()->itemsInRect(boardRect);
	if (_pressCtrl) {
		QSet<BoardItem*> merged;
		for (auto* item : _rubberBaseSelection) {
			merged.insert(item);
		}
		for (auto* item : enclosed) {
			merged.insert(item);
		}
		QList<BoardItem*> selection;
		selection.reserve(merged.size());
		for (auto* item : merged) {
			selection.append(item);
		}
		_view.board()->selectOnly(selection);
	}
	else {
		_view.board()->selectOnly(enclosed);
	}
	requestRepaint();
}

void BoardInteractionController::finishRubberBand() {
	if (!_dragged && !_pressCtrl) {
		_view.board()->clearSelection();
	}
	resetInteraction();
	requestRepaint();
}

bool BoardInteractionController::connectionPreviewActive() const {
	return _mode == Mode::Connection && _connectionSource != nullptr;
}

BoardCard* BoardInteractionController::connectionSourceCard() const {
	return _connectionSource;
}

QPointF BoardInteractionController::connectionStartScreen() const {
	if (!_connectionSource) {
		return {};
	}
	return _view.toScreen(_connectionSource->connectionPoint(
		static_cast<BoardCardHandle>(_connectionSourceHandle)));
}

QPointF BoardInteractionController::connectionEndScreen() const {
	if (_connectionTarget) {
		return _view.toScreen(_connectionTarget->connectionPoint(
			static_cast<BoardCardHandle>(_connectionTargetHandle)));
	}
	return _pointerScreen;
}

bool BoardInteractionController::connectionTargetFound() const {
	return _connectionTarget != nullptr;
}

bool BoardInteractionController::rubberBandActive() const {
	return _mode == Mode::RubberBand && _dragged;
}

bool BoardInteractionController::isInteracting() const {
	return _mode != Mode::None;
}

QRectF BoardInteractionController::rubberBandScreenRect() const {
	return QRectF(_rubberStartScreen, _pointerScreen).normalized();
}
