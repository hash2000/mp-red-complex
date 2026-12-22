#pragma once
#include "Libs/Board/board_theme.h"

#include <QPointF>
#include <QRectF>
#include <QSizeF>

class Board;
class BoardCard;
class BoardItem;
class QPainter;

/// Подсказки взаимодействия, которые рисуются поверх содержимого доски:
/// предпросмотр соединения и рамка выделения. Заполняет контроллер
/// взаимодействия, поэтому рендерер не знает о текущем жесте.
struct BoardOverlayHints {
	bool connectionPreviewActive = false;
	const BoardCard* connectionSource = nullptr;
	QPointF connectionStartScreen;
	QPointF connectionEndScreen;
	bool connectionTargetFound = false;
	bool rubberBandActive = false;
	QRectF rubberBandScreenRect;
};

/// Отрисовка доски: сетка, связи и слой выделения.
///
/// Рендерер не владеет состоянием доски: всё, что нужно кадру, приходит в
/// контексте, поэтому объект создаётся на время отрисовки и не переживает её.
/// Слой элементов рисуется отдельно, потому что элементы рисуют себя сами.
class BoardRenderer {
public:
	struct Context {
		const Board& board;
		const BoardTheme& theme;
		QPointF origin;
		qreal scale = 1.0;
		QSizeF viewport;
	};

	explicit BoardRenderer(const Context& context);

	QPointF toBoard(const QPointF& screenPoint) const;
	QPointF toScreen(const QPointF& boardPoint) const;
	QRectF mapRect(const QRectF& boardRect) const;

	void paintGrid(QPainter& painter) const;
	void paintConnections(QPainter& painter) const;
	void paintOverlay(QPainter& painter, const BoardOverlayHints& hints) const;

private:
	/// Глиф локальной блокировки: пользователь закрыл элемент сам, и без знака
	/// это не отличается от просто невыделяемого объекта.
	void paintLockGlyph(QPainter& painter, const BoardItem& item) const;

	Context _context;
};
