#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"

#include <yaml-cpp/yaml.h>

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace {

/// Читает стиль текста: цвета, начертание, размер и шрифт.
QTextCharFormat parseFormat(const YAML::Node& node) {
	QTextCharFormat format;
	if (!node || !node.IsMap()) {
		return format;
	}

	const auto foreground = node["foreground"];
	if (foreground && foreground.IsScalar()) {
		format.setForeground(QColor(QString::fromStdString(foreground.Scalar())));
	}

	const auto background = node["background"];
	if (background && background.IsScalar()) {
		format.setBackground(QColor(QString::fromStdString(background.Scalar())));
	}

	if (node["bold"] && node["bold"].as<bool>(false)) {
		format.setFontWeight(QFont::Bold);
	}

	if (node["italic"] && node["italic"].as<bool>(false)) {
		format.setFontItalic(true);
	}

	if (node["underline"] && node["underline"].as<bool>(false)) {
		format.setFontUnderline(true);
	}

	if (node["strikeout"] && node["strikeout"].as<bool>(false)) {
		format.setFontStrikeOut(true);
	}

	const auto pointSize = node["pointSize"];
	if (pointSize && pointSize.IsScalar()) {
		format.setFontPointSize(pointSize.as<double>());
	}

	const auto family = node["fontFamily"];
	if (family && family.IsScalar()) {
		format.setFontFamilies({ QString::fromStdString(family.Scalar()) });
	}

	return format;
}

/// Добавляет стили из одного раздела: общий `styles` или частный `languages`.
void applyStyles(const YAML::Node& node, const QString& prefix,
	std::map<QString, QTextCharFormat>& formats) {
	if (!node || !node.IsMap()) {
		return;
	}

	for (const auto& entry : node) {
		const auto name = QString::fromStdString(entry.first.as<std::string>());
		if (name.isEmpty()) {
			continue;
		}

		formats[prefix + name] = parseFormat(entry.second);
	}
}

/// Разбирает один файл стилей и объединяет его с уже загруженными.
bool applyFile(const QString& path, std::map<QString, QTextCharFormat>& formats) {
	YAML::Node root;
	try {
		root = YAML::LoadFile(path.toStdString());
	}
	catch (const std::exception& ex) {
		qWarning() << "HighlightTheme: cannot parse" << path << ex.what();
		return false;
	}

	applyStyles(root["styles"], QString(), formats);

	const auto languages = root["languages"];
	if (languages && languages.IsMap()) {
		for (const auto& entry : languages) {
			const auto languageId = QString::fromStdString(entry.first.as<std::string>());
			if (languageId.isEmpty()) {
				continue;
			}

			applyStyles(entry.second, languageId + QLatin1Char('.'), formats);
		}
	}

	return true;
}

} // namespace

class HighlightTheme::Private {
public:
	Private(HighlightTheme* parent) : q(parent) {}
	HighlightTheme* q;

	/// Форматы не удаляются при перезагрузке: правила уже загруженных
	/// языков держат указатели на них, и эти указатели должны оставаться
	/// действительными, даже если язык убран из конфигурации.
	std::map<QString, QTextCharFormat> formats;
	/// Ключи стилей текущей загрузки: устаревшие остаются в formats, но
	/// больше не находятся по имени.
	QSet<QString> activeStyles;

	QStringList loadedFiles;
};

HighlightTheme::HighlightTheme()
	: d(std::make_unique<Private>(this)) {
}

HighlightTheme::~HighlightTheme() = default;

bool HighlightTheme::load(const QString& themeDirectory) {
	d->activeStyles.clear();
	d->loadedFiles.clear();
	return merge(themeDirectory);
}

bool HighlightTheme::merge(const QString& themeDirectory) {
	if (themeDirectory.isEmpty()) {
		return false;
	}

	std::map<QString, QTextCharFormat> merged;

	const QDir directory(themeDirectory);
	const auto mainFile = directory.filePath(QStringLiteral("highlighting.yaml"));
	if (QFileInfo::exists(mainFile) && applyFile(mainFile, merged)) {
		d->loadedFiles << mainFile;
	}

	// Специфичные варианты можно держать отдельными файлами: они читаются
	// после основного и перекрывают его.
	const auto extraFiles = QDir(directory.filePath(QStringLiteral("highlighting")))
		.entryInfoList({ QStringLiteral("*.yaml") }, QDir::Files, QDir::Name);
	for (const auto& file : extraFiles) {
		if (applyFile(file.absoluteFilePath(), merged)) {
			d->loadedFiles << file.absoluteFilePath();
		}
	}

	if (merged.empty()) {
		qWarning() << "HighlightTheme: no highlighting styles in" << themeDirectory;
		return false;
	}

	// Обновляем форматы на месте, чтобы не инвалидировать указатели.
	for (const auto& [name, format] : merged) {
		d->formats[name] = format;
		d->activeStyles.insert(name);
	}

	qDebug() << "HighlightTheme: loaded" << merged.size() << "styles from"
		<< d->loadedFiles;
	return true;
}

bool HighlightTheme::isEmpty() const {
	return d->activeStyles.isEmpty();
}

const QTextCharFormat* HighlightTheme::format(const QString& languageId,
	const QString& style) const {
	if (style.isEmpty()) {
		return nullptr;
	}

	if (!languageId.isEmpty()) {
		const auto qualified = languageId + QLatin1Char('.') + style;
		if (d->activeStyles.contains(qualified)) {
			return &d->formats.at(qualified);
		}
	}

	if (!d->activeStyles.contains(style)) {
		return nullptr;
	}

	return &d->formats.at(style);
}

QStringList HighlightTheme::styleNames() const {
	QStringList names(d->activeStyles.begin(), d->activeStyles.end());
	names.sort();
	return names;
}
