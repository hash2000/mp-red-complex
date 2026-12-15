#include "Content/CollabModule/documents/collab_service_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_service_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabServiceDocument::Private {
	CollabHostService* host = nullptr;
	QString serviceId;
	CollabServiceWidget* widget = nullptr;
};

CollabServiceDocument::CollabServiceDocument(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	d->widget = new CollabServiceWidget(host, serviceId, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &CollabServiceWidget::statusMessage, this,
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
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			[this] { publishVariables(); });
	}
}

CollabServiceDocument::~CollabServiceDocument() = default;

CollabServiceWidget* CollabServiceDocument::widget() const {
	return d->widget;
}

void CollabServiceDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	publishVariables();
}

void CollabServiceDocument::onContextAttached() {
	publishVariables();
}

void CollabServiceDocument::publishVariables() {
	const auto documentContext = context();
	if (!documentContext || !d->host) {
		return;
	}
	const auto service = d->host->service(d->serviceId);
	if (!service) {
		return;
	}
	documentContext->setVariable(QStringLiteral("service.id"), service->id);
	documentContext->setVariable(QStringLiteral("service.name"), service->name);
	documentContext->setVariable(QStringLiteral("service.enabled"), service->enabled);
	documentContext->setVariable(QStringLiteral("service.portMode"),
		servicePortModeName(service->portMode));
	documentContext->setVariable(QStringLiteral("service.port"),
		static_cast<int>(service->port));
	documentContext->setVariable(QStringLiteral("service.accessRevision"),
		static_cast<qint64>(service->policyRevision));
	documentContext->setVariable(QStringLiteral("service.state"),
		service->enabled ? QStringLiteral("running") : QStringLiteral("stopped"));
	documentContext->setVariable(QStringLiteral("location"), service->name);
}
