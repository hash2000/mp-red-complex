#include "Content/CollabModule/widgets/collab_whiteboard_widget.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/view/board_view.h"

#include <QVBoxLayout>

struct CollabWhiteboardWidget::Private {
	CollabService* service = nullptr;
	BoardView* boardView = nullptr;
};

CollabWhiteboardWidget::CollabWhiteboardWidget(CollabService* service,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;
	d->boardView = new BoardView(this);
	setMinimumSize(320, 240);
	setFocusProxy(d->boardView);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(d->boardView);

	if (d->service) {
		connect(d->service, &CollabService::boardChanged, this,
			&CollabWhiteboardWidget::refresh);
	}
}

CollabService* CollabWhiteboardWidget::service() const {
	return d->service;
}

CollabWhiteboardWidget::~CollabWhiteboardWidget() = default;

BoardView* CollabWhiteboardWidget::boardView() const {
	return d->boardView;
}

Board* CollabWhiteboardWidget::board() const {
	return d->boardView ? d->boardView->board() : nullptr;
}

void CollabWhiteboardWidget::refresh() {
	if (d->boardView) {
		d->boardView->update();
	}
}
