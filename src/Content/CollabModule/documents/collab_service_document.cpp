#include "Content/CollabModule/documents/collab_service_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_service_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>
#include <QTimer>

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
	connect(d->widget, &CollabServiceWidget::openGuestRoomRequested, this,
		[this](const QString&) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (!controller) {
				return;
			}
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-network"));
		});
	connect(d->widget, &CollabServiceWidget::openAuditRequested, this,
		[this](const QString& serviceId) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (!controller) {
				return;
			}
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-audit, id=%1-audit,"
				" collab.service=%1").arg(serviceId));
		});
	connect(d->widget, &CollabServiceWidget::openInvitesRequested, this,
		[this](const QString& serviceId) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (controller) {
				controller->executeCommand(QStringLiteral("documents"), {
					{ QStringLiteral("action"), QStringLiteral("create") },
					{ QStringLiteral("target"), QStringLiteral("collab-invites") },
					{ QStringLiteral("collab.service"), serviceId }
				});
			}
		});
	connect(d->widget, &CollabServiceWidget::openSharedDocumentRequested, this,
		[this](const QString& serviceId, const QString& documentId) {
			auto* controller = context() ? context()->commandController() : nullptr;
			const auto service = d->host ? d->host->service(serviceId) : std::nullopt;
			if (!controller || !service) {
				return;
			}
			QString target;
			const auto& document = service->document;
			if (document.id == documentId) {
				if (document.documentClass == QStringLiteral("Content.Collab.CollabWhiteboardDocument")) {
					target = QStringLiteral("Content.Collab.CollabWhiteboardDocument");
				}
				else if (document.documentClass == QStringLiteral("Content.Collab.CollabChatDocument")) {
					target = QStringLiteral("Content.Collab.CollabChatDocument");
				}
			}
			if (target.isEmpty()) {
				return;
			}
			controller->execute(QStringLiteral(
				"documents action=create, target=%1, id=%2-doc-%3,"
				" collab.service=%2, collab.document=%3, chat.id=%3")
				.arg(target, serviceId, documentId));
		});
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			[this] { publishVariables(); });
	}
	// MainWindow выставляет title команды (обычно «Сервис») после setContext.
	// Возвращаем имя сервиса в context/title уже после этой записи.
	QTimer::singleShot(0, this, [this] { publishVariables(); });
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
	// Общее правило вкладок: имя берётся из title; для сервиса title совпадает
	// с location, поэтому переименование сервиса сразу меняет подпись вкладки.
	documentContext->setVariable(QStringLiteral("title"), service->name);
}
