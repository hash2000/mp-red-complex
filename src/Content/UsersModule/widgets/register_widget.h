#pragma once
#include <QStringList>
#include <QWidget>

#include <memory>

class UsersRegistryService;

/// Регистрация: форма → показ seed-фразы → подтверждение сохранения.
///
/// Регистрация создаёт аккаунт сразу, но сигнал registerSuccess приходит только
/// после того, как пользователь подтвердит, что сохранил seed-фразу: иначе
/// документ переключился бы на вход, а фраза осталась бы невидимой.
class RegisterWidget final : public QWidget {
	Q_OBJECT
public:
	explicit RegisterWidget(UsersRegistryService* usersRegistryService,
		QWidget* parent = nullptr);
	~RegisterWidget() override;

	QString login() const;
	QString password() const;
	QStringList seedPhrase() const;

	/// Вернуть форму в исходное состояние (после отмены/закрытия документа).
	void resetForm();

signals:
	void registerSuccess();
	void cancelRequested();

private slots:
	void onRegisterClicked();
	void onRegistrationFinished(bool success, const QString& error,
		const QStringList& seedPhrase);
	void onContinueClicked();
	void onCancelClicked();
	void onCopySeedClicked();

private:
	void setupLayout();
	void showError(const QString& message);
	void showSeedPage();
	void setBusy(bool busy);
	void updateKdfLabel();

	class Private;
	std::unique_ptr<Private> d;
};
