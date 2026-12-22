#include "Libs/Board/board_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

constexpr const char* kBoardSection = "board";
constexpr const char* kThemeFileName = "board.yaml";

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
		qWarning() << "BoardTheme: invalid color" << key << "in" << filePath;
	}
	catch (const std::exception& ex) {
		qWarning() << "BoardTheme: invalid color" << key << "in" << filePath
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
		qWarning() << "BoardTheme: invalid integer" << key << "in" << filePath
			<< ex.what();
		return fallback;
	}
}

} // namespace

BoardTheme BoardTheme::loadFromThemeDirectory(const QString& themeDir) {
	if (themeDir.isEmpty()) {
		return BoardTheme();
	}

	return loadFromFile(QDir(themeDir).filePath(QString::fromLatin1(kThemeFileName)));
}

BoardTheme BoardTheme::loadFromFile(const QString& filePath) {
	BoardTheme theme;
	if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
		return theme;
	}

	try {
		const auto root = YAML::LoadFile(filePath.toStdString());
		const auto board = root[kBoardSection];
		const auto section = board && board.IsMap() ? board : root;
		if (!section.IsMap()) {
			qWarning() << "BoardTheme: no board section in" << filePath;
			return theme;
		}

		theme.background = readColor(section["background"], theme.background,
			filePath, "background");
		theme.grid = readColor(section["grid"], theme.grid, filePath, "grid");
		theme.gridStrong = readColor(section["gridStrong"], theme.gridStrong,
			filePath, "gridStrong");
		theme.itemBorder = readColor(section["itemBorder"], theme.itemBorder,
			filePath, "itemBorder");
		theme.text = readColor(section["text"], theme.text, filePath, "text");
		theme.mutedText = readColor(section["mutedText"], theme.mutedText,
			filePath, "mutedText");
		theme.selection = readColor(section["selection"], theme.selection,
			filePath, "selection");
		theme.remoteLock = readColor(section["remoteLock"], theme.remoteLock,
			filePath, "remoteLock");
		theme.lockGlyph = readColor(section["lockGlyph"], theme.lockGlyph,
			filePath, "lockGlyph");
		theme.lockGlyphBackground = readColor(section["lockGlyphBackground"],
			theme.lockGlyphBackground, filePath, "lockGlyphBackground");
		theme.handleFill = readColor(section["handleFill"], theme.handleFill,
			filePath, "handleFill");
		theme.handleBorder = readColor(section["handleBorder"], theme.handleBorder,
			filePath, "handleBorder");
		theme.connection = readColor(section["connection"], theme.connection,
			filePath, "connection");
		theme.connectionPreview = readColor(section["connectionPreview"],
			theme.connectionPreview, filePath, "connectionPreview");
		theme.cardBackground = readColor(section["cardBackground"],
			theme.cardBackground, filePath, "cardBackground");

		theme.shadow = readColor(section["shadow"], theme.shadow, filePath, "shadow");
		const int shadowAlpha = readInt(section["shadowAlpha"], theme.shadow.alpha(),
			filePath, "shadowAlpha");
		theme.shadow.setAlpha(qBound(0, shadowAlpha, 255));

		theme.rubberBandFill = readColor(section["rubberBandFill"],
			theme.rubberBandFill, filePath, "rubberBandFill");
		const int rubberBandAlpha = readInt(section["rubberBandAlpha"],
			theme.rubberBandFill.alpha(), filePath, "rubberBandAlpha");
		theme.rubberBandFill.setAlpha(qBound(0, rubberBandAlpha, 255));
	}
	catch (const std::exception& ex) {
		qWarning() << "BoardTheme: failed to load" << filePath << ex.what();
		theme = BoardTheme();
	}

	return theme;
}

QColor boardContrastText(const QColor& background, const QColor& fallback,
	const QColor& boardBackground) {
	if (!background.isValid() || background.alpha() == 0) {
		return fallback;
	}

	QColor composited = background;
	if (background.alpha() < 255) {
		const qreal alpha = background.alphaF();
		composited.setRgbF(
			background.redF() * alpha + boardBackground.redF() * (1.0 - alpha),
			background.greenF() * alpha + boardBackground.greenF() * (1.0 - alpha),
			background.blueF() * alpha + boardBackground.blueF() * (1.0 - alpha));
	}

	const qreal luminance = 0.2126 * composited.redF()
		+ 0.7152 * composited.greenF()
		+ 0.0722 * composited.blueF();
	return luminance > 0.55
		? QColor(27, 31, 36)
		: QColor(230, 233, 238);
}
