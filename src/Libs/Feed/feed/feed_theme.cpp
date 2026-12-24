#include "Libs/Feed/feed/feed_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

constexpr const char* kSection = "feed";
constexpr const char* kThemeFileName = "feed.yaml";

QColor readColor(const YAML::Node& node, const QColor& fallback,
	const QString& filePath, const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		const QColor color(QString::fromStdString(node.as<std::string>()));
		if (color.isValid()) {
			return color;
		}
		qWarning() << "FeedTheme: invalid color" << key << "in" << filePath;
	}
	catch (const std::exception& ex) {
		qWarning() << "FeedTheme: invalid color" << key << "in" << filePath
			<< ex.what();
	}
	return fallback;
}

int readInt(const YAML::Node& node, int fallback, const QString& filePath,
	const char* key) {
	if (!node) {
		return fallback;
	}

	try {
		return node.as<int>();
	}
	catch (const std::exception& ex) {
		qWarning() << "FeedTheme: invalid integer" << key << "in" << filePath
			<< ex.what();
		return fallback;
	}
}

QFont readFont(const YAML::Node& node, const QFont& fallback) {
	if (!node || !node.IsMap()) {
		return fallback;
	}

	QFont font = fallback;
	if (node["family"]) {
		font.setFamily(QString::fromStdString(node["family"].as<std::string>()));
	}
	if (node["size"]) {
		font.setPointSize(node["size"].as<int>());
	}
	return font;
}

} // namespace

Feed::Theme Feed::Theme::loadFromThemeDirectory(const QString& themeDir) {
	if (themeDir.isEmpty()) {
		return Theme();
	}

	return loadFromFile(QDir(themeDir).filePath(
		QString::fromLatin1(kThemeFileName)));
}

Feed::Theme Feed::Theme::loadFromFile(const QString& filePath) {
	Theme theme;
	theme.textFont.setPointSize(10);
	// Моноширинный шрифт берём у системы: код и таблицы выравниваются по нему.
	theme.codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	theme.codeFont.setPointSize(10);

	if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
		return theme;
	}

	try {
		const auto root = YAML::LoadFile(filePath.toStdString());
		const auto section = root[kSection];
		if (!section || !section.IsMap()) {
			qWarning() << "FeedTheme: no feed section in" << filePath;
			return theme;
		}

		const auto colors = section["colors"];
		theme.background = readColor(colors["background"], theme.background,
			filePath, "background");
		theme.text = readColor(colors["text"], theme.text, filePath, "text");
		theme.mutedText = readColor(colors["mutedText"], theme.mutedText,
			filePath, "mutedText");
		theme.border = readColor(colors["border"], theme.border, filePath, "border");
		theme.accent = readColor(colors["accent"], theme.accent, filePath, "accent");
		theme.codeBackground = readColor(colors["codeBackground"],
			theme.codeBackground, filePath, "codeBackground");
		theme.tableHeaderBackground = readColor(colors["tableHeaderBackground"],
			theme.tableHeaderBackground, filePath, "tableHeaderBackground");
		theme.tableGrid = readColor(colors["tableGrid"], theme.tableGrid,
			filePath, "tableGrid");
		theme.selection = readColor(colors["selection"], theme.selection,
			filePath, "selection");
		theme.listMarker = readColor(colors["listMarker"], theme.listMarker,
			filePath, "listMarker");
		theme.checked = readColor(colors["checked"], theme.checked, filePath, "checked");

		theme.textFont = readFont(section["textFont"], theme.textFont);
		theme.codeFont = readFont(section["codeFont"], theme.codeFont);

		theme.cardSpacing = readInt(section["metrics"]["cardSpacing"],
			theme.cardSpacing, filePath, "cardSpacing");
	}
	catch (const std::exception& ex) {
		qWarning() << "FeedTheme: cannot read" << filePath << ex.what();
		return Theme();
	}

	return theme;
}
