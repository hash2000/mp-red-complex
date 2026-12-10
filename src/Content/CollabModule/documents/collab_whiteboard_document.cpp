#include "Content/CollabModule/documents/collab_whiteboard_document.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Content/CollabModule/widgets/collab_whiteboard_widget.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

struct CollabWhiteboardDocument::Private {
	CollabWhiteboardWidget* widget = nullptr;
	QLabel* status = nullptr;
};

CollabWhiteboardDocument::CollabWhiteboardDocument(CollabService* service,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->widget = new CollabWhiteboardWidget(service, this);
	d->status = new QLabel(QStringLiteral("Ожидание пиров"), this);
	d->status->setContentsMargins(8, 4, 8, 4);

	auto* clear = new QPushButton(QStringLiteral("Очистить"), this);
	QObject::connect(clear, &QPushButton::clicked, this, [service] {
		if (service) {
			service->clearBoard();
		}
	});

	auto* toolbar = new QHBoxLayout;
	toolbar->setContentsMargins(8, 4, 8, 4);
	toolbar->addWidget(d->status);
	toolbar->addStretch();
	toolbar->addWidget(clear);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(toolbar);
	layout->addWidget(d->widget);

	QObject::connect(service, &CollabService::statusChanged, this, [this, service] {
		const int peers = service ? service->peers().size() : 0;
		d->status->setText(peers > 0
			? QStringLiteral("Пиров: %1").arg(peers)
			: QStringLiteral("Ожидание пиров"));
	});
}

CollabWhiteboardDocument::~CollabWhiteboardDocument() = default;

CollabWhiteboardWidget* CollabWhiteboardDocument::widget() const {
	return d->widget;
}

void CollabWhiteboardDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabWhiteboardDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("collab:whiteboard"));
}
