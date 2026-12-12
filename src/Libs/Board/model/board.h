#pragma once
#include "Libs/Board/board_options.h"
#include "Libs/Board/model/board_connection.h"

#include <QList>
#include <QColor>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QJsonObject>

#include <memory>
#include <optional>
#include <vector>

class BoardCard;
class BoardHeaderCard;
class BoardItem;
class BoardLine;
class BoardTextCard;

/// Модель доски: элементы в z-порядке, выделение, связи, буфер обмена,
/// undo/redo и опции.
///
/// Изменения элементов проходят через их свойства; модель назначает элементам
/// колбэки и потому узнаёт о правке из панели свойств. Групповые операции
/// (перетаскивание, форматирование нескольких карточек) оборачиваются в
/// beginBatch()/endBatch(), чтобы получить один шаг undo.
class Board : public QObject {
	Q_OBJECT

public:
	explicit Board(QObject* parent = nullptr);
	~Board() override;

	BoardTextCard* addTextCard(const QRectF& rect, const QString& text = {});
	BoardHeaderCard* addHeaderCard(const QRectF& rect, const QString& title = {});
	BoardLine* addLine(const QPointF& start, const QPointF& end);
	bool removeItem(BoardItem* item);
	bool removeItems(const QList<BoardItem*>& items);
	bool removeSelected();
	void clear();

	const std::vector<std::unique_ptr<BoardItem>>& items() const;
	int itemCount() const;
	BoardItem* itemById(const QString& id) const;
	BoardCard* cardById(const QString& id) const;
	/// Верхний элемент под точкой, включая заблокированные.
	BoardItem* itemAt(const QPointF& point, qreal tolerance = 0.0) const;
	/// Верхний элемент, который можно выделить (без заблокированных).
	BoardItem* selectableItemAt(const QPointF& point, qreal tolerance = 0.0) const;
	/// Элементы, целиком попавшие в прямоугольник (рамка выделения).
	QList<BoardItem*> itemsInRect(const QRectF& rect) const;
	QRectF contentBounds() const;

	void selectItem(BoardItem* item, bool additive = false);
	void deselectItem(BoardItem* item);
	void toggleSelected(BoardItem* item);
	void selectOnly(const QList<BoardItem*>& items);
	void selectAll();
	void clearSelection();
	bool isSelected(const BoardItem* item) const;
	QList<BoardItem*> selectedItems() const;
	int selectedCount() const;
	void moveSelection(const QPointF& delta);

	/// Связи выделяются по одной и только явным кликом. Групповое выделение
	/// карточек связей не касается.
	QString selectedConnectionId() const;
	const BoardConnection* selectedConnection() const;
	void selectConnection(const QString& connectionId);
	void clearConnectionSelection();

	void bringToFront(BoardItem* item);
	void sendToBack(BoardItem* item);
	void bringForward(BoardItem* item);
	void sendBackward(BoardItem* item);

	void setLocked(BoardItem* item, bool locked);
	void toggleLocked(BoardItem* item);

	/// Создать соединительную линию. Возвращает id или пустую строку, если
	/// карточки недоступны/совпадают или ручки не являются точками соединения.
	QString connectCards(BoardCard* from, BoardCardHandle fromHandle,
		BoardCard* to, BoardCardHandle toHandle,
		std::optional<BoardConnectionRouting> routing = std::nullopt);
	bool removeConnection(const QString& connectionId);
	const QList<BoardConnection>& connections() const;
	/// Связь под точкой с допуском; nullptr, если связи нет.
	const BoardConnection* connectionAt(const QPointF& point,
		qreal tolerance = 0.0) const;
	void setConnectionRouting(const QString& connectionId,
		BoardConnectionRouting routing);
	BoardConnectionRouting defaultConnectionRouting() const;
	void setDefaultConnectionRouting(BoardConnectionRouting routing);
	QPointF connectionStart(const BoardConnection& connection) const;
	QPointF connectionEnd(const BoardConnection& connection) const;

	/// Фон новых карточек. Тема доски выставляет его из board.yaml, поэтому
	/// все карточки одинаково вписываются в тёмный холст.
	QColor defaultCardBackground() const;
	void setDefaultCardBackground(const QColor& color);

	void copySelection();
	void cutSelection();
	bool paste();
	bool canPaste() const;

	/// Сериализация содержимого доски (элементы, связи, опции) в JSON.
	/// Выделение, история undo и буфер обмена не сохраняются.
	QJsonObject toJson() const;
	/// Заменить содержимое доски из JSON. При ошибке доска не меняется.
	bool fromJson(const QJsonObject& json, QString* error = nullptr);
	/// Монотонная ревизия содержимого: увеличивается только при изменении
	/// элементов/связей/опций (не при выделении). Нужна документу, чтобы
	/// отличать правку от простого клика.
	quint64 revision() const;

	bool canUndo() const;
	bool canRedo() const;
	void undo();
	void redo();
	void clearUndoStack();

	/// Группировка правок в один шаг undo.
	void beginBatch();
	void endBatch();
	/// Отменить незавершённую группу и вернуть состояние её начала.
	void abortBatch();

	const BoardOptions& options() const;
	void setOptions(const BoardOptions& options);
	bool gridVisible() const;
	void setGridVisible(bool visible);
	bool undoEnabled() const;
	void setUndoEnabled(bool enabled);
	qreal gridSize() const;
	void setGridSize(qreal size);

signals:
	void changed();
	void selectionChanged();
	void optionsChanged();

private:
	struct Private;
	std::unique_ptr<Private> d;
};
