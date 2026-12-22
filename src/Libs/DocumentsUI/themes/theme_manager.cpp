#include "Libs/DocumentsUI/themes/theme_manager.h"
#include <yaml-cpp/yaml.h>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QDebug>

ThemeManager::ThemeManager(const QString& themePath)
	: _themeDir(themePath) {
	QDir dir(_themeDir);
	if (!dir.exists()) {
		throw std::runtime_error("Theme directory does not exist: " + themePath.toStdString());
	}
}

QString ThemeManager::getPaletteFilePath() const {
	return _themeDir + "/palette.yaml";
}

QByteArray ThemeManager::loadStylesheet() {
	QString indexPath = _themeDir + "/stylesheets/index.yaml";

	QFile indexFile(indexPath);
	if (!indexFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
		qWarning() << "No stylesheet index found at:" << indexPath;
		return { };
	}

	YAML::Node root = YAML::Load(indexFile.readAll().toStdString());

	if (!root["items"]) {
		return { };
	}

	QByteArray fullSheet;
	QTextStream out(&fullSheet);

	for (const auto& item : root["items"]) {
		std::string styleName = item.as<std::string>();
		QString fullPath = _themeDir + "/stylesheets/"
			+ QString::fromStdString(styleName) + ".qss";

		QFile qssFile(fullPath);
		// Часть модулей хранит стили как .css (например, HTML-стили консоли),
		// остальные — как .qss. Индекс задаёт базовое имя, расширение выбираем
		// здесь, чтобы новый файл не терялся молча.
		if (!qssFile.exists()) {
			fullPath = _themeDir + "/stylesheets/"
				+ QString::fromStdString(styleName) + ".css";
			qssFile.setFileName(fullPath);
		}
		if (qssFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
			out << "\n/* Included: " << QFileInfo(qssFile).fileName() << " */\n";
			out << qssFile.readAll();
			out << "\n";
		}
		else {
			qWarning() << "Could not open stylesheet file:" << fullPath;
		}
	}

	out.flush();
	return fullSheet;
}

Qt::ColorScheme ThemeManager::getColorScheme(const QString& themeName) {
	if (themeName == "dark") return Qt::ColorScheme::Dark;
	if (themeName == "light") return Qt::ColorScheme::Light;

	return Qt::ColorScheme::Dark;
}
