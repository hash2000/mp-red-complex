#include "Libs/Board/view/board_view.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/model/board_connection_path.h"
#include "Libs/Board/view/board_view/board_interaction_controller.h"
#include "Libs/Interaction/tools/tool_box.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QResizeEvent>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextOption>
#include <QTimer>
#include <QWheelEvent>

#include <cmath>

namespace {

constexpr qreal kMinZoom = 0.1;
constexpr qreal kMaxZoom = 8.0;
constexpr qreal kZoomStep = 1.15;
constexpr qreal kHandleRadius = 5.0;
constexpr qreal kLineEndHandleRadius = 8.0;
constexpr qreal kLineCenterHandleRadius = 6.0;
constexpr qreal kGlideStopSpeed = 30.0;
constexpr qreal kGlideStartSpeed = 150.0;
constexpr qreal kGlideMaxSpeed = 4000.0;



} // namespace

struct BoardView::Private {
	explicit Private(BoardView* view);


	QPointF toBoard(const QPointF& screenPoint) const;
	QPointF toScreen(const QPointF& boardPoint) const;
	QRectF mapRect(const QRectF& boardRect) const;


	void paintGrid(QPainter& painter) const;
	void paintConnections(QPainter& painter) const;
	void paintOverlay(QPainter& painter) const;

	void zoomAt(qreal factor, const QPointF& screenAnchor);
	void stopGlide();
	void startGlide();
	void stepGlide();


	void showContextMenu(const QPoint& position);

	void beginEditing(BoardCard* card);
	void commitEditing();
	void cancelEditing();
	void disposeEditor();
	void syncEditorFont();
	void updateEditorGeometry();
	void onEditorTextChanged();

	void beginHeaderEditing(BoardHeaderCard* header);
	void commitHeaderEditing();
	void cancelHeaderEditing();
	void disposeHeaderEditor();
	void updateHeaderEditorGeometry();

	BoardView* view = nullptr;
	Board board;
	BoardTheme theme;
	qreal scale = 1.0;
	QPointF origin;

	Interaction::ToolBox* toolBox = nullptr;
	BoardInteractionController* interaction = nullptr;

	QPointF panVelocity;
	QElapsedTimer panClock;
	QTimer glideTimer;
	bool panning = false;
	bool panMoved = false;
	QPointF panPressScreen;

	QTextEdit* editor = nullptr;
	BoardCard* editingCard = nullptr;
	QString editingCardId;
	BoardTextCard* editingText = nullptr;
	bool syncingEditor = false;

	QLineEdit* titleEditor = nullptr;
	BoardHeaderCard* editingHeader = nullptr;
	QString editingHeaderId;
};

BoardView::Private::Private(BoardView* ownerView)
	: view(ownerView) {
	glideTimer.setInterval(16);
	glideTimer.setTimerType(Qt::PreciseTimer);
	QObject::connect(&glideTimer, &QTimer::timeout, view, [this] { stepGlide(); });
	QObject::connect(&board, &Board::changed, view, [this] { this->view->update(); });
	QObject::connect(&board, &Board::selectionChanged, view, [this] { this->view->update(); });
}

QPointF BoardView::Private::toBoard(const QPointF& screenPoint) const {
	return (screenPoint - origin) / scale;
}

QPointF BoardView::Private::toScreen(const QPointF& boardPoint) const {
	return boardPoint * scale + origin;
}

QRectF BoardView::Private::mapRect(const QRectF& boardRect) const {
	return QRectF(toScreen(boardRect.topLeft()), toScreen(boardRect.bottomRight()))
		.normalized();
}


void BoardView::Private::paintGrid(QPainter& painter) const {
	const QRectF visible = QRectF(toBoard(QPointF(0.0, 0.0)),
		toBoard(QPointF(view->width(), view->height()))).normalized();
	qreal step = board.gridSize();
	while (step * scale < 8.0) {
		step *= 2.0;
	}
	if (step <= 0.0) {
		return;
	}

	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, false);

	const int firstColumn = static_cast<int>(std::floor(visible.left() / step));
	const int lastColumn = static_cast<int>(std::ceil(visible.right() / step));
	const int firstRow = static_cast<int>(std::floor(visible.top() / step));
	const int lastRow = static_cast<int>(std::ceil(visible.bottom() / step));

	for (int column = firstColumn; column <= lastColumn; column++) {
		const qreal boardX = column * step;
		const qreal screenX = toScreen(QPointF(boardX, 0.0)).x();
		painter.setPen(QPen(boardX == 0.0 ? theme.gridStrong : theme.grid, 0.0));
		painter.drawLine(QPointF(screenX, 0.0),
			QPointF(screenX, view->height()));
	}
	for (int row = firstRow; row <= lastRow; row++) {
		const qreal boardY = row * step;
		const qreal screenY = toScreen(QPointF(0.0, boardY)).y();
		painter.setPen(QPen(boardY == 0.0 ? theme.gridStrong : theme.grid, 0.0));
		painter.drawLine(QPointF(0.0, screenY),
			QPointF(view->width(), screenY));
	}
	painter.restore();
}

