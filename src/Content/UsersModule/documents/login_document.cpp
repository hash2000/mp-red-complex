#include "Content/UsersModule/documents/login_document.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/widgets/login_widget.h"
#include "Content/UsersModule/widgets/register_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QStackedWidget>
#include <QVBoxLayout>

struct LoginDocument::Private {
	UsersService* usersService = nullptr;
	UsersRegistryService* usersRegistryService = nullptr;
	QStackedWidget* stack = nullptr;
	LoginWidget* login = nullptr;
	RegisterWidget* registerWidget = nullptr;
};

LoginDocument::LoginDocument(UsersService* usersService,
	UsersRegistryService* usersRegistryService, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->usersService = usersService;
	d->usersRegistryService = usersRegistryService;

	d->stack = new QStackedWidget(this);
	d->login = new LoginWidget(usersService, this);
	d->registerWidget = new RegisterWidget(usersRegistryService, this);
	d->stack->addWidget(d->login);
	d->stack->addWidget(d->registerWidget);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->stack);

	setTitle(QStringLiteral("Вход"));
	setRestorable(false);
	setModified(false);

	connect(d->login, &LoginWidget::loginSuccess, this, [this] {
		updateState();
	});
	connect(d->login, &LoginWidget::registerRequested, this,
		&LoginDocument::showRegisterPage);
	connect(d->login, &LoginWidget::usersManagerRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=users-manager"));
		}
	});
	connect(d->login, &LoginWidget::profileRequested, this, [this] {
		auto* controller = context() ? context()->commandController() : nullptr;
		if (controller) {
			controller->execute(QStringLiteral(
				"documents action=create, target=user-profile"));
		}
	});
	connect(d->registerWidget, &RegisterWidget::cancelRequested, this, [this] {
		const auto login = d->registerWidget->login();
		showLoginPage();
		if (!login.isEmpty()) {
			d->login->setUsername(login);
		}
	});
	connect(d->registerWidget, &RegisterWidget::registerSuccess, this, [this] {
		const auto login = d->registerWidget->login();
		const auto password = d->registerWidget->password();
		showLoginPage();
		d->login->setCredentials(login, password);
		d->login->submit();
	});

	if (d->usersService) {
		connect(d->usersService, &UsersService::loggedOut, this, [this] {
			showLoginPage();
			updateState();
		});
	}

	updateState();
}

LoginDocument::~LoginDocument() = default;

LoginWidget* LoginDocument::loginWidget() const {
	return d->login;
}

RegisterWidget* LoginDocument::registerWidget() const {
	return d->registerWidget;
}

void LoginDocument::refresh() {
	updateState();
}

void LoginDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("auth:login"));
}

void LoginDocument::showLoginPage() {
	d->stack->setCurrentWidget(d->login);
	d->login->clearError();
	d->login->focusLogin();
}

void LoginDocument::showRegisterPage() {
	d->registerWidget->resetForm();
	d->stack->setCurrentWidget(d->registerWidget);
}

void LoginDocument::updateState() {
	if (d->usersService && d->usersService->isAuthenticated()) {
		setTitle(d->usersService->currentDisplayName().isEmpty()
			? QStringLiteral("Профиль")
			: d->usersService->currentDisplayName());
		setVariable(QStringLiteral("location"),
			QStringLiteral("user:%1").arg(d->usersService->currentUserHash()));
	}
	else {
		setTitle(QStringLiteral("Вход"));
		setVariable(QStringLiteral("location"), QStringLiteral("auth:login"));
	}
}
