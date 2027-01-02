#include "Content/UsersModule/documents/user_document.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/models/user_view.h"
#include "Content/UsersModule/widgets/user_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>

struct UserDocument::Private {
	UsersService* usersService = nullptr;
	UserWidget* widget = nullptr;
};

UserDocument::UserDocument(UsersService* usersService, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->usersService = usersService;
	d->widget = new UserWidget(usersService, this);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	setTitle(QStringLiteral("Профиль"));
	setRestorable(false);
	setModified(false);

	connect(d->widget, &UserWidget::loginRequested, this, [this] {
		auto context = this->context();
		auto* controller = context ? context->commandController() : nullptr;
		if (controller) {
			controller->executeCommand(QStringLiteral("documents"),
				{ { QStringLiteral("action"), QStringLiteral("create") },
					{ QStringLiteral("target"), QStringLiteral("user-login") } },
				this);
		}
	});
	connect(d->widget, &UserWidget::logoutRequested, this, [this] {
		updateState();
	});

	if (d->usersService) {
		connect(d->usersService, &UsersService::loginSuccess, this,
			[this](const UserView&) { updateState(); });
		connect(d->usersService, &UsersService::loggedOut, this,
			[this] { updateState(); });
	}

	updateState();
}

UserDocument::~UserDocument() = default;

UserWidget* UserDocument::widget() const {
	return d->widget;
}

void UserDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	updateState();
}

void UserDocument::onContextAttached() {
	updateState();
}

void UserDocument::updateState() {
	if (!d->usersService) {
		setTitle(QStringLiteral("Профиль"));
		setVariable(QStringLiteral("location"), QStringLiteral("user:guest"));
		return;
	}

	if (d->widget) {
		d->widget->refresh();
	}

	if (d->usersService->isAuthenticated()) {
		const auto name = d->usersService->currentDisplayName();
		setTitle(name.isEmpty() ? QStringLiteral("Профиль") : name);
		setVariable(QStringLiteral("location"),
			QStringLiteral("user:%1").arg(d->usersService->currentUserHash()));
	}
	else {
		setTitle(QStringLiteral("Профиль"));
		setVariable(QStringLiteral("location"), QStringLiteral("user:guest"));
	}
}
