#pragma once
#include "Content/UsersModule/extensions/auth_kdf.h"

#include <QDialog>

class QButtonGroup;
class QLabel;

/// Выбор параметров Argon2id для нового `auth.enc`.
class EncryptionParamsDialog final : public QDialog {
	Q_OBJECT

public:
	explicit EncryptionParamsDialog(const AuthKdfParams& current,
		QWidget* parent = nullptr);

	AuthKdfParams selectedParams() const;

private:
	void updateDescription();

	QButtonGroup* group = nullptr;
	QLabel* description = nullptr;
	AuthKdfParams current;
};
