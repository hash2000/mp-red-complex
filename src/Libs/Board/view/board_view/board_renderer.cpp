#include "Libs/Board/view/board_view/board_renderer.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/model/board_connection_path.h"

#include <QPainter>

#include <cmath>

namespace {

constexpr qreal kHandleRadius = 5.0;
constexpr qreal kLineEndHandleRadius = 8.0;
constexpr qreal kLineCenterHandleRadius = 6.0;
/// Глиф блокировки рисуется поверх элемента и не меняет его размеры:
/// он только сообщает, что элемент закрыт самим пользователем.
constexpr qreal kLockGlyphPadding = 3.0;
constexpr qreal kLockGlyphPointSize = 10.0;

/// Шрифт глифа блокировки: не масштабируется вместе с доской, поэтому при
/// мелком масштабе остаётся читаемым.
QFont lockGlyphFont() {
	QFont font;
	font.setPointSizeF(kLockGlyphPointSize);
	return font;
}

} // namespace

BoardRenderer::BoardRenderer(const Context& context)
: _context(context) {
}

QPointF BoardRenderer::toBoard(const QPointF& screenPoint) const {
	return (screenPoint - _context.origin) / _context.scale;
}

QPointF BoardRenderer::toScreen(const QPointF& boardPoint) const {
	return boardPoint * _context.scale + _context.origin;
}

QRectF BoardRenderer::mapRect(const QRectF& boardRect) const {
	return QRectF(toScreen(boardRect.topLeft()), toScreen(boardRect.bottomRight()))
		.normalized();
}

void BoardRenderer::paintGrid(QPainter& painter) const {
	const QRectF visible = QRectF(toBoard(QPointF(0.0, 0.0)),
		toBoard(QPointF(_context.viewport.width(), _context.viewport.height())))
		.normalized();
	qreal step = _context.board.gridSize();
	while (step * _context.scale < 8.0) {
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
		painter.setPen(QPen(boardX == 0.0 ? _context.theme.gridStrong
			: _context.theme.grid, 0.0));
		painter.drawLine(QPointF(screenX, 0.0),
			QPointF(screenX, _context.viewport.height()));
	}
	for (int row = firstRow; row <= lastRow; row++) {
		const qreal boardY = row * step;
		const qreal screenY = toScreen(QPointF(0.0, boardY)).y();
		painter.setPen(QPen(boardY == 0.0 ? _context.theme.gridStrong
			: _context.theme.grid, 0.0));
		painter.drawLine(QPointF(0.0, screenY),
			QPointF(_context.viewport.width(), screenY));
	}
	painter.restore();
}

void BoardRenderer::paintConnections(QPainter& painter) const {
	const QString selectedId = _context.board.selectedConnectionId();
	for (const auto& connection : _context.board.connections()) {
		const BoardCard* from = _context.board.cardById(connection.fromCardId);
		const BoardCard* to = _context.board.cardById(connection.toCardId);
		if (!from || !to) {
			continue;
		}

		const bool selected = !selectedId.isEmpty()
			&& connection.id == selectedId;
		QPen pen(selected ? _context.theme.selection
			: _context.theme.connection);
		pen.setWidthF(selected ? 3.0 : 1.5);
		pen.setCapStyle(Qt::RoundCap);
		pen.setJoinStyle(Qt::RoundJoin);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		painter.drawPath(boardConnectionPath(connection,
			from->rect(), to->rect()));
	}
}

void BoardRenderer::paintLockGlyph(QPainter& painter, const BoardItem& item) const {
	const QFont font = lockGlyphFont();
	const QFontMetricsF metrics(font);
	const QString glyph = QStringLiteral("🔑");
	const qreal glyphWidth = metrics.horizontalAdvance(glyph);
	const qreal glyphHeight = metrics.height();
	const qreal width = glyphWidth + 2.0 * kLockGlyphPadding;

	QPointF anchor = toScreen(item.visualBounds().topRight());
	if (const auto* line = dynamic_cast<const BoardLine*>(&item)) {
		// У линии видимые границы — весь bounding box, и его угол может
		// оказаться далеко от самой линии. Глиф ставится у конечной точки.
		anchor = toScreen(line->end());
	}
	anchor += QPointF(-kLockGlyphPadding, kLockGlyphPadding);

	const QRectF box(anchor.x() - width, anchor.y(), width, glyphHeight);
	if (box.width() < 4.0 || box.height() < 4.0) {
		return;
	}

	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setPen(QPen(_context.theme.itemBorder, 1.0));
	painter.setBrush(_context.theme.lockGlyphBackground);
	painter.drawRoundedRect(box, 4.0, 4.0);
	painter.setFont(font);
	painter.setPen(_context.theme.lockGlyph);
	painter.drawText(box, Qt::AlignCenter, glyph);
	painter.restore();
}

