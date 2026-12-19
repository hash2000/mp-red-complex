#include "Content/UsersModule/widgets/login_widget.h"
#include "Content/UsersModule/services/users_service.h"

#include <QCompleter>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

QString loginErrorText(const QString& error) {
	if (error.contains(QStringLiteral("not registered"), Qt::CaseInsensitive)
		|| error.contains(QStringLiteral("Invalid password"), Qt::CaseInsensitive)
		|| error.contains(QStringLiteral("not found"), Qt::CaseInsensitive)) {
		return QStringLiteral("Неверный логин или пароль.");
	}
	if (error.contains(QStringLiteral("corrupt"), Qt::CaseInsensitive)
		|| error.contains(QStringLiteral("mismatch"), Qt::CaseInsensitive)) {
		return QStringLiteral("Данные профиля повреждены.");
	}
	return error.isEmpty()
		? QStringLiteral("Не удалось войти. Проверьте логин и пароль.")
		: QStringLiteral("Не удалось войти: проверьте данные профиля.");
}

} // namespace

class LoginWidget::Private {
public:
	explicit Private(LoginWidget* parent)
		: q(parent) {
	}

	LoginWidget* q = nullptr;
	UsersService* usersService = nullptr;

	QLineEdit* loginEdit = nullptr;
	QLineEdit* passwordEdit = nullptr;
	QPushButton* loginButton = nullptr;
	QPushButton* registerButton = nullptr;
	QPushButton* usersButton = nullptr;
	QPushButton* profileButton = nullptr;
	QPushButton* logoutButton = nullptr;
	QLabel* errorLabel = nullptr;
};

LoginWidget::LoginWidget(UsersService* usersService, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->usersService = usersService;
	setObjectName(QStringLiteral("LoginWidget"));
	setupLayout();
}

LoginWidget::~LoginWidget() = default;

QString LoginWidget::username() const {
	return d->loginEdit ? d->loginEdit->text().trimmed() : QString();
}

void LoginWidget::setUsername(const QString& username) {
	if (!d->loginEdit) {
		return;
	}
	d->loginEdit->setText(username);
	d->loginEdit->setFocus();
	d->loginEdit->selectAll();
}

void LoginWidget::setCredentials(const QString& username, const QString& password) {
	if (!d->loginEdit || !d->passwordEdit) {
		return;
	}
	d->loginEdit->setText(username);
	d->passwordEdit->setText(password);
	d->passwordEdit->setFocus();
}

void LoginWidget::clearError() {
	if (d->errorLabel) {
		d->errorLabel->clear();
		d->errorLabel->hide();
	}
}

void LoginWidget::focusLogin() {
	if (d->loginEdit) {
		d->loginEdit->setFocus();
	}
}

bool LoginWidget::submit() {
	onLoginClicked();
	return d->usersService && d->usersService->isAuthenticated();
}