void BoardView::Private::paintConnections(QPainter& painter) const {
	const QString selectedId = board.selectedConnectionId();
	for (const auto& connection : board.connections()) {
		const BoardCard* from = board.cardById(connection.fromCardId);
		const BoardCard* to = board.cardById(connection.toCardId);
		if (!from || !to) {
			continue;
		}

		const bool selected = !selectedId.isEmpty()
			&& connection.id == selectedId;
		QPen pen(selected ? theme.selection : theme.connection);
		pen.setWidthF(selected ? 3.0 : 1.5);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		painter.drawPath(boardConnectionPath(connection,
			from->rect(), to->rect()));
	}
}

void BoardView::Private::paintOverlay(QPainter& painter) const {
	for (BoardItem* item : board.selectedItems()) {
		if (auto* card = dynamic_cast<BoardCard*>(item)) {
			const QRectF screenRect = mapRect(card->rect());
			painter.setPen(QPen(theme.selection, 1.5));
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(screenRect);

			const auto handlePoint = [this, card](BoardCardHandle handle) {
				return toScreen(boardIsCornerHandle(handle)
					? boardCardCornerPoint(card->rect(), handle)
					: boardCardConnectionPoint(card->rect(), handle));
			};

			static constexpr BoardCardHandle connectionHandles[] = {
				BoardCardHandle::TopConnection,
				BoardCardHandle::RightConnection,
				BoardCardHandle::BottomConnection,
				BoardCardHandle::LeftConnection,
			};
			for (const BoardCardHandle handle : connectionHandles) {
				const QPointF point = handlePoint(handle);
				painter.setPen(QPen(theme.handleBorder, 1.5));
				painter.setBrush(theme.selection);
				painter.drawEllipse(point, kHandleRadius, kHandleRadius);
			}

			static constexpr BoardCardHandle cornerHandles[] = {
				BoardCardHandle::TopLeftCorner,
				BoardCardHandle::TopRightCorner,
				BoardCardHandle::BottomRightCorner,
				BoardCardHandle::BottomLeftCorner,
			};
			for (const BoardCardHandle handle : cornerHandles) {
				const QPointF point = handlePoint(handle);
				painter.setPen(QPen(theme.selection, 1.5));
				painter.setBrush(theme.handleFill);
				painter.drawEllipse(point, kHandleRadius, kHandleRadius);
			}
		}
		else if (auto* line = dynamic_cast<BoardLine*>(item)) {
			const QPointF start = toScreen(line->start());
			const QPointF end = toScreen(line->end());

			// Места действий линии: концы двигают точки A/B, центр — всю линию.
			// Саму линию не перекрываем выделением, иначе тонкая линия и её
			// настройки теряются под цветом выделения.
			painter.setPen(QPen(theme.selection, 1.5));
			painter.setBrush(theme.handleFill);
			painter.drawEllipse(start, kLineEndHandleRadius,
				kLineEndHandleRadius);
			painter.drawEllipse(end, kLineEndHandleRadius,
				kLineEndHandleRadius);
			painter.setPen(QPen(theme.handleBorder, 1.5));
			painter.setBrush(theme.selection);
			painter.drawEllipse((start + end) / 2.0,
				kLineCenterHandleRadius, kLineCenterHandleRadius);
		}
		else {
			// Новый тип элемента без собственной обводки получает рамку по
			// видимым границам — базовое поведение расширяемой библиотеки.
			const QRectF bounds = mapRect(item->visualBounds());
			painter.setPen(QPen(theme.selection, 1.5, Qt::DashLine));
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(bounds);
		}
	}

	if (const BoardConnection* selected = board.selectedConnection()) {
		const QPointF start = toScreen(board.connectionStart(*selected));
		const QPointF end = toScreen(board.connectionEnd(*selected));
		painter.setPen(QPen(theme.selection, 2.0));
		painter.setBrush(theme.handleFill);
		painter.drawEllipse(start, kHandleRadius, kHandleRadius);
		painter.drawEllipse(end, kHandleRadius, kHandleRadius);
	}

	if (interaction && interaction->connectionPreviewActive()) {
		if (auto* source = interaction->connectionSourceCard()) {
			static constexpr BoardCardHandle handles[] = {
				BoardCardHandle::TopConnection,
				BoardCardHandle::RightConnection,
				BoardCardHandle::BottomConnection,
				BoardCardHandle::LeftConnection,
			};
			painter.setPen(QPen(theme.connectionPreview, 1.2));
			painter.setBrush(theme.background);
			for (const auto& item : board.items()) {
				auto* card = dynamic_cast<BoardCard*>(item.get());
				if (!card || card == source || !card->connectionsAllowed()) {
					continue;
				}
				for (const BoardCardHandle handle : handles) {
					painter.drawEllipse(toScreen(card->connectionPoint(handle)),
						kHandleRadius * 0.7, kHandleRadius * 0.7);
				}
			}
		}

		const QPointF start = interaction->connectionStartScreen();
		const QPointF end = interaction->connectionEndScreen();

		QPen pen(theme.connectionPreview);
		pen.setWidthF(1.5);
		pen.setStyle(Qt::DashLine);
		pen.setCapStyle(Qt::RoundCap);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		painter.drawLine(start, end);

		if (interaction->connectionTargetFound()) {
			painter.setPen(QPen(theme.selection, 2.0));
			painter.setBrush(Qt::NoBrush);
			painter.drawEllipse(end, 9.0, 9.0);
		}
	}

	if (interaction && interaction->rubberBandActive()) {
		const QRectF band = interaction->rubberBandScreenRect();
		painter.setPen(QPen(theme.selection, 1.0, Qt::DashLine));
		painter.setBrush(theme.rubberBandFill);
		painter.drawRect(band);
	}
}

