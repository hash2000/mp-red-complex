#include "Content/CollabModule/documents/collab_guest_room_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_guest_room_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabGuestRoomDocument::Private {
	CollabHostService* host = nullptr;
	QString serviceId;
	CollabGuestRoomWidget* widget = nullptr;
};

CollabGuestRoomDocument::CollabGuestRoomDocument(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	d->widget = new CollabGuestRoomWidget(host, serviceId, this);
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
		const auto service = d->host ? d->host->service(d->serviceId) : std::nullopt;
		documentContext->setVariable(QStringLiteral("location"),
			service ? service->name + QStringLiteral(" · гости")
				: QStringLiteral("Гостевая комната"));
	}
}
