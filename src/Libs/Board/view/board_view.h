#pragma once
#include "Libs/Board/board_theme.h"
#include "Libs/Interaction/views/view_connector.h"

#include <QWidget>

#include <functional>
#include <memory>

class Board;
class BoardCard;
class BoardHeaderCard;
class BoardInteractionController;
class BoardItem;

/// Вид доски: холст с псевдобесконечной прокруткой, зумом и интерактивным
/// редактированием. Моделью владеет вид; наружу отдаются Board и BoardView.
///
/// События объектов (выделение, перемещение, масштабирование, соединения,
/// рамка) идут через Libs/Interaction: BoardView — это ViewConnector, а
/// BoardInteractionController — ToolController. Панорама, зум, контекстное
/// меню и редактирование текста остаются на уровне вида.
class BoardView final : public QWidget, public Interaction::ViewConnector {
	Q_OBJECT

public:
	explicit BoardView(QWidget* parent = nullptr);
	~BoardView() override;

	Board* board() const;
	BoardTheme theme() const;
	void setTheme(const BoardTheme& theme);

	qreal zoom() const;
	void setZoom(qreal zoom);
	/// Смещение начала координат доски в экранных координатах.
	QPointF viewOrigin() const;
	/// Восстановить зум и смещение без перецентрирования (для файла доски).
	void setViewState(qreal zoom, const QPointF& origin);
	void zoomIn();
	void zoomOut();
	void resetView();
	QPointF toBoard(const QPointF& screenPoint) const;
	QPointF toScreen(const QPointF& boardPoint) const;
	QPointF viewCenterInBoard() const;
	void centerOn(const QPointF& boardPoint);

	bool gridVisible() const;
	void setGridVisible(bool visible);
	bool undoEnabled() const;
	void setUndoEnabled(bool enabled);

	/// Активно ли сейчас выделение рамкой.
	bool rubberBandActive() const;
	/// Идёт перетаскивание/масштабирование/создание связи.
	bool isInteracting() const;

	/// Режим только для чтения: панорама, зум и простое выделение разрешены,
	/// изменение модели через инструменты, меню и горячие клавиши запрещено.
	void setReadOnly(bool readOnly);
	bool isReadOnly() const;
	/// Предикат права на действие ("move", "resize", "title", "content",
	/// "delete", "order", "connection", "create") для itemId (пусто для общих).
	void setItemEditPredicate(
		std::function<bool(const QString& action, const QString& itemId)> predicate);

	/// Начать редактирование текста простой карточки.
	void beginEditing(BoardCard* card);
	void commitEditing();
	void cancelEditing();
	bool isEditing() const;

signals:
	void zoomChanged(qreal zoom);
	/// Нажата кнопка «контент» на карточке-заголовке.
	void contentRequested(BoardHeaderCard* card);

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void contextMenuEvent(QContextMenuEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	Interaction::PickRequest pickRequest(const QPointF& position) const override;
	Interaction::PickResult pick(const Interaction::Ray& ray) const override;

	friend class BoardInteractionController;

	struct Private;
	std::unique_ptr<Private> d;
};