void LoginWidget::setupLayout() {
	auto* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(32, 32, 32, 32);
	mainLayout->setSpacing(16);

	auto* title = new QLabel(QStringLiteral("Вход в систему"), this);
	title->setObjectName(QStringLiteral("AuthTitle"));
	title->setAlignment(Qt::AlignCenter);
	mainLayout->addWidget(title);

	auto* line = new QFrame(this);
	line->setObjectName(QStringLiteral("AuthSeparator"));
	line->setFrameShape(QFrame::HLine);
	line->setFixedHeight(2);
	mainLayout->addWidget(line);

	auto* form = new QFormLayout();
	form->setSpacing(10);
	form->setLabelAlignment(Qt::AlignRight);

	d->loginEdit = new QLineEdit(this);
	d->loginEdit->setObjectName(QStringLiteral("AuthUsername"));
	d->loginEdit->setPlaceholderText(QStringLiteral("Логин"));
	d->loginEdit->setClearButtonEnabled(true);
	form->addRow(QStringLiteral("Логин:"), d->loginEdit);

	d->passwordEdit = new QLineEdit(this);
	d->passwordEdit->setObjectName(QStringLiteral("AuthPassword"));
	d->passwordEdit->setPlaceholderText(QStringLiteral("Пароль"));
	d->passwordEdit->setEchoMode(QLineEdit::Password);
	form->addRow(QStringLiteral("Пароль:"), d->passwordEdit);

	mainLayout->addLayout(form);

	d->errorLabel = new QLabel(this);
	d->errorLabel->setObjectName(QStringLiteral("AuthError"));
	d->errorLabel->setWordWrap(true);
	d->errorLabel->hide();
	mainLayout->addWidget(d->errorLabel);

	auto* buttons = new QHBoxLayout();
	buttons->setSpacing(12);

	d->loginButton = new QPushButton(QStringLiteral("→ Войти"), this);
	d->loginButton->setObjectName(QStringLiteral("AuthPrimaryButton"));
	d->loginButton->setAutoDefault(true);
	buttons->addWidget(d->loginButton, 0);

	d->logoutButton = new QPushButton(QStringLiteral("⏻"), this);
	d->logoutButton->setObjectName(QStringLiteral("AuthIconButton"));
	d->logoutButton->setToolTip(QStringLiteral("Выйти из профиля"));
	d->logoutButton->setAccessibleName(QStringLiteral("Выйти"));
	d->logoutButton->setVisible(false);
	buttons->addWidget(d->logoutButton, 0);

	buttons->addStretch(1);

	d->registerButton = new QPushButton(QStringLiteral("📝"), this);
	d->registerButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	d->registerButton->setToolTip(QStringLiteral("Регистрация"));
	d->registerButton->setAccessibleName(QStringLiteral("Регистрация"));
	buttons->addWidget(d->registerButton, 0);

	d->usersButton = new QPushButton(QStringLiteral("👥"), this);
	d->usersButton->setObjectName(QStringLiteral("AuthIconButton"));
	d->usersButton->setToolTip(QStringLiteral("Пользователи"));
	d->usersButton->setAccessibleName(QStringLiteral("Пользователи"));
	buttons->addWidget(d->usersButton, 0);

	d->profileButton = new QPushButton(QStringLiteral("👤"), this);
	d->profileButton->setObjectName(QStringLiteral("AuthIconButton"));
	d->profileButton->setToolTip(QStringLiteral("Профиль"));
	d->profileButton->setAccessibleName(QStringLiteral("Профиль"));
	d->profileButton->setVisible(false);
	buttons->addWidget(d->profileButton, 0);

	mainLayout->addLayout(buttons);
	mainLayout->addStretch();

	connect(d->loginButton, &QPushButton::clicked, this, &LoginWidget::onLoginClicked);
	connect(d->registerButton, &QPushButton::clicked, this,
		&LoginWidget::onRegisterClicked);
	connect(d->usersButton, &QPushButton::clicked, this,
		&LoginWidget::usersManagerRequested);
	connect(d->profileButton, &QPushButton::clicked, this,
		&LoginWidget::profileRequested);
	connect(d->logoutButton, &QPushButton::clicked, this, [this] {
		if (d->usersService) {
			d->usersService->logout();
		}
	});
	connect(d->loginEdit, &QLineEdit::returnPressed, this, [this] {
		d->passwordEdit->setFocus();
	});
	connect(d->passwordEdit, &QLineEdit::returnPressed, this,
		&LoginWidget::onLoginClicked);

	if (d->usersService) {
		connect(d->usersService, &UsersService::loginFinished, this,
			&LoginWidget::onLoginFinished);
		connect(d->usersService, &UsersService::loggedOut, this,
			&LoginWidget::updateAuthActions);
		const auto names = d->usersService->registeredUsernames();
		if (!names.isEmpty()) {
			auto* completer = new QCompleter(names, this);
			completer->setCaseSensitivity(Qt::CaseInsensitive);
			completer->setFilterMode(Qt::MatchContains);
			d->loginEdit->setCompleter(completer);
		}
	}
	updateAuthActions();
}

void LoginWidget::onLoginClicked() {
	const auto login = username();
	const auto password = d->passwordEdit ? d->passwordEdit->text() : QString();

	if (login.isEmpty()) {
		showError(QStringLiteral("Введите логин."));
		d->loginEdit->setFocus();
		return;
	}
	if (password.isEmpty()) {
		showError(QStringLiteral("Введите пароль."));
		d->passwordEdit->setFocus();
		return;
	}
	if (!d->usersService) {
		showError(QStringLiteral("Сервис входа недоступен."));
		return;
	}

	setBusy(true);
	d->usersService->loginAsync(login, password);
}

void LoginWidget::onLoginFinished(bool success, const QString& error) {
	setBusy(false);
	if (!success) {
		showError(loginErrorText(error));
		d->passwordEdit->selectAll();
		d->passwordEdit->setFocus();
		return;
	}
	clearError();
	d->passwordEdit->clear();
	updateAuthActions();
	emit loginSuccess();
}

void LoginWidget::onRegisterClicked() {
	clearError();
	emit registerRequested();
}

void LoginWidget::showError(const QString& message) {
	d->errorLabel->setText(message);
	d->errorLabel->show();
}

void LoginWidget::setBusy(bool busy) {
	d->loginButton->setEnabled(!busy);
	d->registerButton->setEnabled(!busy);
	d->loginButton->setText(busy ? QStringLiteral("Вход…")
		: QStringLiteral("→ Войти"));
	if (d->passwordEdit) {
		d->passwordEdit->setEnabled(!busy);
	}
	if (busy) {
		// KDF намеренно медленный: успеваем показать занятое состояние.
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	}
}

void LoginWidget::updateAuthActions() {
	const bool authenticated = d->usersService
		&& d->usersService->isAuthenticated();
	if (d->profileButton) {
		d->profileButton->setVisible(authenticated);
	}
	if (d->logoutButton) {
		d->logoutButton->setVisible(authenticated);
	}
	if (d->loginButton) {
		d->loginButton->setEnabled(!authenticated);
	}
}