void BoardView::Private::zoomAt(qreal factor, const QPointF& screenAnchor) {
	const qreal newScale = qBound(kMinZoom, scale * factor, kMaxZoom);
	if (qFuzzyCompare(newScale, scale)) {
		return;
	}
	const QPointF anchorBoard = toBoard(screenAnchor);
	scale = newScale;
	origin = screenAnchor - anchorBoard * scale;
	emit view->zoomChanged(scale);
	view->update();
}

void BoardView::Private::stopGlide() {
	glideTimer.stop();
	panVelocity = QPointF();
}

void BoardView::Private::startGlide() {
	const qreal speed = std::hypot(panVelocity.x(), panVelocity.y());
	if (speed < kGlideStartSpeed) {
		panVelocity = QPointF();
		return;
	}
	panClock.start();
	glideTimer.start();
}

void BoardView::Private::stepGlide() {
	const qint64 elapsedMs = panClock.restart();
	const qreal dt = qBound(0.0, static_cast<qreal>(elapsedMs) / 1000.0, 0.05);
	if (dt <= 0.0) {
		return;
	}
	origin += panVelocity * dt;
	panVelocity *= std::exp(-6.0 * dt);
	view->update();

	if (std::hypot(panVelocity.x(), panVelocity.y()) < kGlideStopSpeed) {
		stopGlide();
	}
}

void BoardView::Private::showContextMenu(const QPoint& position) {
	const QPointF boardPoint = toBoard(QPointF(position));
	if (const BoardConnection* connection = board.connectionAt(boardPoint,
		4.0 / scale)) {
		const QString connectionId = connection->id;
		board.selectConnection(connectionId);
		QMenu connectionMenu(view);
		QAction* removeAction = connectionMenu.addAction(
			QStringLiteral("Удалить"));
		QObject::connect(removeAction, &QAction::triggered, view,
			[this, connectionId] { board.removeConnection(connectionId); });
		connectionMenu.exec(view->mapToGlobal(position));
		return;
	}

	BoardItem* item = board.selectableItemAt(boardPoint, 4.0 / scale);
	if (item && !item->selected()) {
		board.selectOnly(QList<BoardItem*>{ item });
	}

	QMenu menu(view);
	if (auto* header = dynamic_cast<BoardHeaderCard*>(item)) {
		QAction* renameAction = menu.addAction(
			QStringLiteral("Переименовать"));
		QObject::connect(renameAction, &QAction::triggered, view,
			[this, header] { beginHeaderEditing(header); });
		menu.addSeparator();
	}

	QAction* undoAction = menu.addAction(QStringLiteral("Отменить"));
	undoAction->setShortcut(QKeySequence::Undo);
	undoAction->setEnabled(board.canUndo());
	QObject::connect(undoAction, &QAction::triggered, view, [this] { board.undo(); });

	QAction* redoAction = menu.addAction(QStringLiteral("Повторить"));
	redoAction->setShortcut(QKeySequence::Redo);
	redoAction->setEnabled(board.canRedo());
	QObject::connect(redoAction, &QAction::triggered, view, [this] { board.redo(); });

	menu.addSeparator();
	QAction* copyAction = menu.addAction(QStringLiteral("Копировать"));
	copyAction->setShortcut(QKeySequence::Copy);
	copyAction->setEnabled(board.selectedCount() > 0);
	QObject::connect(copyAction, &QAction::triggered, view,
		[this] { board.copySelection(); });

	QAction* cutAction = menu.addAction(QStringLiteral("Вырезать"));
	cutAction->setShortcut(QKeySequence::Cut);
	cutAction->setEnabled(board.selectedCount() > 0);
	QObject::connect(cutAction, &QAction::triggered, view,
		[this] { commitEditing(); board.cutSelection(); });

	QAction* pasteAction = menu.addAction(QStringLiteral("Вставить"));
	pasteAction->setShortcut(QKeySequence::Paste);
	pasteAction->setEnabled(board.canPaste());
	QObject::connect(pasteAction, &QAction::triggered, view,
		[this] { commitEditing(); board.paste(); });

	QAction* deleteAction = menu.addAction(QStringLiteral("Удалить"));
	deleteAction->setShortcut(QKeySequence::Delete);
	deleteAction->setEnabled(board.selectedCount() > 0);
	QObject::connect(deleteAction, &QAction::triggered, view,
		[this] { commitEditing(); board.removeSelected(); });

	menu.addSeparator();
	QMenu* orderMenu = menu.addMenu(QStringLiteral("Порядок"));
	QAction* toFront = orderMenu->addAction(QStringLiteral("На передний план"));
	QAction* forward = orderMenu->addAction(QStringLiteral("Выше"));
	QAction* backward = orderMenu->addAction(QStringLiteral("Ниже"));
	QAction* toBack = orderMenu->addAction(QStringLiteral("На задний план"));

	QObject::connect(toFront, &QAction::triggered, view, [this] {
		const QList<BoardItem*> targets = board.selectedItems();
		board.beginBatch();
		for (auto* target : targets) {
			board.bringToFront(target);
		}
		board.endBatch();
	});
	QObject::connect(forward, &QAction::triggered, view, [this] {
		const QList<BoardItem*> targets = board.selectedItems();
		board.beginBatch();
		for (auto* target : targets) {
			board.bringForward(target);
		}
		board.endBatch();
	});
	QObject::connect(backward, &QAction::triggered, view, [this] {
		const QList<BoardItem*> targets = board.selectedItems();
		board.beginBatch();
		for (auto* target : targets) {
			board.sendBackward(target);
		}
		board.endBatch();
	});
	QObject::connect(toBack, &QAction::triggered, view, [this] {
		const QList<BoardItem*> targets = board.selectedItems();
		board.beginBatch();
		for (auto* target : targets) {
			board.sendToBack(target);
		}
		board.endBatch();
	});

	const QList<BoardItem*> selected = board.selectedItems();
	BoardItem* hovered = board.itemAt(boardPoint, 4.0 / scale);
	if (hovered && hovered->locked()) {
		// Заблокированный элемент нельзя выделить, поэтому разблокировка
		// доступна прямо из меню под курсором.
		QAction* unlockAction = menu.addAction(QStringLiteral("Разблокировать"));
		QObject::connect(unlockAction, &QAction::triggered, view,
			[this, hovered] { board.setLocked(hovered, false); });
	}
	else if (!selected.isEmpty()) {
		QAction* lockAction = menu.addAction(QStringLiteral("Заблокировать"));
		QObject::connect(lockAction, &QAction::triggered, view, [this, selected] {
			board.beginBatch();
			for (auto* target : selected) {
				board.setLocked(target, true);
			}
			board.endBatch();
		});
	}

	menu.addSeparator();
	QAction* undoActionToggle = menu.addAction(QStringLiteral("Вести историю undo/redo"));
	undoActionToggle->setCheckable(true);
	undoActionToggle->setChecked(board.undoEnabled());
	QObject::connect(undoActionToggle, &QAction::toggled, view,
		[this](bool checked) { board.setUndoEnabled(checked); });

	menu.exec(view->mapToGlobal(position));
}

