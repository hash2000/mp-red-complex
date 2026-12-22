#include <QtTest/QtTest>

#include "Content/UsersModule/documents/login_document.h"
#include "Content/UsersModule/documents/register_document.h"
#include "Content/UsersModule/documents/user_document.h"
#include "Content/UsersModule/widgets/login_widget.h"
#include "Content/UsersModule/widgets/register_widget.h"
#include "Content/UsersModule/widgets/user_widget.h"
#include "Content/UsersModule/extensions/auth_kdf.h"
#include "Content/UsersModule/extensions/crypto_extensions.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTemporaryDir>

class TestUsers : public QObject {
	Q_OBJECT

private slots:
	void testLoginWidget_Validation();
	void testLoginWidget_ServiceUnavailable();
	void testRegisterWidget_Validation();
	void testRegisterWidget_ServiceUnavailable();
	void testUserWidget_GuestState();
	void testLoginDocument_SwitchesPages();
	void testDocuments_ConstructWithoutServices();
	void testResources_PreservesThemeOnProfileSwitch();
	void testAuthKdf_AuthFileRoundTrip();
	void testAuthKdf_RejectsCorruptHeader();
};

void TestUsers::testAuthKdf_AuthFileRoundTrip() {
	const auto params = authKdfParams(AuthKdfPreset::Balanced);
	const QByteArray salt(16, 's');
	const QByteArray encrypted(64, 'e');
	const QByteArray file = Extensions::Users::Crypto::encodeAuthFile(
		salt, encrypted, params);
	QByteArray decodedSalt;
	QByteArray decodedEncrypted;
	AuthKdfParams decodedParams;
	QString error;
	QVERIFY2(Extensions::Users::Crypto::decodeAuthFile(file, &decodedSalt,
		&decodedEncrypted, &decodedParams, &error), qPrintable(error));
	QCOMPARE(decodedSalt, salt);
	QCOMPARE(decodedEncrypted, encrypted);
	QCOMPARE(decodedParams.opsLimit, params.opsLimit);
	QCOMPARE(decodedParams.memLimit, params.memLimit);
}

void TestUsers::testAuthKdf_RejectsCorruptHeader() {
	QByteArray salt;
	QByteArray encrypted;
	AuthKdfParams params;
	QString error;
	QVERIFY(!Extensions::Users::Crypto::decodeAuthFile(
		QByteArrayLiteral("not-an-auth-file"), &salt, &encrypted, &params,
		&error));
	QVERIFY(!error.isEmpty());
}

void TestUsers::testLoginWidget_Validation() {
	LoginWidget widget(nullptr);
	auto* username = widget.findChild<QLineEdit*>(QStringLiteral("AuthUsername"));
	auto* password = widget.findChild<QLineEdit*>(QStringLiteral("AuthPassword"));
	auto* submit = widget.findChild<QPushButton*>(QStringLiteral("AuthPrimaryButton"));
	auto* error = widget.findChild<QLabel*>(QStringLiteral("AuthError"));
	QVERIFY(username && password && submit && error);

	submit->click();
	QVERIFY(!error->isHidden());
	QVERIFY(error->text().contains(QStringLiteral("логин")));

	username->setText(QStringLiteral("user"));
	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("пароль")));

	username->clear();
	widget.setCredentials(QStringLiteral("user"), QStringLiteral("secret"));
	QCOMPARE(widget.username(), QStringLiteral("user"));
}

void TestUsers::testLoginWidget_ServiceUnavailable() {
	LoginWidget widget(nullptr);
	auto* username = widget.findChild<QLineEdit*>(QStringLiteral("AuthUsername"));
	auto* password = widget.findChild<QLineEdit*>(QStringLiteral("AuthPassword"));
	auto* submit = widget.findChild<QPushButton*>(QStringLiteral("AuthPrimaryButton"));
	auto* error = widget.findChild<QLabel*>(QStringLiteral("AuthError"));
	QVERIFY(username && password && submit && error);

	widget.setCredentials(QStringLiteral("user"), QStringLiteral("secret"));
	QVERIFY(!widget.submit());
	QVERIFY(error->text().contains(QStringLiteral("недоступен")));
}

