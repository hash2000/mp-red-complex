#include "Content/UsersModule/widgets/register_widget.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/widgets/encryption_params_dialog.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QEventLoop>
#include <QClipboard>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QString registrationErrorText(const QString& error) {
	if (error.contains(QStringLiteral("already taken"), Qt::CaseInsensitive)) {
		return QStringLiteral("Это имя уже занято.");
	}
	if (error.contains(QStringLiteral("Password is empty"), Qt::CaseInsensitive)) {
		return QStringLiteral("Введите пароль.");
	}
	return error.isEmpty()
		? QStringLiteral("Не удалось зарегистрироваться. Проверьте данные.")
		: QStringLiteral("Не удалось зарегистрироваться. Проверьте данные и профиль.");
}

} // namespace

class RegisterWidget::Private {
public:
	explicit Private(RegisterWidget* parent)
		: q(parent) {
	}

	RegisterWidget* q = nullptr;
	UsersRegistryService* usersRegistryService = nullptr;

	QStackedWidget* stack = nullptr;
	QWidget* formPage = nullptr;
	QWidget* seedPage = nullptr;

	QLineEdit* loginEdit = nullptr;
	QLineEdit* passwordEdit = nullptr;
	QLineEdit* confirmEdit = nullptr;
	QLineEdit* nicknameEdit = nullptr;
	QPushButton* registerButton = nullptr;
	QPushButton* cancelButton = nullptr;
	QPushButton* kdfButton = nullptr;
	QLabel* kdfLabel = nullptr;
	QLabel* errorLabel = nullptr;
	AuthKdfParams kdfParams;

	QPlainTextEdit* seedView = nullptr;
	QCheckBox* savedCheck = nullptr;
	QPushButton* continueButton = nullptr;
	QPushButton* copySeedButton = nullptr;

	QString resultLogin;
	QString resultPassword;
	QStringList resultSeedPhrase;
};

RegisterWidget::RegisterWidget(UsersRegistryService* usersRegistryService, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->usersRegistryService = usersRegistryService;
	if (d->usersRegistryService) {
		d->kdfParams = d->usersRegistryService->defaultKdfParams();
		connect(d->usersRegistryService,
			&UsersRegistryService::registrationFinished, this,
			&RegisterWidget::onRegistrationFinished);
	}
	setObjectName(QStringLiteral("RegisterWidget"));
	setupLayout();
}

RegisterWidget::~RegisterWidget() = default;

QString RegisterWidget::login() const {
	return d->resultLogin;
}

QString RegisterWidget::password() const {
	return d->resultPassword;
}

QStringList RegisterWidget::seedPhrase() const {
	return d->resultSeedPhrase;
}

void RegisterWidget::resetForm() {
	d->resultLogin.clear();
	d->resultPassword.clear();
	d->resultSeedPhrase.clear();
	d->loginEdit->clear();
	d->passwordEdit->clear();
	d->confirmEdit->clear();
	d->nicknameEdit->clear();
	if (d->usersRegistryService) {
		d->kdfParams = d->usersRegistryService->defaultKdfParams();
		updateKdfLabel();
	}
	d->savedCheck->setChecked(false);
	d->continueButton->setEnabled(false);
	d->seedView->clear();
	d->errorLabel->clear();
	d->errorLabel->hide();
	d->stack->setCurrentWidget(d->formPage);
	d->loginEdit->setFocus();
}

