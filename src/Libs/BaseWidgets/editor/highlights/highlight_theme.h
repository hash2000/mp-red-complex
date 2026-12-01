#pragma once
#include <QString>
#include <QStringList>
#include <QTextCharFormat>

#include <map>
#include <memory>

/// Цвета и начертания подсветки из темы.
///
/// В теме лежат только стили: правило разбора ссылается на имя группы
/// (`comment`, `keyword`, `string`), поэтому одна и та же группа задаёт
/// оформление сразу во всех языках. Файл темы — `highlighting.yaml`;
/// необязательные файлы из каталога `highlighting/` объединяются с ним,
/// поэтому специфичные варианты можно держать отдельно.
///
/// Формат файла:
///
/// ```yaml
/// styles:                 # общие группы для всех языков
///   comment: { foreground: "#6A9955", italic: true }
///   keyword: { foreground: "#569CD6", bold: true }
/// languages:              # частные варианты: язык → группа
///   markdown:
///     heading: { foreground: "#569CD6", pointSize: 20 }
/// ```
///
/// Стиль языка ищется как `{язык}.{группа}`, затем как `{группа}`, поэтому
/// язык переопределяет только те группы, которые ему действительно нужны.
class HighlightTheme {
public:
	HighlightTheme();
	~HighlightTheme();

	/// Загрузить стили из каталога темы. false — файлов нет или ни один
	/// файл не удалось разобрать. Предыдущий набор стилей заменяется.
	bool load(const QString& themeDirectory);

	/// Добавить стили из каталога поверх уже загруженных (совпадающие имена
	/// перекрываются). Нужно, когда тема профиля дополняет эталонную.
	bool merge(const QString& themeDirectory);

	bool isEmpty() const;

	/// Формат группы для языка; nullptr — группа не описана.
	/// Указатель стабилен до следующей загрузки темы.
	const QTextCharFormat* format(const QString& languageId, const QString& style) const;

	/// Имена всех групп: общие и частные (`markdown.heading`), по алфавиту.
	QStringList styleNames() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
