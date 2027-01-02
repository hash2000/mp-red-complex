#include "Content/CollabModule/documents/collab_invites_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_invites_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QDateTime>
#include <QVBoxLayout>

struct CollabInvitesDocument::Private {
	CollabHostService* host = nullptr;
	CollabInvitesWidget* widget = nullptr;
	std::shared_ptr<CommandContext> watchedContext;
	bool syncingFilter = false;
};

CollabInvitesDocument::CollabInvitesDocument(CollabHostService* host,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->widget = new CollabInvitesWidget(host, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &CollabInvitesWidget::statusMessage, this,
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
	connect(d->widget, &CollabInvitesWidget::openServiceRequested, this,
		[this](const QString& serviceId) {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (controller && !serviceId.isEmpty()) {
				controller->execute(QStringLiteral(
					"documents action=create, target=collab-service, id=%1").arg(serviceId));
			}
		});
	connect(d->widget, &CollabInvitesWidget::serviceFilterChanged, this,
		[this](const QString& filter) {
			if (d->syncingFilter) {
				return;
			}
			if (auto documentContext = context()) {
				d->syncingFilter = true;
				documentContext->setVariable(QStringLiteral("collab.service"), filter);
				d->syncingFilter = false;
			}
			updateLocation();
			publishVariables();
		});

	connect(d->widget, &CollabInvitesWidget::summaryChanged, this,
		[this](int, int) { publishVariables(); });

	if (host) {
		connect(host, &CollabHostService::invitesChanged, this,
			[this](const QString& serviceId) {
				const QString filter = d->widget->serviceFilter();
				if (serviceId.isEmpty() || filter.isEmpty() || serviceId == filter) {
					publishVariables();
				}
			});
		connect(host, &CollabHostService::servicesChanged, this,
			[this] { publishVariables(); });
	}
}

CollabInvitesDocument::~CollabInvitesDocument() = default;

CollabInvitesWidget* CollabInvitesDocument::widget() const {
	return d->widget;
}

void CollabInvitesDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	publishVariables();
}

void CollabInvitesDocument::onContextAttached() {
	syncFilterFromContext();
	if (auto documentContext = context(); documentContext != d->watchedContext) {
		d->watchedContext = documentContext;
		connect(documentContext.get(), &CommandContext::variableChanged, this,
			[this](const QString&, const QString& name, const QVariant&,
				const QVariant&) {
				if (name == QStringLiteral("collab.service")) {
					syncFilterFromContext();
				}
			});
	}
	setVariable(QStringLiteral("title"), QStringLiteral("Приглашения"));
	publishVariables();
}

void CollabInvitesDocument::syncFilterFromContext() {
	if (!context() || !d->widget) {
		return;
	}
	const QString filter = context()->variable(QStringLiteral("collab.service")).toString();
	if (d->widget->serviceFilter() == filter) {
		updateLocation();
		publishVariables();
		return;
	}
	d->widget->setServiceFilter(filter);
	updateLocation();
	publishVariables();
}

void CollabInvitesDocument::updateLocation() {
	QString location = QStringLiteral("Приглашения");
	const QString filter = d->widget->serviceFilter();
	if (!filter.isEmpty()) {
		QString name = filter;
		if (d->host) {
			if (const auto service = d->host->service(filter); service && !service->name.isEmpty()) {
				name = service->name;
			}
		}
		location = QStringLiteral("Приглашения · %1").arg(name);
	}
	setVariable(QStringLiteral("location"), location);
}

void CollabInvitesDocument::publishVariables() {
	if (!context() || !d->host) {
		return;
	}
	const QString filter = d->widget->serviceFilter();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto records = d->host->invites(filter);
	int active = 0;
	for (const auto& record : records) {
		if (inviteStatus(record, now) == InviteStatus::Active) {
			++active;
		}
	}
	setVariable(QStringLiteral("invites.count"), records.size());
	setVariable(QStringLiteral("invites.active"), active);
}
