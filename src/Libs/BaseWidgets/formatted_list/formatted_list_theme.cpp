#include "Libs/BaseWidgets/formatted_list/formatted_list_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

constexpr const char* kSection = "formatted_list";
constexpr const char* kThemeFileName = "formatted_list.yaml";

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
		qWarning() << "FormattedListTheme: invalid color" << key << "in" << filePath;
	}
	catch (const std::exception& ex) {
		qWarning() << "FormattedListTheme: invalid color" << key << "in"
			<< filePath << ex.what();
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
		qWarning() << "FormattedListTheme: invalid integer" << key << "in"
			<< filePath << ex.what();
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

FormattedListTheme FormattedListTheme::loadFromThemeDirectory(
	const QString& themeDir) {
	if (themeDir.isEmpty()) {
		return FormattedListTheme();
	}

	return loadFromFile(QDir(themeDir).filePath(
		QString::fromLatin1(kThemeFileName)));
}

FormattedListTheme FormattedListTheme::loadFromFile(const QString& filePath) {
	FormattedListTheme theme;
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
			qWarning() << "FormattedListTheme: no formatted_list section in"
				<< filePath;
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
		theme.headerText = readColor(colors["headerText"], theme.headerText,
			filePath, "headerText");
		theme.selection = readColor(colors["selection"], theme.selection,
			filePath, "selection");
		theme.listMarker = readColor(colors["listMarker"], theme.listMarker,
			filePath, "listMarker");
		theme.checked = readColor(colors["checked"], theme.checked, filePath, "checked");

		theme.textFont = readFont(section["textFont"], theme.textFont);
		theme.codeFont = readFont(section["codeFont"], theme.codeFont);

		const auto metrics = section["metrics"];
		theme.itemPadding = readInt(metrics["itemPadding"], theme.itemPadding,
			filePath, "itemPadding");
		theme.blockSpacing = readInt(metrics["blockSpacing"], theme.blockSpacing,
			filePath, "blockSpacing");
	}
	catch (const std::exception& ex) {
		qWarning() << "FormattedListTheme: cannot read" << filePath << ex.what();
		return FormattedListTheme();
	}

	return theme;
}
