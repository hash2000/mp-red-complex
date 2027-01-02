#include "Content/CollabModule/documents/collab_lobby_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_lobby_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabLobbyDocument::Private {
	CollabHostService* host = nullptr;
	CollabLobbyWidget* widget = nullptr;
};

CollabLobbyDocument::CollabLobbyDocument(CollabHostService* host, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->widget = new CollabLobbyWidget(host, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &CollabLobbyWidget::statusMessage, this,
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
	connect(d->widget, &CollabLobbyWidget::enterServiceRequested, this,
		[this](const QString& serviceId, const QString& documentId,
			const QString& documentClass, const PeerId& hostPeer) {
			openRoom(serviceId, documentId, documentClass,
				QString::fromLatin1(hostPeer));
		});
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this, [this] {
			if (d->host) {
				setVariable(QStringLiteral("title"), QStringLiteral("Лобби — %1")
					.arg(d->host->serverName()));
			}
		});
	}
	connect(d->widget, &CollabLobbyWidget::serverNameChanged, this,
		[this](const QString& name) {
			setVariable(QStringLiteral("title"),
				QStringLiteral("Лобби — %1").arg(name));
		});
	d->widget->refresh();
}

CollabLobbyDocument::~CollabLobbyDocument() = default;

void CollabLobbyDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabLobbyDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("Лобби"));
	setVariable(QStringLiteral("title"), d->host
		? QStringLiteral("Лобби — %1").arg(d->host->serverName())
		: QStringLiteral("Лобби"));
}

void CollabLobbyDocument::openRoom(const QString& serviceId,
	const QString& documentId, const QString& documentClass,
	const QString& hostPeerHex) {
	auto* controller = context() ? context()->commandController() : nullptr;
	if (!controller) {
		return;
	}
	QString target;
	if (documentClass == QStringLiteral("Content.Collab.CollabWhiteboardDocument")) {
		target = QStringLiteral("collab-whiteboard");
	}
	else if (documentClass == QStringLiteral("Content.Collab.CollabChatDocument")) {
		target = QStringLiteral("collab-chat");
	}
	if (target.isEmpty()) {
		// Неизвестный класс комнаты: не открываем настройки сервиса вместо
		// документа. Такая комната просто остаётся в коридоре без входа.
		return;
	}
	controller->execute(QStringLiteral(
		"documents action=create, target=%1, id=%2-doc-%3,"
		" collab.service=%2, collab.document=%3, chat.id=%3,"
		" collab.host=%4")
		.arg(target, serviceId, documentId, hostPeerHex));
}