void BoardRenderer::paintOverlay(QPainter& painter,
	const BoardOverlayHints& hints) const {
	// Элемент, захваченный другим участником, нельзя ни выделить, ни сдвинуть,
	// поэтому без рамки он выглядит просто сломанным. Серую рамку рисуем до
	// выделения, чтобы синяя обводка перекрывала её, а не наоборот. Линии
	// пропускаем: они не карточки, их выделение рисуется точками, а не рамкой.
	for (const auto& item : _context.board.items()) {
		if (!item || !item->remoteLocked()
			|| item->kind() == BoardItem::Kind::Line) {
			continue;
		}
		painter.setPen(QPen(_context.theme.remoteLock, 1.5, Qt::DashLine));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(mapRect(item->visualBounds()));
	}

	for (const auto& item : _context.board.items()) {
		if (!item || !item->locallyLocked()) {
			continue;
		}
		paintLockGlyph(painter, *item);
	}

	for (BoardItem* item : _context.board.selectedItems()) {
		if (auto* card = dynamic_cast<BoardCard*>(item)) {
			const QRectF screenRect = mapRect(card->rect());
			painter.setPen(QPen(_context.theme.selection, 1.5));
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
				painter.setPen(QPen(_context.theme.handleBorder, 1.5));
				painter.setBrush(_context.theme.selection);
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
				painter.setPen(QPen(_context.theme.selection, 1.5));
				painter.setBrush(_context.theme.handleFill);
				painter.drawEllipse(point, kHandleRadius, kHandleRadius);
			}
		}
		else if (auto* line = dynamic_cast<BoardLine*>(item)) {
			const QPointF start = toScreen(line->start());
			const QPointF end = toScreen(line->end());

			// Места действий линии: концы двигают точки A/B, центр — всю линию.
			// Саму линию не перекрываем выделением, иначе тонкая линия и её
			// настройки теряются под цветом выделения.
			painter.setPen(QPen(_context.theme.selection, 1.5));
			painter.setBrush(_context.theme.handleFill);
			painter.drawEllipse(start, kLineEndHandleRadius,
				kLineEndHandleRadius);
			painter.drawEllipse(end, kLineEndHandleRadius,
				kLineEndHandleRadius);
			painter.setPen(QPen(_context.theme.handleBorder, 1.5));
			painter.setBrush(_context.theme.selection);
			painter.drawEllipse((start + end) / 2.0,
				kLineCenterHandleRadius, kLineCenterHandleRadius);
		}
		else {
			// Новый тип элемента без собственной обводки получает рамку по
			// видимым границам — базовое поведение расширяемой библиотеки.
			const QRectF bounds = mapRect(item->visualBounds());
			painter.setPen(QPen(_context.theme.selection, 1.5, Qt::DashLine));
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(bounds);
		}
	}

	if (const BoardConnection* selected = _context.board.selectedConnection()) {
		const QPointF start = toScreen(_context.board.connectionStart(*selected));
		const QPointF end = toScreen(_context.board.connectionEnd(*selected));
		painter.setPen(QPen(_context.theme.selection, 2.0));
		painter.setBrush(_context.theme.handleFill);
		painter.drawEllipse(start, kHandleRadius, kHandleRadius);
		painter.drawEllipse(end, kHandleRadius, kHandleRadius);
	}

	if (hints.connectionPreviewActive) {
		if (const auto* source = hints.connectionSource) {
			static constexpr BoardCardHandle handles[] = {
				BoardCardHandle::TopConnection,
				BoardCardHandle::RightConnection,
				BoardCardHandle::BottomConnection,
				BoardCardHandle::LeftConnection,
			};
			painter.setPen(QPen(_context.theme.connectionPreview, 1.2));
			painter.setBrush(_context.theme.background);
			for (const auto& item : _context.board.items()) {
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

		const QPointF start = hints.connectionStartScreen;
		const QPointF end = hints.connectionEndScreen;

		QPen pen(_context.theme.connectionPreview);
		pen.setWidthF(1.5);
		pen.setStyle(Qt::DashLine);
		pen.setCapStyle(Qt::RoundCap);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		painter.drawLine(start, end);

		if (hints.connectionTargetFound) {
			painter.setPen(QPen(_context.theme.selection, 2.0));
			painter.setBrush(Qt::NoBrush);
			painter.drawEllipse(end, 9.0, 9.0);
		}
	}

	if (hints.rubberBandActive) {
		const QRectF band = hints.rubberBandScreenRect;
		painter.setPen(QPen(_context.theme.selection, 1.0, Qt::DashLine));
		painter.setBrush(_context.theme.rubberBandFill);
		painter.drawRect(band);
	}
}