void BoardView::Private::updateEditorGeometry() {
	if (!editor || !editingCard
		|| board.cardById(editingCardId) != editingCard) {
		return;
	}

	const qreal padding = editingCard->contentPadding();
	QRectF editorRect = editingCard->rect();
	const QRectF content = editingCard->contentRect();
	const qreal contentTop = content.top() - padding;
	if (contentTop > editorRect.top()
		&& editorRect.bottom() - contentTop > padding) {
		// Подпись внутри карточки занимает верхнюю полосу: редактор начинается
		// под ней, чтобы текст не накладывался на подпись.
		editorRect.setTop(contentTop);
	}

	editor->setGeometry(mapRect(editorRect).toAlignedRect());
	editor->document()->setDocumentMargin(padding * scale);
}

void BoardView::Private::syncEditorFont() {
	if (!editor || !editingText || syncingEditor) {
		return;
	}
	if (board.cardById(editingCardId) != editingText) {
		return;
	}

	syncingEditor = true;
	QFont font = editingText->font();
	font.setPointSizeF(qMax(1.0, editingText->effectiveFontSize() * scale));
	editor->document()->setDefaultFont(font);

	const QTextCursor savedCursor = editor->textCursor();
	QTextCursor all(editor->document());
	all.select(QTextCursor::Document);
	editor->setTextCursor(all);
	editor->setCurrentFont(font);
	editor->setTextColor(editingText->resolvedTextColor(theme));

	QTextCursor restored(editor->document());
	restored.setPosition(savedCursor.position());
	editor->setTextCursor(restored);
	syncingEditor = false;
}

void BoardView::Private::onEditorTextChanged() {
	if (syncingEditor || !editor) {
		return;
	}
	if (editingText && board.cardById(editingCardId) == editingText) {
		editingText->setText(editor->toPlainText());
		syncEditorFont();
	}
}

void BoardView::Private::disposeEditor() {
	if (!editor) {
		editingCard = nullptr;
		editingCardId.clear();
		editingText = nullptr;
		return;
	}

	QTextEdit* dying = editor;
	editor = nullptr;
	editingCard = nullptr;
	editingCardId.clear();
	editingText = nullptr;

	dying->removeEventFilter(view);
	dying->hide();
	dying->deleteLater();
}

