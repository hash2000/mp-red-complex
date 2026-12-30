#pragma once
#include <QtGlobal>
#include <QString>

/// Параметры Argon2id для защиты `auth.enc`.
struct AuthKdfParams {
	quint32 opsLimit = 2;
	quint32 memLimit = 64 * 1024 * 1024;

	bool isValid(QString* error = nullptr) const;
	bool operator==(const AuthKdfParams& other) const;
};

enum class AuthKdfPreset {
	Fast,
	Balanced,
	Maximum,
};

AuthKdfParams authKdfParams(AuthKdfPreset preset);
QString authKdfPresetName(AuthKdfPreset preset);
QString authKdfPresetTitle(AuthKdfPreset preset);
QString authKdfPresetDescription(AuthKdfPreset preset);
QString authKdfPresetApproxTime(AuthKdfPreset preset);
AuthKdfPreset authKdfPresetFor(const AuthKdfParams& params);
