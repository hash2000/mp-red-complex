#include "Content/CollabModule/documents/collab_audit_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_audit_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"

#include <QVBoxLayout>

struct CollabAuditDocument::Private {
	CollabHostService* host = nullptr;
	QString serviceId;
	CollabAuditWidget* widget = nullptr;
};

CollabAuditDocument::CollabAuditDocument(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	d->widget = new CollabAuditWidget(host, serviceId, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
}

CollabAuditDocument::~CollabAuditDocument() = default;

void CollabAuditDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabAuditDocument::onContextAttached() {
	if (auto documentContext = context()) {
		const auto service = d->host ? d->host->service(d->serviceId) : std::nullopt;
		documentContext->setVariable(QStringLiteral("location"),
			d->serviceId.isEmpty()
				? QStringLiteral("Аудит сервера")
				: QStringLiteral("Аудит · %1").arg(
					service ? service->name : QStringLiteral("сервис")));
	}
}
