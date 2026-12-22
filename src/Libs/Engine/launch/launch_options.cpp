#include "Libs/Engine/launch/launch_options.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QRegularExpression>

namespace {

const QString kThemeOption = QStringLiteral("theme");
const QString kApplicationOption = QStringLiteral("application");
const QString kCommandOption = QStringLiteral("command");
const QString kHardResetOption = QStringLiteral("system-hard-reset");
const QString kCheckResetOption = QStringLiteral("system-check-reset");

/// Старые сборки запускали обновление конфигурации через RedComplex.cmd
/// /update-config. Сохраняем этот аргумент как синоним check reset, чтобы
/// привычная команда продолжала работать.
QStringList normalizedArguments(const QStringList& arguments) {
	QStringList result = arguments;
	for (auto& argument : result) {
		if (argument.compare(QStringLiteral("/update-config"), Qt::CaseInsensitive) == 0) {
			argument = QStringLiteral("--") + kCheckResetOption;
		}
	}

	return result;
}

bool isValidDirectoryName(const QString& name) {
	static const QRegularExpression pattern(QStringLiteral("^[a-z0-9][a-z0-9_-]*$"));
	return pattern.match(name).hasMatch();
}

QString normalizeName(const QString& value) {
	return value.trimmed().toLower();
}

} // namespace

LaunchOptions::LaunchOptions() = default;

LaunchOptions LaunchOptions::parse(const QStringList& arguments) {
	LaunchOptions result;

	QCommandLineParser parser;
	parser.setApplicationDescription(QStringLiteral(
		"RedComplex — multiapp: тема, yaml-приложение и обслуживание конфигурации."));

	const auto helpOption = parser.addHelpOption();

	const QCommandLineOption themeOption(
		QStringList{ QStringLiteral("t"), kThemeOption },
		QStringLiteral("Тема оформления: каталог assets/themes/<имя>. "
			"Перекрывает тему профиля, но не изменяет её."),
		QStringLiteral("имя"));
	const QCommandLineOption applicationOption(
		QStringList{ QStringLiteral("a"), kApplicationOption },
		QStringLiteral("Yaml-приложение: applications/<имя>/main.yaml. "
			"Перекрывает приложение профиля, но не изменяет его."),
		QStringLiteral("имя"));
	const QCommandLineOption hardResetOption(
		QStringList{ QStringLiteral("H"), kHardResetOption, QStringLiteral("hard-reset") },
		QStringLiteral("Полностью обновить рабочую конфигурацию из Configurations: "
			"текущая конфигурация архивируется, лишние файлы удаляются. "
			"Версии не сравниваются, приложение не запускается."));
	const QCommandLineOption checkResetOption(
		QStringList{ QStringLiteral("C"), kCheckResetOption, QStringLiteral("check-reset") },
		QStringLiteral("Обновить рабочую конфигурацию без удаления: копируются только "
			"файлы, которые есть в Configurations. Приложение не запускается."));
	const QCommandLineOption commandOption(
		QStringList{ QStringLiteral("c"), kCommandOption },
		QStringLiteral("Выполнить команду консоли после построения оболочки, например "
			"\"diag action=status\". Приложение продолжает работать: режим нужен "
			"для автоматизации и проверок в CI."),
		QStringLiteral("текст"));

	parser.addOptions({ themeOption, applicationOption, hardResetOption, checkResetOption,
		commandOption });

	if (!parser.parse(normalizedArguments(arguments))) {
		result._error = parser.errorText();
		return result;
	}

	result._helpText = parser.helpText();
	result._helpRequested = parser.isSet(helpOption);
	if (result._helpRequested) {
		return result;
	}

	const auto positional = parser.positionalArguments();
	if (!positional.isEmpty()) {
		result._error = QStringLiteral("Лишние аргументы: %1")
			.arg(positional.join(QLatin1Char(' ')));
		return result;
	}

	const bool hardReset = parser.isSet(hardResetOption);
	const bool checkReset = parser.isSet(checkResetOption);
	if (hardReset && checkReset) {
		result._error = QStringLiteral(
			"Параметры --system-hard-reset и --system-check-reset несовместимы.");
		return result;
	}

	if (hardReset) {
		result._systemAction = SystemAction::HardReset;
	}
	else if (checkReset) {
		result._systemAction = SystemAction::CheckReset;
	}

	if (parser.isSet(themeOption)) {
		result._theme = normalizeName(parser.value(themeOption));
		if (!isValidName(result._theme)) {
			result._error = QStringLiteral("Некорректное имя темы: «%1». "
				"Допускаются строчная латиница, цифры, подчёркивание и дефис.")
				.arg(parser.value(themeOption));
			return result;
		}
	}

	if (parser.isSet(applicationOption)) {
		result._application = normalizeName(parser.value(applicationOption));
		if (!isValidName(result._application)) {
			result._error = QStringLiteral("Некорректное имя приложения: «%1». "
				"Допускаются строчная латиница, цифры, подчёркивание и дефис.")
				.arg(parser.value(applicationOption));
			return result;
		}
	}

	if (parser.isSet(commandOption)) {
		result._command = parser.value(commandOption).trimmed();
		if (result._command.isEmpty()) {
			result._error = QStringLiteral("Пустая команда в параметре --command.");
			return result;
		}
	}

	return result;
}

bool LaunchOptions::isValidName(const QString& name) {
	return isValidDirectoryName(name);
}

QString LaunchOptions::theme() const {
	return _theme;
}

QString LaunchOptions::application() const {
	return _application;
}

QString LaunchOptions::command() const {
	return _command;
}

LaunchOptions::SystemAction LaunchOptions::systemAction() const {
	return _systemAction;
}

bool LaunchOptions::helpRequested() const {
	return _helpRequested;
}

bool LaunchOptions::isValid() const {
	return _error.isEmpty();
}

QString LaunchOptions::error() const {
	return _error;
}

QString LaunchOptions::helpText() const {
	return _helpText;
}
