#pragma once
#include <QString>
#include <QStringList>

/// Параметры запуска приложения, разобранные из командной строки.
///
/// Длинные имена параметров: `--theme`, `--application`,
/// `--system-hard-reset`, `--system-check-reset`. Короткие и упрощённые:
/// `-t`, `-a`, `-H`/`--hard-reset`, `-C`/`--check-reset`.
///
/// Параметры темы и приложения имеют наивысший приоритет: они перекрывают
/// значения профиля (`profiles/<имя>/appearance.yaml`), но не записываются
/// в него. Параметры сброса конфигурации — отдельное действие обслуживания:
/// приложение выполняет его и завершается, не создавая главное окно.
class LaunchOptions {
public:
	/// Что сделать с рабочей копией конфигурации при запуске.
	enum class SystemAction {
		None,
		CheckReset,
		HardReset,
	};

	LaunchOptions();

	/// Разбор аргументов командной строки вместе с именем исполняемого файла
	/// (как у QCoreApplication::arguments()).
	static LaunchOptions parse(const QStringList& arguments);

	/// Имя темы или приложения — это имя каталога, поэтому допускаются
	/// строчная латиница, цифры, подчёркивание и дефис.
	static bool isValidName(const QString& name);

	QString theme() const;
	QString application() const;
	SystemAction systemAction() const;
	bool helpRequested() const;

	/// false — аргументы некорректны; текст ошибки отдаёт error().
	bool isValid() const;
	QString error() const;
	QString helpText() const;

private:
	QString _theme;
	QString _application;
	SystemAction _systemAction = SystemAction::None;
	bool _helpRequested = false;
	QString _error;
	QString _helpText;
};
