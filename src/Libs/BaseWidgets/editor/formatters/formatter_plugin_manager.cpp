#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin.h"
#include "Libs/BaseWidgets/editor/formatters/plugins/external_cli_formatter.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/Resources/resources.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <optional>
#include <vector>

namespace {

/// Программа форматтера, аргументы перед аргументами языка и источник, из
/// которого программа взята (нужен только для диагностики в журнале).
struct FormatterLaunch {
	QString program;
	QStringList leadingArguments;
	QString origin;
};

/// Node для запуска скрипта: входящий в профиль, иначе — из PATH по имени.
QString nodeProgram(const std::optional<QDir>& toolsDirectory) {
	if (toolsDirectory) {
		const QString bundled = toolsDirectory->filePath(QStringLiteral("bin/node/node.exe"));
		if (QFileInfo::exists(bundled)) {
			return bundled;
		}
	}

	return QStringLiteral("node");
}

/// Программа из переменных конфигурации: `Executable` задаёт программу,
/// `Script` — скрипт, который она запускает. Если задан только скрипт,
/// программа берётся из профиля или из PATH.
std::optional<FormatterLaunch> configuredLaunch(Resources* resources,
	const std::optional<QDir>& toolsDirectory) {
	const QString executable = resources->Variables.get(
		"Resources.Tools.Formatter.Executable", "").toString();
	const QString script = resources->Variables.get(
		"Resources.Tools.Formatter.Script", "").toString();

	if (executable.isEmpty() && script.isEmpty()) {
		return std::nullopt;
	}

	FormatterLaunch launch;
	launch.program = executable.isEmpty() ? nodeProgram(toolsDirectory) : executable;
	if (!script.isEmpty()) {
		launch.leadingArguments << script;
	}
	launch.origin = QStringLiteral("Resources.Tools.Formatter");
	return launch;
}

/// Prettier, входящий в профиль: `tools/bin/node` вместе с установленным
/// рядом `node_modules`. Проверяются только эти два фиксированных пути:
/// каталоги не просматриваются, запуск не похож на поиск файлов.
std::optional<FormatterLaunch> bundledLaunch(const std::optional<QDir>& toolsDirectory) {
	if (!toolsDirectory) {
		return std::nullopt;
	}

	const QString node = toolsDirectory->filePath(QStringLiteral("bin/node/node.exe"));
	const QString script = toolsDirectory->filePath(
		QStringLiteral("bin/node/node_modules/prettier/bin/prettier.cjs"));
	if (!QFileInfo::exists(node) || !QFileInfo::exists(script)) {
		return std::nullopt;
	}

	FormatterLaunch launch;
	launch.program = node;
	launch.leadingArguments << script;
	launch.origin = QStringLiteral("tools/bin/node");
	return launch;
}

/// Prettier из системы: программа запускается по имени, поэтому PATH и
/// расширения (`.exe`, `.cmd`) разрешает сам процесс при запуске — ровно так
/// же, как это делает консоль. На Windows пакетный файл запускает командная
/// строка (см. `ExternalCliFormatterPlugin`).
FormatterLaunch systemLaunch() {
	FormatterLaunch launch;
	launch.program = QStringLiteral("prettier");
	launch.origin = QStringLiteral("PATH");
	return launch;
}

} // namespace

class FormatterPluginManager::Private {
public:
	Private(FormatterPluginManager* parent) : q(parent) {}
	FormatterPluginManager* q;

	std::vector<std::unique_ptr<FormatterPlugin>> plugins;
	std::map<QString, FormatterPlugin*> typesToPlugin;
};

FormatterPluginManager::FormatterPluginManager(Resources* resources)
	: d(std::make_unique<Private>(this)) {
	const auto toolsPath = resources->Directories.get("path.tools");
	const QDir toolsDirectory = toolsPath ? toolsPath.value() : QDir();

	// Программа форматтера выбирается один раз при создании менеджера, без
	// просмотра каталогов:
	// 1. переменные конфигурации (`Resources.Tools.Formatter.*`);
	// 2. prettier, входящий в профиль (`tools/bin/node`);
	// 3. prettier из системы (`PATH` — его разрешает сам запуск).
	FormatterLaunch launch;
	if (const auto configured = configuredLaunch(resources, toolsPath)) {
		launch = *configured;
	}
	else if (const auto bundled = bundledLaunch(toolsPath)) {
		launch = *bundled;
	}
	else {
		launch = systemLaunch();
	}

	qInfo() << "FormatterPluginManager: formatter program:" << launch.program
		<< launch.leadingArguments << "source:" << launch.origin;

	const auto formattersVariable = resources->Variables.get("Resources.Tools.Formatters.Path", "").toString();
	const auto formattersPath = formattersVariable.isEmpty() ? toolsDirectory : QDir(formattersVariable);

	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/css", launch.program, QMap<QString, QString>
		{
			{ "--parser", "css" },
			{	"--stdin-filepath", formattersPath.filePath("formatters/css/unsaved.css") },
		}, launch.leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/html", launch.program, QMap<QString, QString>
		{
			{ "--parser", "html" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/html/unsaved.html") },
		}, launch.leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("application/json", launch.program, QMap<QString, QString>
		{
			{ "--parser", "json" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/json/unsaved.json") },
		}, launch.leadingArguments));
	// Имена парсеров соответствуют prettier 3: `js` и `md` там отсутствуют,
	// из-за чего форматирование JavaScript и Markdown молча не запускалось.
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("application/javascript", launch.program, QMap<QString, QString>
		{
			{ "--parser", "babel" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/js/unsaved.js") },
		}, launch.leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/markdown", launch.program, QMap<QString, QString>
		{
			{ "--parser", "markdown" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/markdown/unsaved.md") },
		}, launch.leadingArguments));
}

FormatterPluginManager::~FormatterPluginManager() = default;

void FormatterPluginManager::registerPlugin(std::unique_ptr<FormatterPlugin> plugin) {
	d->typesToPlugin[plugin->mimeType().toLower()] = plugin.get();
	d->plugins.push_back(std::move(plugin));
}

FormatterPlugin* FormatterPluginManager::formatter(const LanguageInfo& lang) const {
	auto it = d->typesToPlugin.find(lang.mimeType);
	return it != d->typesToPlugin.end() ? it->second : nullptr;
}