void BoardView::Private::beginHeaderEditing(BoardHeaderCard* header) {
	if (!header || header->locked()
		|| board.cardById(header->id()) != header) {
		return;
	}
	if (editingHeader == header && titleEditor) {
		titleEditor->setFocus(Qt::MouseFocusReason);
		return;
	}
	commitEditing();
	commitHeaderEditing();

	editingHeader = header;
	editingHeaderId = header->id();
	header->setTitleEditing(true);
	view->update();
	board.beginBatch();

	auto* edit = new QLineEdit(view);
	titleEditor = edit;
	edit->setObjectName(QStringLiteral("BoardHeaderTitleEditor"));
	edit->setFrame(false);
	edit->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	edit->setText(header->title());
	edit->selectAll();
	edit->installEventFilter(view);

	QPalette palette = edit->palette();
	palette.setColor(QPalette::Base, Qt::transparent);
	palette.setColor(QPalette::Window, Qt::transparent);
	palette.setColor(QPalette::Text,
		boardContrastText(header->background(), theme.text, theme.background));
	edit->setPalette(palette);
	edit->setAutoFillBackground(false);
	edit->setStyleSheet(QStringLiteral(
		"QLineEdit { background: transparent; border: none;"
		" padding: 0px; margin: 0px; }"));

	QFont font;
	font.setBold(true);
	font.setPointSizeF(qMax(8.0, 13.0 * scale));
	edit->setFont(font);

	updateHeaderEditorGeometry();
	edit->show();
	edit->setFocus(Qt::MouseFocusReason);
}

void BoardView::Private::updateHeaderEditorGeometry() {
	if (!titleEditor || !editingHeader
		|| board.cardById(editingHeaderId) != editingHeader) {
		return;
	}
	QRectF rect = mapRect(editingHeader->titleRect());
	rect.adjust(0.0, 3.0, 0.0, -3.0);
	titleEditor->setGeometry(rect.toAlignedRect());
}

void BoardView::Private::disposeHeaderEditor() {
	if (!titleEditor) {
		if (editingHeader) {
			editingHeader->setTitleEditing(false);
		}
		editingHeader = nullptr;
		editingHeaderId.clear();
		return;
	}
	QLineEdit* dying = titleEditor;
	titleEditor = nullptr;
	if (editingHeader) {
		editingHeader->setTitleEditing(false);
	}
	editingHeader = nullptr;
	editingHeaderId.clear();
	dying->removeEventFilter(view);
	dying->hide();
	dying->deleteLater();
}

void BoardView::Private::commitHeaderEditing() {
	if (!titleEditor) {
		return;
	}
	const bool headerAlive = editingHeader
		&& board.cardById(editingHeaderId) == editingHeader;
	const QString title = titleEditor->text();
	if (headerAlive) {
		editingHeader->setTitle(title);
	}
	disposeHeaderEditor();
	board.endBatch();
	view->setFocus(Qt::OtherFocusReason);
	view->update();
}

void BoardView::Private::cancelHeaderEditing() {
	if (!titleEditor) {
		return;
	}
	disposeHeaderEditor();
	board.abortBatch();
	view->setFocus(Qt::OtherFocusReason);
	view->update();
}

void BoardView::Private::beginEditing(BoardCard* card) {
	if (!card || card->locked() || board.cardById(card->id()) != card) {
		return;
	}
	if (editingCard == card) {
		return;
	}
	commitEditing();

	auto* textCard = dynamic_cast<BoardTextCard*>(card);
	if (!textCard) {
		return;
	}

	editingCard = card;
	editingCardId = card->id();
	editingText = textCard;
	board.beginBatch();

	auto* edit = new QTextEdit(view);
	editor = edit;
	edit->setFrameStyle(QFrame::NoFrame);
	edit->setAcceptRichText(false);
	edit->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	edit->setTabChangesFocus(true);
	edit->setAutoFillBackground(true);
	edit->installEventFilter(view);
	QObject::connect(edit, &QTextEdit::textChanged, view,
		[this] { onEditorTextChanged(); });

	QColor background = card->background();
	if (background.alpha() == 0) {
		background = theme.background;
	}
	QPalette palette = edit->palette();
	palette.setColor(QPalette::Base, background);
	palette.setColor(QPalette::Text, textCard->resolvedTextColor(theme));
	edit->setPalette(palette);
	edit->viewport()->setAutoFillBackground(true);
	edit->viewport()->setPalette(palette);

	syncingEditor = true;
	edit->setPlainText(textCard->text());
	edit->document()->setDocumentMargin(card->contentPadding() * scale);
	QTextCursor all(edit->document());
	all.select(QTextCursor::Document);
	edit->setTextCursor(all);
	// В QTextEdit вертикальное выравнивание не поддерживается: оно
	// применяется при отрисовке карточки.
	edit->setAlignment(boardTextAlignment(textCard->horizontalAlign()));
	syncingEditor = false;

	updateEditorGeometry();
	syncEditorFont();

	QTextCursor cursor = edit->textCursor();
	cursor.clearSelection();
	cursor.movePosition(QTextCursor::End);
	edit->setTextCursor(cursor);
	edit->show();
	edit->setFocus(Qt::MouseFocusReason);
}

