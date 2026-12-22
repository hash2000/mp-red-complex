#include "Content/UsersModule/widgets/encryption_params_dialog.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QRadioButton>
#include <QVBoxLayout>

EncryptionParamsDialog::EncryptionParamsDialog(const AuthKdfParams& current,
	QWidget* parent)
	: QDialog(parent)
	, current(current) {
	setWindowTitle(QStringLiteral("Параметры шифрования"));
	setModal(true);
	auto* layout = new QVBoxLayout(this);
	auto* hint = new QLabel(QStringLiteral(
		"Параметры Argon2id защищают секретную фразу паролем. "
		"Чем больше памяти и проходов, тем сложнее подобрать пароль, "
		"но тем дольше вход в профиль."), this);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	group = new QButtonGroup(this);
	const AuthKdfPreset presets[] = { AuthKdfPreset::Fast,
		AuthKdfPreset::Balanced, AuthKdfPreset::Maximum };
	const auto selected = authKdfPresetFor(current);
	for (const auto preset : presets) {
		const auto params = authKdfParams(preset);
		auto* button = new QRadioButton(QStringLiteral("%1 — %2 МиБ, %3 прохода(ов), %4")
			.arg(authKdfPresetTitle(preset))
			.arg(params.memLimit / (1024 * 1024))
			.arg(params.opsLimit)
			.arg(authKdfPresetApproxTime(preset)), this);
		button->setProperty("preset", static_cast<int>(preset));
		group->addButton(button, static_cast<int>(preset));
		layout->addWidget(button);
		if (preset == selected) {
			button->setChecked(true);
		}
	}

	description = new QLabel(this);
	description->setWordWrap(true);
	description->setObjectName(QStringLiteral("AuthKdfDescription"));
	layout->addWidget(description);

	auto* warning = new QLabel(QStringLiteral(
		"«Максимальная защита» требует около 1 ГиБ свободной памяти. "
		"На слабом устройстве вход может занимать несколько секунд."), this);
	warning->setWordWrap(true);
	layout->addWidget(warning);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok
		| QDialogButtonBox::Cancel, this);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(group, &QButtonGroup::idClicked, this,
		[this](int) { updateDescription(); });
	updateDescription();
	resize(560, 360);
}

AuthKdfParams EncryptionParamsDialog::selectedParams() const {
	const int id = group->checkedId();
	if (id < 0) {
		return current;
	}
	return authKdfParams(static_cast<AuthKdfPreset>(id));
}

void EncryptionParamsDialog::updateDescription() {
	const int id = group->checkedId();
	if (id < 0) {
		return;
	}
	const auto preset = static_cast<AuthKdfPreset>(id);
	description->setText(authKdfPresetDescription(preset));
}
