#pragma once
#include "Libs/Engine/scripting/bootstrap/bootstrap_config.h"

#include <memory>

class Resources;
class Profile;

class BootstrapManager {
public:
	BootstrapManager(Resources* resources);
	virtual ~BootstrapManager();

	bool reload();

	/// Перекрыть тему из командной строки. Применяется после чтения профиля,
	/// поэтому действует независимо от настроек пользователя и не меняет
	/// appearance.yaml. Пустая строка — без перекрытия.
	void setThemeOverride(const QString& themeName);

	/// Перекрыть yaml-приложение из командной строки. Вьюпорт берётся из
	/// описания applications/<имя>/main.yaml. Пустая строка — без перекрытия.
	void setApplicationOverride(const QString& applicationName);

	/// Конфигурация, загруженная из bootstrap.yaml (тема и описываемое приложение).
	const BootstrapConfig::Config& config() const;

	/// Имя профиля, настройки которого применены (default для
	/// неавторизованного пользователя).
	QString profileName() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
