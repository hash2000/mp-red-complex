#include "Libs/Engine/themes/reading_layout_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

const QString kThemeFileName = QStringLiteral("reading.yaml");
const char* kContentKey = "content";

/// Отступ из секции `content`: целое неотрицательное число. false — ключа
/// нет или значение некорректно, тогда действует умолчание.
bool readMargin(const YAML::Node& content, const char* key, int& value,
	const QString& filePath) {
	const auto node = content[key];
	if (!node) {
		return false;
	}

	try {
		const int parsed = node.as<int>();
		if (parsed < 0) {
			qWarning() << "ReadingLayoutTheme: negative margin" << key << "in" << filePath;
			return false;
		}

		value = parsed;
		return true;
	}
	catch (const std::exception& ex) {
		qWarning() << "ReadingLayoutTheme: invalid margin" << key << "in" << filePath
			<< ex.what();
		return false;
	}
}

} // namespace

const QString& ReadingLayoutTheme::fileName() {
	return kThemeFileName;
}

QMargins ReadingLayoutTheme::defaultContentMargins() {
	return QMargins(24, 16, 24, 16);
}

ReadingLayoutTheme ReadingLayoutTheme::loadFromThemeDirectory(const QString& themeDir) {
	if (themeDir.isEmpty()) {
		return ReadingLayoutTheme();
	}

	return loadFromFile(QDir(themeDir).filePath(kThemeFileName));
}

ReadingLayoutTheme ReadingLayoutTheme::loadFromFile(const QString& filePath) {
	ReadingLayoutTheme theme;
	if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
		return theme;
	}

	try {
		const auto root = YAML::LoadFile(filePath.toStdString());
		const auto content = root[kContentKey];
		if (!content || !content.IsMap()) {
			qWarning() << "ReadingLayoutTheme: no 'content' section in" << filePath;
			return theme;
		}

		const auto defaults = defaultContentMargins();
		int top = defaults.top();
		int right = defaults.right();
		int bottom = defaults.bottom();
		int left = defaults.left();
		const bool hasTop = readMargin(content, "top", top, filePath);
		const bool hasRight = readMargin(content, "right", right, filePath);
		const bool hasBottom = readMargin(content, "bottom", bottom, filePath);
		const bool hasLeft = readMargin(content, "left", left, filePath);

		theme._contentMargins = QMargins(left, top, right, bottom);
		theme._hasContentMargins = hasTop || hasRight || hasBottom || hasLeft;
	}
	catch (const std::exception& ex) {
		qWarning() << "ReadingLayoutTheme: failed to load" << filePath << ex.what();
		theme.clear();
	}

	return theme;
}

QMargins ReadingLayoutTheme::contentMargins() const {
	return _contentMargins;
}

bool ReadingLayoutTheme::isEmpty() const {
	return !_hasContentMargins;
}

void ReadingLayoutTheme::clear() {
	_contentMargins = defaultContentMargins();
	_hasContentMargins = false;
}
