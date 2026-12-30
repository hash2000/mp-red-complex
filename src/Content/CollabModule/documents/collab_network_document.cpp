#include "Content/CollabModule/documents/collab_network_document.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_network_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabNetworkDocument::Private {
	CollabNetworkService* service = nullptr;
	CollabHostService* host = nullptr;
	CollabNetworkWidget* widget = nullptr;
};

CollabNetworkDocument::CollabNetworkDocument(CollabNetworkService* service,
	CollabHostService* host, QWidget* parent,
	CollabRoomHostService* roomHost)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;
	d->host = host;
	d->widget = new CollabNetworkWidget(service, host, this, roomHost);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &CollabNetworkWidget::statusMessage, this,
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
	connect(d->widget, &CollabNetworkWidget::openServicesRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-services"));
		}
	});
	connect(d->widget, &CollabNetworkWidget::openLobbyRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-lobby"));
		}
	});
	connect(d->widget, &CollabNetworkWidget::openGuestRoomRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-guest-room"));
		}
	});
	connect(d->widget, &CollabNetworkWidget::openAuditRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=collab-audit"));
		}
	});
	connect(d->widget, &CollabNetworkWidget::openInvitesRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->executeCommand(QStringLiteral("documents"), {
				{ QStringLiteral("action"), QStringLiteral("create") },
				{ QStringLiteral("target"), QStringLiteral("collab-invites") },
				{ QStringLiteral("collab.service"), QString() }
			});
		}
	});
	connect(d->widget, &CollabNetworkWidget::openDevToolsRequested, this,
		[this] {
			auto* controller = context() ? context()->commandController() : nullptr;
			if (controller) {
				controller->execute(QStringLiteral(
					"documents action=create, target=collab-devtools"));
			}
		});

	if (service) {
		connect(service, &CollabNetworkService::statusChanged, this,
			[this] { publishVariables(); });
		connect(service, &CollabNetworkService::peersChanged, this,
			[this] { publishVariables(); });
		connect(service, &CollabNetworkService::natStatusChanged, this,
			[this] { publishVariables(); });
	}
}

CollabNetworkDocument::~CollabNetworkDocument() = default;

CollabNetworkWidget* CollabNetworkDocument::widget() const {
	return d->widget;
}

void CollabNetworkDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	publishVariables();
}

void CollabNetworkDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("Сеть"));
	publishVariables();
}

void CollabNetworkDocument::publishVariables() {
	const auto documentContext = context();
	if (!documentContext || !d->service) {
		return;
	}
	documentContext->setVariable(QStringLiteral("network.enabled"),
		d->service->isNetworkEnabled());
	documentContext->setVariable(QStringLiteral("network.port"),
		static_cast<int>(d->service->localPort()));
	documentContext->setVariable(QStringLiteral("network.peerId"),
		QString::fromLatin1(d->service->localPeerId()));
	documentContext->setVariable(QStringLiteral("network.peers"),
		d->service->discoveredPeers().size());
	documentContext->setVariable(QStringLiteral("network.connections"),
		d->service->peers().size());
	documentContext->setVariable(QStringLiteral("network.discovery"),
		d->service->isDiscoveryEnabled());
	documentContext->setVariable(QStringLiteral("nat.mode"),
		d->service->natMode());
	documentContext->setVariable(QStringLiteral("nat.mapped"),
		d->service->natMapping().mapped);
	documentContext->setVariable(QStringLiteral("nat.externalAddress"),
		d->service->natMapping().externalAddress.toString());
	documentContext->setVariable(QStringLiteral("nat.externalPort"),
		static_cast<int>(d->service->natMapping().externalPort));
	documentContext->setVariable(QStringLiteral("nat.endpoint"),
		d->service->externalEndpointText());
	documentContext->setVariable(QStringLiteral("nat.method"),
		d->service->natMapping().method);
	documentContext->setVariable(QStringLiteral("nat.status"),
		d->service->natMapping().status);
	documentContext->setVariable(QStringLiteral("nat.cgnat"),
		d->service->natMapping().cgnatOrDoubleNat);
	documentContext->setVariable(QStringLiteral("nat.manualEndpoint"),
		d->service->manualExternalAddress());
}
