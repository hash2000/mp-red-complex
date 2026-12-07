#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin.h"
#include "Libs/BaseWidgets/editor/formatters/plugins/external_cli_formatter.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/Resources/resources.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <vector>

namespace {

/// Каталоги, где может лежать локально установленный prettier: каталог
/// приложения и текущий каталог вместе со всеми родителями. Так находится
/// `node_modules/prettier` рядом с проектом или в корне репозитория.
QStringList localSearchRoots() {
	QStringList roots;
	const auto appendWithParents = [&roots](const QString& start) {
		QDir directory(start);
		while (directory.isAbsolute() && !directory.path().isEmpty()) {
			if (!roots.contains(directory.absolutePath())) {
				roots.append(directory.absolutePath());
			}
			if (!directory.cdUp()) {
				break;
			}
		}
	};

	appendWithParents(QCoreApplication::applicationDirPath());
	appendWithParents(QDir::currentPath());
	return roots;
}

/// Найти скрипт prettier в локальном `node_modules`.
QString findLocalPrettierScript() {
	static const QStringList candidates = {
		QStringLiteral("node_modules/prettier/bin/prettier.cjs"),
		QStringLiteral("node_modules/prettier/bin-prettier.js"),
		QStringLiteral("node_modules/prettier/index.cjs"),
	};

	for (const QString& root : localSearchRoots()) {
		for (const QString& candidate : candidates) {
			const QString path = QDir(root).filePath(candidate);
			if (QFileInfo::exists(path)) {
				return path;
			}
		}
	}

	return QString();
}

/// Локальный исполняемый файл prettier (`node_modules/.bin` или PATH).
QString findLocalPrettierProgram() {
	for (const QString& root : localSearchRoots()) {
		const QString binDirectory = QDir(root).filePath(QStringLiteral("node_modules/.bin"));
		const QStringList names = {
			QStringLiteral("prettier.cmd"),
			QStringLiteral("prettier.exe"),
			QStringLiteral("prettier"),
		};
		for (const QString& name : names) {
			const QString path = QDir(binDirectory).filePath(name);
			if (QFileInfo::exists(path)) {
				return path;
			}
		}
	}

	return QStandardPaths::findExecutable(QStringLiteral("prettier"));
}

/// Node для запуска скрипта prettier: входящий в профиль, затем локальный.
QString findNodeProgram(const QDir& toolsDirectory) {
	const QString bundled = toolsDirectory.filePath(QStringLiteral("bin/node/node.exe"));
	if (QFileInfo::exists(bundled)) {
		return bundled;
	}

	return QStandardPaths::findExecutable(QStringLiteral("node"));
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

	// Приоритет источников prettier:
	// 1. переменные конфигурации (`Resources.Tools.Formatter.*`);
	// 2. входящий в профиль tools/node;
	// 3. локальная установка (`node_modules` рядом с приложением/проектом
	//    или prettier в PATH).
	const QString configuredExecutable = resources->Variables.get(
		"Resources.Tools.Formatter.Executable", "").toString();
	const QString configuredScript = resources->Variables.get(
		"Resources.Tools.Formatter.Script", "").toString();

	QString executablePath = configuredExecutable;
	QString scriptPath = configuredScript;
	bool explicitConfiguration = !configuredExecutable.isEmpty()
		|| !configuredScript.isEmpty();

	if (!explicitConfiguration) {
		const QString toolsNode = toolsDirectory.filePath(
			QStringLiteral("bin/node/node.exe"));
		const QString toolsScript = toolsDirectory.filePath(
			QStringLiteral("bin/node/node_modules/prettier/bin/prettier.cjs"));
		if (QFileInfo::exists(toolsNode) && QFileInfo::exists(toolsScript)) {
			executablePath = toolsNode;
			scriptPath = toolsScript;
		}
		else {
			// Локальный prettier: сначала скрипт с node, затем готовый
			// исполняемый файл из `node_modules/.bin` или PATH.
			const QString localScript = findLocalPrettierScript();
			const QString nodeProgram = findNodeProgram(toolsDirectory);
			if (!localScript.isEmpty() && !nodeProgram.isEmpty()) {
				executablePath = nodeProgram;
				scriptPath = localScript;
			}
			else {
				executablePath = findLocalPrettierProgram();
			}
		}
	}

	// Конфигурация может задать только скрипт: тогда запускаем его тем node,
	// который найдётся в профиле или в PATH.
	if (executablePath.isEmpty() && !scriptPath.isEmpty()) {
		executablePath = findNodeProgram(toolsDirectory);
	}

	const auto formattersVariable = resources->Variables.get("Resources.Tools.Formatters.Path", "").toString();
	const auto formattersPath = formattersVariable.isEmpty() ? toolsDirectory : QDir(formattersVariable);

	QStringList leadingArguments;
	if (QFileInfo::exists(scriptPath)) {
		leadingArguments << scriptPath;
	}

	const bool executableExists = QFileInfo::exists(executablePath)
		|| !QStandardPaths::findExecutable(executablePath).isEmpty();
	if (!executableExists) {
		qWarning() << "FormatterPluginManager: formatter executable is not found:" << executablePath
			<< "script:" << scriptPath;
	}

	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/css", executablePath, QMap<QString, QString>
		{
			{ "--parser", "css" },
			{	"--stdin-filepath", formattersPath.filePath("formatters/css/unsaved.css") },
		}, leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/html", executablePath, QMap<QString, QString>
		{
			{ "--parser", "html" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/html/unsaved.html") },
		}, leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("application/json", executablePath, QMap<QString, QString>
		{
			{ "--parser", "json" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/json/unsaved.json") },
		}, leadingArguments));
	// Имена парсеров соответствуют prettier 3: `js` и `md` там отсутствуют,
	// из-за чего форматирование JavaScript и Markdown молча не запускалось.
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("application/javascript", executablePath, QMap<QString, QString>
		{
			{ "--parser", "babel" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/js/unsaved.js") },
		}, leadingArguments));
	registerPlugin(std::make_unique<ExternalCliFormatterPlugin>("text/markdown", executablePath, QMap<QString, QString>
		{
			{ "--parser", "markdown" },
			{ "--stdin-filepath", formattersPath.filePath("formatters/markdown/unsaved.md") },
		}, leadingArguments));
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
