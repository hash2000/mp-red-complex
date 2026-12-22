#include "Libs/BaseWidgets/editor/widgets/fold_theme.h"

#include <yaml-cpp/yaml.h>

#include <QDebug>
#include <QDir>
#include <QFile>

namespace {

QColor colorFromNode(const YAML::Node& node) {
	if (!node) {
		return {};
	}

	if (node.IsScalar()) {
		return QColor(QString::fromStdString(node.as<std::string>()));
	}
	if (!node.IsSequence() || node.size() < 3 || node.size() > 4) {
		return {};
	}

	const int red = node[0].as<int>();
	const int green = node[1].as<int>();
	const int blue = node[2].as<int>();
	const int alpha = node.size() == 4 ? node[3].as<int>() : 255;
	return QColor(qBound(0, red, 255), qBound(0, green, 255),
		qBound(0, blue, 255), qBound(0, alpha, 255));
}

void applyColor(const YAML::Node& root, const char* key, QColor& target) {
	const QColor color = colorFromNode(root[key]);
	if (color.isValid()) {
		target = color;
	}
}

} // namespace

FoldTheme::FoldTheme() = default;

const QString& FoldTheme::fileName() {
	static const QString value = QStringLiteral("fold.yaml");
	return value;
}

FoldTheme FoldTheme::loadFromThemeDirectory(const QString& themeDir) {
	return loadFromFile(QDir(themeDir).filePath(fileName()));
}

FoldTheme FoldTheme::loadFromFile(const QString& filePath) {
	FoldTheme theme;
	QFile file(filePath);
	if (!file.exists() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return theme;
	}

	const QByteArray contents = file.readAll();
	file.close();
	if (contents.trimmed().isEmpty()) {
		return theme;
	}

	YAML::Node root;
	try {
		root = YAML::Load(contents.toStdString());
	}
	catch (const YAML::Exception& error) {
		qWarning() << "FoldTheme: invalid YAML in" << filePath << ":"
			<< error.what();
		return theme;
	}

	const YAML::Node fold = root["fold"] ? root["fold"] : root;
	if (!fold.IsMap()) {
		qWarning() << "FoldTheme: fold must be a map:" << filePath;
		return theme;
	}

	applyColor(fold, "gutterBackground", theme._gutterBackground);
	applyColor(fold, "gutterBorder", theme._gutterBorder);
	applyColor(fold, "cursorMark", theme._cursorMark);
	applyColor(fold, "tokenMark", theme._tokenMark);
	applyColor(fold, "searchMark", theme._searchMark);
	applyColor(fold, "blockBackground", theme._blockBackground);
	applyColor(fold, "buttonBackground", theme._buttonBackground);
	applyColor(fold, "buttonBorder", theme._buttonBorder);
	applyColor(fold, "startBorder", theme._startBorder);
	applyColor(fold, "endBorder", theme._endBorder);
	applyColor(fold, "glyph", theme._glyph);
	applyColor(fold, "startGlyph", theme._startGlyph);
	applyColor(fold, "endGlyph", theme._endGlyph);
	applyColor(fold, "foldedBackground", theme._foldedBackground);
	applyColor(fold, "foldedBorder", theme._foldedBorder);
	applyColor(fold, "foldedGlyph", theme._foldedGlyph);
	return theme;
}

QColor FoldTheme::gutterBackground() const {
	return _gutterBackground;
}

QColor FoldTheme::gutterBorder() const {
	return _gutterBorder;
}

QColor FoldTheme::cursorMark() const {
	return _cursorMark;
}

QColor FoldTheme::tokenMark() const {
	return _tokenMark;
}

QColor FoldTheme::searchMark() const {
	return _searchMark;
}

QColor FoldTheme::blockBackground() const {
	return _blockBackground;
}

QColor FoldTheme::buttonBackground() const {
	return _buttonBackground;
}

QColor FoldTheme::buttonBorder() const {
	return _buttonBorder;
}

QColor FoldTheme::startBorder() const {
	return _startBorder;
}

QColor FoldTheme::endBorder() const {
	return _endBorder;
}

QColor FoldTheme::glyph() const {
	return _glyph;
}

QColor FoldTheme::startGlyph() const {
	return _startGlyph;
}

QColor FoldTheme::endGlyph() const {
	return _endGlyph;
}

QColor FoldTheme::foldedBackground() const {
	return _foldedBackground;
}

QColor FoldTheme::foldedBorder() const {
	return _foldedBorder;
}

QColor FoldTheme::foldedGlyph() const {
	return _foldedGlyph;
}

void FoldTheme::clear() {
	*this = FoldTheme();
}
