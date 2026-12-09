#include "Libs/DocumentsUI/themes/reading_layout_theme.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <yaml-cpp/yaml.h>

#include <exception>

namespace {

const QString kThemeFileName = QStringLiteral("reading.yaml");
const char* kContentKey = "content";
const char* kMaxWidthKey = "maxWidth";
constexpr int kDefaultContentMaxWidth = 800;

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

/// Максимальная ширина колонки: целое положительное число. false — ключа
/// нет или значение некорректно, тогда действует умолчание.
bool readMaxWidth(const YAML::Node& content, int& value, const QString& filePath) {
	const auto node = content[kMaxWidthKey];
	if (!node) {
		return false;
	}

	try {
		const int parsed = node.as<int>();
		if (parsed <= 0) {
			qWarning() << "ReadingLayoutTheme: invalid maxWidth in" << filePath;
			return false;
		}

		value = parsed;
		return true;
	}
	catch (const std::exception& ex) {
		qWarning() << "ReadingLayoutTheme: invalid maxWidth in" << filePath << ex.what();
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

int ReadingLayoutTheme::defaultContentMaxWidth() {
	return kDefaultContentMaxWidth;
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

		int maxWidth = defaultContentMaxWidth();
		const bool hasMaxWidth = readMaxWidth(content, maxWidth, filePath);

		theme._contentMargins = QMargins(left, top, right, bottom);
		theme._contentMaxWidth = maxWidth;
		theme._hasContentMargins = hasTop || hasRight || hasBottom || hasLeft;
		theme._hasContentMaxWidth = hasMaxWidth;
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

int ReadingLayoutTheme::contentMaxWidth() const {
	return _contentMaxWidth;
}

bool ReadingLayoutTheme::isEmpty() const {
	return !_hasContentMargins && !_hasContentMaxWidth;
}

void ReadingLayoutTheme::clear() {
	_contentMargins = defaultContentMargins();
	_contentMaxWidth = defaultContentMaxWidth();
	_hasContentMargins = false;
	_hasContentMaxWidth = false;
}