void BoardView::Private::commitEditing() {
	if (!editor) {
		return;
	}
	const bool cardAlive = editingCard
		&& board.cardById(editingCardId) == editingCard;
	if (cardAlive && editingText) {
		editingText->setText(editor->toPlainText());
	}

	disposeEditor();
	board.endBatch();
	view->setFocus(Qt::OtherFocusReason);
	view->update();
}

void BoardView::Private::cancelEditing() {
	if (!editor) {
		return;
	}
	disposeEditor();
	board.abortBatch();
	view->setFocus(Qt::OtherFocusReason);
	view->update();
}

BoardView::BoardView(QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
	setAttribute(Qt::WA_OpaquePaintEvent);
	// Правая кнопка занята панорамой; меню открываем сами на отпускании без
	// протяжки, иначе порядок contextMenuEvent/mouseRelease зависит от платформы.
	setContextMenuPolicy(Qt::PreventContextMenu);
	setMinimumSize(200, 150);

	d->toolBox = new Interaction::ToolBox(this);
	auto& tool = d->toolBox->addTool(std::make_unique<BoardInteractionTool>());
	setToolBox(*d->toolBox);
	auto controller = std::make_unique<BoardInteractionController>(*this, tool);
	d->interaction = controller.get();
	addToolController(std::move(controller));
	QObject::connect(&tool, &Interaction::Tool::refreshViewsRequested, this,
		[this] { update(); });
}

BoardView::~BoardView() {
	if (d && d->editor) {
		d->editor->removeEventFilter(this);
		delete d->editor;
		d->editor = nullptr;
	}
	if (d && d->titleEditor) {
		d->titleEditor->removeEventFilter(this);
		delete d->titleEditor;
		d->titleEditor = nullptr;
	}
}

Interaction::PickRequest BoardView::pickRequest(const QPointF& position) const {
	const QPointF boardPoint = d->toBoard(position);
	Interaction::PickRequest request;
	request.ray.origin = QVector3D(static_cast<float>(boardPoint.x()),
		static_cast<float>(boardPoint.y()), 0.0f);
	request.ray.direction = QVector3D(0.0f, 0.0f, -1.0f);
	request.camera = nullptr;
	return request;
}

Interaction::PickResult BoardView::pick(const Interaction::Ray& ray) const {
	Q_UNUSED(ray);
	// Базовые и инструментальные хиты добавляет BoardInteractionController:
	// так ручки и элементы конкурируют по error в одном PickResult.
	return Interaction::PickResult::byDistance();
}

Board* BoardView::board() const {
	return &d->board;
}

BoardTheme BoardView::theme() const {
	return d->theme;
}

void BoardView::setTheme(const BoardTheme& theme) {
	d->theme = theme;
	d->board.setDefaultCardBackground(theme.cardBackground);
	update();
}

qreal BoardView::zoom() const {
	return d->scale;
}

void BoardView::setZoom(qreal zoom) {
	const qreal clamped = qBound(kMinZoom, zoom, kMaxZoom);
	if (qFuzzyCompare(clamped, d->scale)) {
		return;
	}
	const QPointF centerBoard = d->toBoard(rect().center());
	d->scale = clamped;
	d->origin = rect().center() - centerBoard * d->scale;
	emit zoomChanged(d->scale);
	update();
}

QPointF BoardView::viewOrigin() const {
	return d->origin;
}

void BoardView::setViewState(qreal zoom, const QPointF& origin) {
	d->stopGlide();
	d->scale = qBound(kMinZoom, zoom, kMaxZoom);
	d->origin = origin;
	emit zoomChanged(d->scale);
	update();
}

void BoardView::zoomIn() {
	d->zoomAt(kZoomStep, rect().center());
}

void BoardView::zoomOut() {
	d->zoomAt(1.0 / kZoomStep, rect().center());
}

void BoardView::resetView() {
	d->stopGlide();
	d->scale = 1.0;
	d->origin = QPointF();
	emit zoomChanged(d->scale);
	update();
}

QPointF BoardView::toBoard(const QPointF& screenPoint) const {
	return d->toBoard(screenPoint);
}

QPointF BoardView::toScreen(const QPointF& boardPoint) const {
	return d->toScreen(boardPoint);
}

QPointF BoardView::viewCenterInBoard() const {
	return d->toBoard(rect().center());
}

void BoardView::centerOn(const QPointF& boardPoint) {
	d->origin = rect().center() - boardPoint * d->scale;
	update();
}

bool BoardView::gridVisible() const {
	return d->board.gridVisible();
}

void BoardView::setGridVisible(bool visible) {
	d->board.setGridVisible(visible);
}

bool BoardView::undoEnabled() const {
	return d->board.undoEnabled();
}

void BoardView::setUndoEnabled(bool enabled) {
	d->board.setUndoEnabled(enabled);
}

bool BoardView::rubberBandActive() const {
	return d->interaction && d->interaction->rubberBandActive();
}

bool BoardView::isInteracting() const {
	return d->interaction && d->interaction->isInteracting();
}

void BoardView::beginEditing(BoardCard* card) {
	d->beginEditing(card);
}

