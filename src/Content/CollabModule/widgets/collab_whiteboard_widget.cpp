#include "Content/CollabModule/widgets/collab_whiteboard_widget.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/view/board_view.h"

#include <QVBoxLayout>

CollabWhiteboardWidget::CollabWhiteboardWidget(CollabService* service,
	QWidget* parent)
	: QWidget(parent)
	, _service(service)
	, _boardView(new BoardView(this)) {
	setMinimumSize(320, 240);
	setFocusProxy(_boardView);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(_boardView);

	if (_service) {
		connect(_service, &CollabService::boardChanged, this,
			&CollabWhiteboardWidget::refresh);
	}
}

CollabService* CollabWhiteboardWidget::service() const {
	return _service;
}

BoardView* CollabWhiteboardWidget::boardView() const {
	return _boardView;
}

Board* CollabWhiteboardWidget::board() const {
	return _boardView ? _boardView->board() : nullptr;
}

void CollabWhiteboardWidget::refresh() {
	if (_boardView) {
		_boardView->update();
	}
}