void RegisterWidget::setupLayout() {
	auto* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(32, 32, 32, 32);
	mainLayout->setSpacing(16);

	auto* title = new QLabel(QStringLiteral("Регистрация"), this);
	title->setObjectName(QStringLiteral("AuthTitle"));
	title->setAlignment(Qt::AlignCenter);
	mainLayout->addWidget(title);

	auto* line = new QFrame(this);
	line->setObjectName(QStringLiteral("AuthSeparator"));
	line->setFrameShape(QFrame::HLine);
	line->setFixedHeight(2);
	mainLayout->addWidget(line);

	d->stack = new QStackedWidget(this);
	mainLayout->addWidget(d->stack, 1);

	d->errorLabel = new QLabel(this);
	d->errorLabel->setObjectName(QStringLiteral("AuthError"));
	d->errorLabel->setWordWrap(true);
	d->errorLabel->hide();
	mainLayout->addWidget(d->errorLabel);

	// --- Страница формы ---
	d->formPage = new QWidget(d->stack);
	auto* formLayout = new QVBoxLayout(d->formPage);
	formLayout->setContentsMargins(0, 0, 0, 0);
	formLayout->setSpacing(10);

	auto* fields = new QFormLayout();
	fields->setSpacing(10);
	fields->setLabelAlignment(Qt::AlignRight);

	d->loginEdit = new QLineEdit(d->formPage);
	d->loginEdit->setObjectName(QStringLiteral("AuthRegisterName"));
	d->loginEdit->setPlaceholderText(QStringLiteral("Придумайте логин"));
	fields->addRow(QStringLiteral("Логин:"), d->loginEdit);

	d->nicknameEdit = new QLineEdit(d->formPage);
	d->nicknameEdit->setObjectName(QStringLiteral("AuthRegisterNickname"));
	d->nicknameEdit->setPlaceholderText(QStringLiteral("Отображаемое имя"));
	fields->addRow(QStringLiteral("Никнейм:"), d->nicknameEdit);

	d->passwordEdit = new QLineEdit(d->formPage);
	d->passwordEdit->setObjectName(QStringLiteral("AuthRegisterPassword"));
	d->passwordEdit->setPlaceholderText(QStringLiteral("Придумайте пароль"));
	d->passwordEdit->setEchoMode(QLineEdit::Password);
	fields->addRow(QStringLiteral("Пароль:"), d->passwordEdit);

	d->confirmEdit = new QLineEdit(d->formPage);
	d->confirmEdit->setObjectName(QStringLiteral("AuthRegisterConfirm"));
	d->confirmEdit->setPlaceholderText(QStringLiteral("Повторите пароль"));
	d->confirmEdit->setEchoMode(QLineEdit::Password);
	fields->addRow(QStringLiteral("Повтор:"), d->confirmEdit);

	auto* kdfRow = new QHBoxLayout();
	d->kdfLabel = new QLabel(d->formPage);
	d->kdfLabel->setObjectName(QStringLiteral("AuthKdfSummary"));
	d->kdfButton = new QPushButton(QStringLiteral("Параметры шифрования"),
		d->formPage);
	d->kdfButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	kdfRow->addWidget(d->kdfLabel, 1);
	kdfRow->addWidget(d->kdfButton);
	fields->addRow(QStringLiteral("Шифрование:"), kdfRow);

	formLayout->addLayout(fields);

	auto* buttons = new QHBoxLayout();
	buttons->setSpacing(12);

	d->registerButton = new QPushButton(QStringLiteral("Зарегистрироваться"), d->formPage);
	d->registerButton->setObjectName(QStringLiteral("AuthRegisterSubmit"));
	buttons->addWidget(d->registerButton, 1);

	d->cancelButton = new QPushButton(QStringLiteral("Отмена"), d->formPage);
	d->cancelButton->setObjectName(QStringLiteral("AuthRegisterCancel"));
	buttons->addWidget(d->cancelButton, 1);

	formLayout->addLayout(buttons);
	formLayout->addStretch();

	// --- Страница seed-фразы ---
	d->seedPage = new QWidget(d->stack);
	auto* seedLayout = new QVBoxLayout(d->seedPage);
	seedLayout->setContentsMargins(0, 0, 0, 0);
	seedLayout->setSpacing(10);

	auto* warning = new QLabel(
		QStringLiteral("Сохраните seed-фразу. Она — единственный способ восстановить "
			"аккаунт на другой машине. Никому её не передавайте."),
		d->seedPage);
	warning->setObjectName(QStringLiteral("AuthWarning"));
	warning->setWordWrap(true);
	seedLayout->addWidget(warning);

	d->seedView = new QPlainTextEdit(d->seedPage);
	d->seedView->setObjectName(QStringLiteral("AuthSeed"));
	d->seedView->setReadOnly(true);
	d->seedView->setLineWrapMode(QPlainTextEdit::WidgetWidth);
	d->seedView->setMinimumHeight(120);
	seedLayout->addWidget(d->seedView, 1);

	auto* seedButtons = new QHBoxLayout();
	d->copySeedButton = new QPushButton(QStringLiteral("Копировать фразу"), d->seedPage);
	d->copySeedButton->setObjectName(QStringLiteral("AuthSecondaryButton"));
	seedButtons->addWidget(d->copySeedButton);
	seedButtons->addStretch();
	seedLayout->addLayout(seedButtons);

	d->savedCheck = new QCheckBox(
		QStringLiteral("Я сохранил(а) seed-фразу в надёжном месте"), d->seedPage);
	seedLayout->addWidget(d->savedCheck);

	auto* continueLayout = new QHBoxLayout();
	continueLayout->setSpacing(12);
	d->continueButton = new QPushButton(QStringLiteral("Продолжить"), d->seedPage);
	d->continueButton->setObjectName(QStringLiteral("AuthSeedContinue"));
	d->continueButton->setEnabled(false);
	continueLayout->addWidget(d->continueButton, 1);

	auto* back = new QPushButton(QStringLiteral("Ко входу"), d->seedPage);
	back->setObjectName(QStringLiteral("AuthSeedBack"));
	continueLayout->addWidget(back, 1);
	seedLayout->addLayout(continueLayout);

	d->stack->addWidget(d->formPage);
	d->stack->addWidget(d->seedPage);
	d->stack->setCurrentWidget(d->formPage);

	connect(d->registerButton, &QPushButton::clicked, this,
		&RegisterWidget::onRegisterClicked);
	connect(d->cancelButton, &QPushButton::clicked, this,
		&RegisterWidget::onCancelClicked);
	connect(d->continueButton, &QPushButton::clicked, this,
		&RegisterWidget::onContinueClicked);
	connect(back, &QPushButton::clicked, this, &RegisterWidget::onCancelClicked);
	connect(d->copySeedButton, &QPushButton::clicked, this,
		&RegisterWidget::onCopySeedClicked);
	connect(d->savedCheck, &QCheckBox::toggled, this, [this](bool checked) {
		d->continueButton->setEnabled(checked);
	});
	connect(d->nicknameEdit, &QLineEdit::returnPressed, this,
		&RegisterWidget::onRegisterClicked);
	connect(d->confirmEdit, &QLineEdit::returnPressed, this,
		&RegisterWidget::onRegisterClicked);
	connect(d->kdfButton, &QPushButton::clicked, this, [this] {
		EncryptionParamsDialog dialog(d->kdfParams, this);
		if (dialog.exec() == QDialog::Accepted) {
			d->kdfParams = dialog.selectedParams();
			updateKdfLabel();
		}
	});
	updateKdfLabel();
}

