#include "Content/CollabModule/documents/collab_guest_room_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_guest_room_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabGuestRoomDocument::Private {
	CollabHostService* host = nullptr;
	CollabGuestRoomWidget* widget = nullptr;
};

CollabGuestRoomDocument::CollabGuestRoomDocument(CollabHostService* host,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->widget = new CollabGuestRoomWidget(host, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &CollabGuestRoomWidget::statusMessage, this,
		[this](const QString& message, bool error) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (!controller) {
				return;
			}
			if (error) {
				controller->printError(message);
			}
			else {
				controller->printSuccess(message);
			}
		});
}

CollabGuestRoomDocument::~CollabGuestRoomDocument() = default;

void CollabGuestRoomDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabGuestRoomDocument::onContextAttached() {
	if (auto documentContext = context()) {
		documentContext->setVariable(QStringLiteral("location"),
			QStringLiteral("Гостевая комната"));
	}
}
