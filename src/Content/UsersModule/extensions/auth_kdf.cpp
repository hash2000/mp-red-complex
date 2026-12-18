#include "Content/UsersModule/extensions/auth_kdf.h"

#include <sodium.h>

bool AuthKdfParams::isValid(QString* error) const {
	if (opsLimit < 1 || opsLimit > 16) {
		if (error) {
			*error = QStringLiteral("Недопустимое число проходов Argon2id.");
		}
		return false;
	}
	if (memLimit < 8 * 1024 * 1024
		|| memLimit > crypto_pwhash_MEMLIMIT_SENSITIVE) {
		if (error) {
			*error = QStringLiteral("Недопустимый объём памяти Argon2id.");
		}
		return false;
	}
	return true;
}

bool AuthKdfParams::operator==(const AuthKdfParams& other) const {
	return opsLimit == other.opsLimit && memLimit == other.memLimit;
}

AuthKdfParams authKdfParams(AuthKdfPreset preset) {
	switch (preset) {
	case AuthKdfPreset::Fast:
		return { crypto_pwhash_OPSLIMIT_INTERACTIVE,
			crypto_pwhash_MEMLIMIT_INTERACTIVE };
	case AuthKdfPreset::Balanced:
		return { crypto_pwhash_OPSLIMIT_MODERATE,
			crypto_pwhash_MEMLIMIT_MODERATE };
	case AuthKdfPreset::Maximum:
		return { crypto_pwhash_OPSLIMIT_SENSITIVE,
			crypto_pwhash_MEMLIMIT_SENSITIVE };
	}
	return { crypto_pwhash_OPSLIMIT_INTERACTIVE,
		crypto_pwhash_MEMLIMIT_INTERACTIVE };
}

QString authKdfPresetName(AuthKdfPreset preset) {
	switch (preset) {
	case AuthKdfPreset::Fast:
		return QStringLiteral("fast");
	case AuthKdfPreset::Balanced:
		return QStringLiteral("balanced");
	case AuthKdfPreset::Maximum:
		return QStringLiteral("maximum");
	}
	return QStringLiteral("fast");
}

QString authKdfPresetTitle(AuthKdfPreset preset) {
	switch (preset) {
	case AuthKdfPreset::Fast:
		return QStringLiteral("Быстрый вход");
	case AuthKdfPreset::Balanced:
		return QStringLiteral("Сбалансированный");
	case AuthKdfPreset::Maximum:
		return QStringLiteral("Максимальная защита");
	}
	return {};
}

QString authKdfPresetDescription(AuthKdfPreset preset) {
	switch (preset) {
	case AuthKdfPreset::Fast:
		return QStringLiteral(
			"64 МиБ памяти, 2 прохода. Вход почти мгновенный. Подходит, "
			"если устройство личное и пароль достаточно длинный.");
	case AuthKdfPreset::Balanced:
		return QStringLiteral(
			"256 МиБ памяти, 3 прохода. Заметно сложнее подбирать пароль "
			"офлайн, вход обычно меньше секунды.");
	case AuthKdfPreset::Maximum:
		return QStringLiteral(
			"1 ГиБ памяти, 4 прохода. Максимальная стойкость к подбору, "
			"но вход может занимать несколько секунд и требует много RAM.");
	}
	return {};
}

QString authKdfPresetApproxTime(AuthKdfPreset preset) {
	switch (preset) {
	case AuthKdfPreset::Fast:
		return QStringLiteral("≈ 0,1–0,3 с");
	case AuthKdfPreset::Balanced:
		return QStringLiteral("≈ 0,5–1,5 с");
	case AuthKdfPreset::Maximum:
		return QStringLiteral("≈ 2–5 с");
	}
	return {};
}

AuthKdfPreset authKdfPresetFor(const AuthKdfParams& params) {
	if (params == authKdfParams(AuthKdfPreset::Maximum)) {
		return AuthKdfPreset::Maximum;
	}
	if (params == authKdfParams(AuthKdfPreset::Balanced)) {
		return AuthKdfPreset::Balanced;
	}
	return AuthKdfPreset::Fast;
}
