#pragma once
#include <QWidget>

#include <memory>

class UsersService;
class QLineEdit;
class QPushButton;
class QLabel;

/// Форма входа. Валидация и обратная связь выполняются здесь; переход к
/// регистрации — сигналом registerRequested (LoginDocument переключает страницу).
class LoginWidget final : public QWidget {
	Q_OBJECT
public:
	explicit LoginWidget(UsersService* usersService, QWidget* parent = nullptr);
	~LoginWidget() override;

	QString username() const;
	void setUsername(const QString& username);
	void setCredentials(const QString& username, const QString& password);
	void clearError();
	void focusLogin();
	bool submit();

signals:
	void loginSuccess();
	void registerRequested();
	void usersManagerRequested();
	void profileRequested();

private slots:
	void onLoginClicked();
	void onLoginFinished(bool success, const QString& error);
	void onRegisterClicked();

private:
	void setupLayout();
	void showError(const QString& message);
	void setBusy(bool busy);
	void updateAuthActions();

	class Private;
	std::unique_ptr<Private> d;
};