void BoardView::commitEditing() {
	d->commitEditing();
}

void BoardView::cancelEditing() {
	d->cancelEditing();
}

bool BoardView::isEditing() const {
	return d->editor != nullptr;
}

void BoardView::paintEvent(QPaintEvent*) {
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	painter.fillRect(rect(), d->theme.background);

	if (d->board.gridVisible()) {
		d->paintGrid(painter);
	}

	painter.save();
	painter.translate(d->origin);
	painter.scale(d->scale, d->scale);
	d->paintConnections(painter);
	for (const auto& item : d->board.items()) {
		item->paint(painter, d->theme);
	}
	painter.restore();

	d->paintOverlay(painter);

	if (d->board.itemCount() == 0 && !d->editor) {
		painter.save();
		QFont font = painter.font();
		font.setPointSizeF(11.0);
		painter.setFont(font);
		painter.setPen(d->theme.mutedText);
		painter.drawText(rect().adjusted(24, 24, -24, -24),
			static_cast<int>(Qt::AlignCenter),
			QStringLiteral("Доска пуста\nПКМ — создать карточку или линию"));
		painter.restore();
	}
}

void BoardView::resizeEvent(QResizeEvent* event) {
	const QSize oldSize = event->oldSize();
	if (oldSize.isValid()) {
		d->origin += QPointF(
			(width() - oldSize.width()) / 2.0,
			(height() - oldSize.height()) / 2.0);
	}
	if (d->editor) {
		d->updateEditorGeometry();
	}
	if (d->titleEditor) {
		d->updateHeaderEditorGeometry();
	}
	QWidget::resizeEvent(event);
}

void BoardView::mousePressEvent(QMouseEvent* event) {
	setFocus(Qt::MouseFocusReason);

	if (event->button() == Qt::RightButton) {
		d->commitEditing();
		d->stopGlide();
		d->panning = true;
		d->panPressScreen = event->position();
		d->panMoved = false;
		d->panVelocity = QPointF();
		d->panClock.start();
		setCursor(Qt::ClosedHandCursor);
		event->accept();
		return;
	}

	if (event->button() != Qt::LeftButton) {
		QWidget::mousePressEvent(event);
		return;
	}
	if (d->panning) {
		event->ignore();
		return;
	}

	if (event->button() == Qt::LeftButton) {
		const QPointF boardPoint = d->toBoard(event->position());
		BoardItem* top = d->board.itemAt(boardPoint, 4.0 / d->scale);
		auto* header = dynamic_cast<BoardHeaderCard*>(top);
		if (header && !header->locked() && header->contentButtonAt(boardPoint)) {
			d->commitEditing();
			d->stopGlide();
			d->board.selectOnly(QList<BoardItem*>{ header });
			emit contentRequested(header);
			event->accept();
			return;
		}
	}

	d->stopGlide();
	Interaction::MouseEvent mouse;
	mouse.type = Interaction::MouseEvent::Type::Press;
	mouse.position = event->position();
	mouse.button = Qt::LeftButton;
	mouse.modifiers = event->modifiers();
	processEvent(mouse);
	event->accept();
}

void BoardView::mouseMoveEvent(QMouseEvent* event) {
	if (d->panning) {
		if (!(event->buttons() & Qt::RightButton)) {
			return;
		}
		const QPointF delta = event->position() - d->panPressScreen;
		if (delta.isNull()) {
			return;
		}
		d->origin += delta;
		d->panMoved = true;
		d->panPressScreen = event->position();
		const qint64 elapsedMs = d->panClock.restart();
		if (elapsedMs > 0) {
			const QPointF instant = delta / (static_cast<qreal>(elapsedMs) / 1000.0);
			d->panVelocity = d->panVelocity * 0.5 + instant * 0.5;
			const qreal speed = std::hypot(d->panVelocity.x(), d->panVelocity.y());
			if (speed > kGlideMaxSpeed) {
				d->panVelocity *= kGlideMaxSpeed / speed;
			}
		}
		update();
		return;
	}

	Interaction::MouseEvent mouse;
	mouse.type = Interaction::MouseEvent::Type::Move;
	mouse.position = event->position();
	mouse.modifiers = event->modifiers();
	processEvent(mouse);
}

void BoardView::mouseReleaseEvent(QMouseEvent* event) {
	if (event->button() == Qt::RightButton && d->panning) {
		d->panning = false;
		if (d->panMoved) {
			d->startGlide();
		}
		else {
			d->showContextMenu(event->position().toPoint());
		}
		d->panMoved = false;
		if (d->interaction) {
			d->interaction->refreshCursor(event->position());
		}
		event->accept();
		return;
	}

	if (event->button() != Qt::LeftButton) {
		QWidget::mouseReleaseEvent(event);
		return;
	}

	Interaction::MouseEvent mouse;
	mouse.type = Interaction::MouseEvent::Type::Release;
	mouse.position = event->position();
	mouse.button = Qt::LeftButton;
	mouse.modifiers = event->modifiers();
	processEvent(mouse);
	event->accept();
}

