#include "Content/UsersModule/documents/users_manager_document.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/models/user_view.h"
#include "Content/UsersModule/widgets/users_manager_widget.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>

struct UsersManagerDocument::Private {
	UsersRegistryService* registry = nullptr;
	UsersService* users = nullptr;
	CollabNamesService* names = nullptr;
	CollabHostService* host = nullptr;
	UsersManagerWidget* widget = nullptr;
};

UsersManagerDocument::UsersManagerDocument(UsersRegistryService* registry,
	UsersService* users, CollabNamesService* names, CollabHostService* host,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->registry = registry;
	d->users = users;
	d->names = names;
	d->host = host;
	d->widget = new UsersManagerWidget(registry, users, names, host, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &UsersManagerWidget::statusMessage, this,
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
	connect(d->widget, &UsersManagerWidget::registerRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=user-register"));
		}
	});
	if (d->users && d->names) {
		connect(d->users, &UsersService::loginSuccess, this,
			[this](const UserView&) {
				d->names->reload();
				d->widget->refresh();
			});
		connect(d->users, &UsersService::loggedOut, this,
			[this] { d->widget->refresh(); });
	}
}

UsersManagerDocument::~UsersManagerDocument() = default;

void UsersManagerDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void UsersManagerDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("Пользователи"));
	setVariable(QStringLiteral("title"), QStringLiteral("Пользователи"));
}
