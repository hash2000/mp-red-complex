#pragma once
#include <QWidget>

class Board;
class BoardView;
class CollabService;

/// Доска документа collab-whiteboard: оффлайн-холст библиотеки Board.
///
/// Сетевые штрихи WhiteboardReplica больше не рисуются: виджет переведён на
/// карточки, линии и их связи. Синхронизация элементов доски появится отдельным
/// шагом; сервис сохранён для статуса сессии.
class CollabWhiteboardWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabWhiteboardWidget(CollabService* service, QWidget* parent = nullptr);

	CollabService* service() const;
	BoardView* boardView() const;
	Board* board() const;

public slots:
	void refresh();

private:
	CollabService* _service = nullptr;
	BoardView* _boardView = nullptr;
};