void BoardView::mouseDoubleClickEvent(QMouseEvent* event) {
	if (event->button() != Qt::LeftButton) {
		QWidget::mouseDoubleClickEvent(event);
		return;
	}

	const QPointF boardPoint = d->toBoard(event->position());
	auto* header = dynamic_cast<BoardHeaderCard*>(
		d->board.itemAt(boardPoint, 4.0 / d->scale));
	if (header && !header->locked()
		&& !(event->modifiers() & Qt::ControlModifier)
		&& !header->contentButtonAt(boardPoint)) {
		d->commitEditing();
		d->stopGlide();
		d->board.selectOnly(QList<BoardItem*>{ header });
		d->beginHeaderEditing(header);
		event->accept();
		return;
	}

	Interaction::MouseEvent mouse;
	mouse.type = Interaction::MouseEvent::Type::DoubleClick;
	mouse.position = event->position();
	mouse.button = Qt::LeftButton;
	mouse.modifiers = event->modifiers();
	processEvent(mouse);
	event->accept();
}

void BoardView::wheelEvent(QWheelEvent* event) {
	d->commitEditing();
	d->stopGlide();

	qreal delta = event->angleDelta().y();
	if (qFuzzyIsNull(delta)) {
		delta = event->pixelDelta().y() * 2.0;
	}
	if (qFuzzyIsNull(delta)) {
		event->ignore();
		return;
	}

	const qreal factor = std::pow(kZoomStep, delta / 120.0);
	d->zoomAt(factor, event->position());
	event->accept();
}

void BoardView::keyPressEvent(QKeyEvent* event) {
	if (event->matches(QKeySequence::Undo)) {
		d->commitEditing();
		d->board.undo();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::Redo)
		|| (event->key() == Qt::Key_Z
			&& event->modifiers().testFlag(Qt::ControlModifier)
			&& event->modifiers().testFlag(Qt::ShiftModifier))) {
		d->commitEditing();
		d->board.redo();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::Copy)) {
		d->board.copySelection();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::Cut)) {
		d->commitEditing();
		d->board.cutSelection();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::Paste)) {
		d->commitEditing();
		d->board.paste();
		event->accept();
		return;
	}
	if (event->matches(QKeySequence::SelectAll)) {
		d->board.selectAll();
		event->accept();
		return;
	}

	if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
		d->commitEditing();
		d->board.removeSelected();
		event->accept();
		return;
	}

	if (event->key() == Qt::Key_Escape) {
		if (!cancel()) {
			d->board.clearSelection();
		}
		event->accept();
		return;
	}

	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
		|| event->key() == Qt::Key_F2) {
		const QList<BoardItem*> selected = d->board.selectedItems();
		if (selected.size() == 1) {
			if (auto* card = dynamic_cast<BoardCard*>(selected.first())) {
				d->beginEditing(card);
				event->accept();
				return;
			}
		}
	}

	if (event->key() == Qt::Key_L
		&& event->modifiers().testFlag(Qt::ControlModifier)) {
		const QList<BoardItem*> selected = d->board.selectedItems();
		if (!selected.isEmpty()) {
			d->board.beginBatch();
			for (auto* item : selected) {
				d->board.toggleLocked(item);
			}
			d->board.endBatch();
		}
		event->accept();
		return;
	}

	if (event->key() == Qt::Key_0
		&& event->modifiers().testFlag(Qt::ControlModifier)) {
		resetView();
		event->accept();
		return;
	}

	QWidget::keyPressEvent(event);
}

void BoardView::contextMenuEvent(QContextMenuEvent* event) {
	if (d->panMoved) {
		d->panMoved = false;
		event->ignore();
		return;
	}
	if (d->panning) {
		event->ignore();
		return;
	}
	d->showContextMenu(event->pos());
	event->accept();
}

bool BoardView::eventFilter(QObject* watched, QEvent* event) {
	if (d->titleEditor && watched == d->titleEditor) {
		if (event->type() == QEvent::FocusOut) {
			d->commitHeaderEditing();
			return false;
		}
		if (event->type() == QEvent::KeyPress) {
			auto* keyEvent = static_cast<QKeyEvent*>(event);
			if (keyEvent->key() == Qt::Key_Escape) {
				d->cancelHeaderEditing();
				return true;
			}
			if (keyEvent->key() == Qt::Key_Return
				|| keyEvent->key() == Qt::Key_Enter) {
				d->commitHeaderEditing();
				return true;
			}
		}
	}
	if (d->editor && watched == d->editor) {
		if (event->type() == QEvent::FocusOut) {
			d->commitEditing();
			return false;
		}
		if (event->type() == QEvent::KeyPress) {
			auto* keyEvent = static_cast<QKeyEvent*>(event);
			if (keyEvent->key() == Qt::Key_Escape) {
				d->cancelEditing();
				return true;
			}
			if ((keyEvent->key() == Qt::Key_Return
					|| keyEvent->key() == Qt::Key_Enter)
				&& keyEvent->modifiers().testFlag(Qt::ControlModifier)) {
				d->commitEditing();
				return true;
			}
		}
	}
	return QWidget::eventFilter(watched, event);
}