void TestUsers::testRegisterWidget_Validation() {
	RegisterWidget widget(nullptr);
	auto* login = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterName"));
	auto* nickname = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterNickname"));
	auto* password = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterPassword"));
	auto* confirm = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterConfirm"));
	auto* submit = widget.findChild<QPushButton*>(QStringLiteral("AuthRegisterSubmit"));
	auto* error = widget.findChild<QLabel*>(QStringLiteral("AuthError"));
	QVERIFY(login && nickname && password && confirm && submit && error);

	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("логин")));

	login->setText(QStringLiteral("user"));
	password->setText(QStringLiteral("secret"));
	confirm->setText(QStringLiteral("different"));
	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("совпадают")));

	confirm->setText(QStringLiteral("secret"));
	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("никнейм")));

	nickname->setText(QStringLiteral("Пользователь"));
	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("недоступен")));
}

void TestUsers::testRegisterWidget_ServiceUnavailable() {
	RegisterWidget widget(nullptr);
	auto* login = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterName"));
	auto* nickname = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterNickname"));
	auto* password = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterPassword"));
	auto* confirm = widget.findChild<QLineEdit*>(QStringLiteral("AuthRegisterConfirm"));
	auto* submit = widget.findChild<QPushButton*>(QStringLiteral("AuthRegisterSubmit"));
	auto* error = widget.findChild<QLabel*>(QStringLiteral("AuthError"));
	QVERIFY(login && nickname && password && confirm && submit && error);

	login->setText(QStringLiteral("user"));
	nickname->setText(QStringLiteral("Пользователь"));
	password->setText(QStringLiteral("secret"));
	confirm->setText(QStringLiteral("secret"));
	submit->click();
	QVERIFY(error->text().contains(QStringLiteral("недоступен")));
}

void TestUsers::testUserWidget_GuestState() {
	UserWidget widget(nullptr);
	auto* name = widget.findChild<QLabel*>(QStringLiteral("UserDisplayName"));
	auto* status = widget.findChild<QLabel*>(QStringLiteral("UserStatus"));
	auto* login = widget.findChild<QPushButton*>(QStringLiteral("AuthSecondaryButton"));
	QVERIFY(name && status);
	QCOMPARE(name->text(), QStringLiteral("Гость"));
	QVERIFY(status->text().contains(QStringLiteral("не выполнен")));
	QVERIFY(login);
}

void TestUsers::testLoginDocument_SwitchesPages() {
	LoginDocument document(nullptr, nullptr);
	auto* stack = document.findChild<QStackedWidget*>();
	auto* login = document.loginWidget();
	auto* registration = document.registerWidget();
	QVERIFY(stack && login && registration);

	auto* toRegister = login->findChild<QPushButton*>(
		QStringLiteral("AuthSecondaryButton"));
	QVERIFY(toRegister);
	toRegister->click();
	QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(registration));

	auto* cancel = registration->findChild<QPushButton*>(
		QStringLiteral("AuthRegisterCancel"));
	QVERIFY(cancel);
	cancel->click();
	QCOMPARE(stack->currentWidget(), static_cast<QWidget*>(login));
}

void TestUsers::testResources_PreservesThemeOnProfileSwitch() {
	QTemporaryDir temporary;
	QVERIFY(temporary.isValid());

	const auto previousProfile = qgetenv("REDCOMPLEX_PROFILE_DIR");
	qputenv("REDCOMPLEX_PROFILE_DIR", temporary.path().toUtf8());

	Resources resources;
	QVERIFY(resources.load());

	const auto themePath = QDir(temporary.path()).filePath(QStringLiteral("assets/themes/dark"));
	QVERIFY(QDir().mkpath(themePath));
	resources.Directories.set(QStringLiteral("path.theme"), QDir(themePath));

	QVERIFY(resources.loadProfile(QStringLiteral(
		"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef")));
	const auto restored = resources.Directories.get(QStringLiteral("path.theme"));
	QVERIFY(restored);
	QCOMPARE(restored->absolutePath(), QDir(themePath).absolutePath());

	if (previousProfile.isEmpty()) {
		qunsetenv("REDCOMPLEX_PROFILE_DIR");
	}
	else {
		qputenv("REDCOMPLEX_PROFILE_DIR", previousProfile);
	}
}

void TestUsers::testDocuments_ConstructWithoutServices() {
	LoginDocument login(nullptr, nullptr);
	QVERIFY(login.loginWidget());
	QVERIFY(login.registerWidget());
	QCOMPARE(login.title(), QStringLiteral("Вход"));

	RegisterDocument registration(nullptr);
	QVERIFY(registration.widget());
	QCOMPARE(registration.title(), QStringLiteral("Регистрация"));

	UserDocument profile(nullptr);
	QVERIFY(profile.widget());
	QCOMPARE(profile.title(), QStringLiteral("Профиль"));
}

QTEST_MAIN(TestUsers)

#include "test_users.moc"