void RegisterWidget::onRegisterClicked() {
	const auto login = d->loginEdit->text().trimmed();
	const auto password = d->passwordEdit->text();
	const auto confirmation = d->confirmEdit->text();
	const auto nickname = d->nicknameEdit->text().trimmed();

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
	if (password != confirmation) {
		showError(QStringLiteral("Пароли не совпадают."));
		d->confirmEdit->selectAll();
		d->confirmEdit->setFocus();
		return;
	}
	if (nickname.isEmpty()) {
		showError(QStringLiteral("Введите никнейм."));
		d->nicknameEdit->setFocus();
		return;
	}
	if (!d->usersRegistryService) {
		showError(QStringLiteral("Сервис регистрации недоступен."));
		return;
	}

	setBusy(true);
	d->usersRegistryService->registerUserAsync(login, password, nickname,
		d->kdfParams);
}

void RegisterWidget::onRegistrationFinished(bool success, const QString& error,
	const QStringList& seedPhrase) {
	setBusy(false);
	if (!success) {
		showError(registrationErrorText(error));
		return;
	}
	d->resultLogin = d->loginEdit->text().trimmed();
	d->resultPassword = d->passwordEdit->text();
	d->resultSeedPhrase = seedPhrase;
	d->errorLabel->hide();
	showSeedPage();
}

void RegisterWidget::onContinueClicked() {
	if (!d->savedCheck->isChecked()) {
		showError(QStringLiteral("Подтвердите, что seed-фраза сохранена."));
		return;
	}
	emit registerSuccess();
}

void RegisterWidget::onCancelClicked() {
	d->errorLabel->hide();
	emit cancelRequested();
}

void RegisterWidget::onCopySeedClicked() {
	if (d->resultSeedPhrase.isEmpty()) {
		return;
	}
	if (auto* clipboard = QGuiApplication::clipboard()) {
		clipboard->setText(d->resultSeedPhrase.join(QLatin1Char(' ')));
	}
}

void RegisterWidget::showError(const QString& message) {
	d->errorLabel->setText(message);
	d->errorLabel->show();
}

void RegisterWidget::showSeedPage() {
	QStringList lines;
	QStringList current;
	for (const auto& word : d->resultSeedPhrase) {
		current.append(word);
		if (current.size() == 4) {
			lines.append(current.join(QLatin1Char(' ')));
			current.clear();
		}
	}
	if (!current.isEmpty()) {
		lines.append(current.join(QLatin1Char(' ')));
	}
	d->seedView->setPlainText(lines.join(QLatin1Char('\n')));
	d->savedCheck->setChecked(false);
	d->continueButton->setEnabled(false);
	d->stack->setCurrentWidget(d->seedPage);
}

void RegisterWidget::setBusy(bool busy) {
	d->registerButton->setEnabled(!busy);
	d->cancelButton->setEnabled(!busy);
	d->loginEdit->setEnabled(!busy);
	d->nicknameEdit->setEnabled(!busy);
	d->passwordEdit->setEnabled(!busy);
	d->confirmEdit->setEnabled(!busy);
	d->registerButton->setText(busy
		? QStringLiteral("Регистрация…") : QStringLiteral("Зарегистрироваться"));
	if (busy) {
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	}
}

void RegisterWidget::updateKdfLabel() {
	if (!d->kdfLabel) {
		return;
	}
	const auto preset = authKdfPresetFor(d->kdfParams);
	d->kdfLabel->setText(QStringLiteral("%1 · %2 МиБ · %3 прохода(ов)")
		.arg(authKdfPresetTitle(preset))
		.arg(d->kdfParams.memLimit / (1024 * 1024))
		.arg(d->kdfParams.opsLimit));
}
