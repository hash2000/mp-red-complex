#include "Content/CollabModule/widgets/collab_whiteboard_widget.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Collab/whiteboard_replica.h"

#include <QMouseEvent>
#include <QPainter>

CollabWhiteboardWidget::CollabWhiteboardWidget(CollabService* service, QWidget* parent)
	: QWidget(parent)
	, collabService(service) {
	setMinimumSize(320, 240);
	setMouseTracking(false);
	setAttribute(Qt::WA_OpaquePaintEvent);

	if (collabService) {
		connect(collabService, &CollabService::boardChanged, this,
			&CollabWhiteboardWidget::refresh);
	}
}

CollabService* CollabWhiteboardWidget::service() const {
	return collabService;
}

void CollabWhiteboardWidget::refresh() {
	update();
}

void CollabWhiteboardWidget::paintEvent(QPaintEvent*) {
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.fillRect(rect(), QColor(QStringLiteral("#1b1f24")));

	painter.setPen(QPen(QColor(QStringLiteral("#2c313a")), 1));
	constexpr int grid = 32;
	for (int x = 0; x < width(); x += grid) {
		painter.drawLine(x, 0, x, height());
	}
	for (int y = 0; y < height(); y += grid) {
		painter.drawLine(0, y, width(), y);
	}

	if (collabService && collabService->board()) {
		for (const auto& shape : collabService->board()->shapes()) {
			if (shape.points.isEmpty()) {
				continue;
			}
			QColor color(shape.color);
			if (!color.isValid()) {
				color = QColor(QStringLiteral("#61afef"));
			}
			painter.setPen(QPen(color, qMax(0.5, shape.width), Qt::SolidLine,
				Qt::RoundCap, Qt::RoundJoin));
			if (shape.points.size() == 1) {
				painter.drawPoint(shape.points.first());
				continue;
			}
			painter.drawPolyline(shape.points.constData(), shape.points.size());
		}
	}

	if (!stroke.isEmpty()) {
		painter.setPen(QPen(QColor(strokeColor), strokeWidth, Qt::SolidLine,
			Qt::RoundCap, Qt::RoundJoin));
		if (stroke.size() == 1) {
			painter.drawPoint(stroke.first());
		}
		else {
			painter.drawPolyline(stroke.constData(), stroke.size());
		}
	}
}

void CollabWhiteboardWidget::mousePressEvent(QMouseEvent* event) {
	if (event->button() != Qt::LeftButton) {
		return;
	}
	stroke.clear();
	stroke.append(event->position());
	update();
}

void CollabWhiteboardWidget::mouseMoveEvent(QMouseEvent* event) {
	if (!(event->buttons() & Qt::LeftButton)) {
		return;
	}
	stroke.append(event->position());
	update();
}

void CollabWhiteboardWidget::mouseReleaseEvent(QMouseEvent* event) {
	if (event->button() != Qt::LeftButton || stroke.isEmpty()) {
		return;
	}
	stroke.append(event->position());
	if (collabService && stroke.size() > 1) {
		collabService->addStroke(stroke, strokeColor, strokeWidth);
	}
	stroke.clear();
	update();
}
