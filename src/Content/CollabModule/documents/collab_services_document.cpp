#include "Content/CollabModule/documents/collab_services_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_services_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>
#include <QUuid>

struct CollabServicesDocument::Private {
	CollabHostService* host = nullptr;
	CollabServicesWidget* widget = nullptr;
};

CollabServicesDocument::CollabServicesDocument(CollabHostService* host, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->widget = new CollabServicesWidget(host, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &CollabServicesWidget::statusMessage, this,
		[this](const QString& message, bool error) {
			const auto documentContext = context();
			auto* controller = documentContext
				? documentContext->commandController() : nullptr;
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
	connect(d->widget, &CollabServicesWidget::openServiceRequested, this,
		&CollabServicesDocument::openService);
	connect(d->widget, &CollabServicesWidget::openLobbyRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-lobby"));
		}
	});
	connect(d->widget, &CollabServicesWidget::openGuestRoomRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-network"));
		}
	});

	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			[this] { publishVariables(); });
		connect(host, &CollabHostService::joinedServicesChanged, this,
			[this] { publishVariables(); });
	}
}

CollabServicesDocument::~CollabServicesDocument() = default;

CollabServicesWidget* CollabServicesDocument::widget() const {
	return d->widget;
}

void CollabServicesDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	publishVariables();
}

void CollabServicesDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("Сервисы"));
	publishVariables();
}

void CollabServicesDocument::publishVariables() {
	const auto documentContext = context();
	if (!documentContext || !d->host) {
		return;
	}
	int running = 0;
	for (const auto& descriptor : d->host->services()) {
		if (descriptor.enabled) {
			running++;
		}
	}
	documentContext->setVariable(QStringLiteral("services.count"),
		d->host->services().size());
	documentContext->setVariable(QStringLiteral("services.running"), running);
	documentContext->setVariable(QStringLiteral("services.joined"),
		d->host->joinedServices().size());
}

void CollabServicesDocument::openService(const QString& serviceId) {
	const auto documentContext = context();
	auto* controller = documentContext
		? documentContext->commandController() : nullptr;
	if (!controller) {
		return;
	}
	controller->execute(QStringLiteral(
		"documents action=create, target=collab-service, id=%1").arg(serviceId));
}
