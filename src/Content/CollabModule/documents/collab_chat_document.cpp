#include "Content/CollabModule/documents/collab_chat_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"

#include <QVBoxLayout>

struct CollabChatDocument::Private {
	CollabHostService* host = nullptr;
	QString chatId;
	QString serviceId;
	CollabChatWidget* widget = nullptr;
};

CollabChatDocument::CollabChatDocument(CollabHostService* host,
	const QString& chatId, const QString& serviceId, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->chatId = chatId;
	d->serviceId = serviceId;
	d->widget = new CollabChatWidget(host, serviceId, chatId, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &CollabChatWidget::statusMessage, this,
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

CollabChatDocument::~CollabChatDocument() = default;

void CollabChatDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabChatDocument::onContextAttached() {
	if (auto documentContext = context()) {
		const auto service = d->serviceId.isEmpty()
			? std::nullopt : d->host->service(d->serviceId);
		documentContext->setVariable(QStringLiteral("location"),
			service ? service->name : QStringLiteral("Чат"));
	}
}
