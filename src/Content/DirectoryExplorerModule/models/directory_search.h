#pragma once
#include <QRegularExpression>
#include <QString>

/// Как трактуется строка запроса.
enum class DirectorySearchPattern {
	Plain,       ///< обычный текст, ищется вхождение подстроки
	Regex,       ///< регулярное выражение (QRegularExpression)
	Simplified,  ///< упрощённое выражение: `*` — любые символы, `\r`, `\n`, `\t`, `\\`
};

/// Параметры поиска по файловой системе.
struct DirectorySearchQuery {
	QString text;
	/// Искать по имени файла или каталога.
	bool byName = true;
	/// Искать по содержимому текстовых файлов.
	bool byContents = false;
	DirectorySearchPattern pattern = DirectorySearchPattern::Plain;
	/// Учитывать регистр (для всех режимов).
	bool caseSensitive = false;
	/// Искать по вложенным каталогам. false — только текущий уровень.
	bool recursive = false;
	bool includeHidden = false;
	/// Искать файлы (по имени и содержимому).
	bool byFiles = true;
	/// Искать каталоги (по имени; содержимое каталога не читается).
	bool byDirectories = true;
	/// Предел числа найденных элементов (защита от гигантских выборок).
	int maxResults = 5000;
	/// Предел размера файла для поиска по содержимому, байт.
	int maxContentBytes = 5 * 1024 * 1024;

	bool isValid() const {
		if (text.isEmpty()) {
			return false;
		}

		// Запрос должен иметь цель: имя файла/каталога или содержимое файла.
		const bool nameTargets = byName && (byFiles || byDirectories);
		const bool contentTargets = byContents && byFiles;
		return nameTargets || contentTargets;
	}
};

/// Сопоставление запроса с именами и содержимым файлов.
///
/// Объект компилирует регулярное выражение один раз, поэтому им проверяют
/// все элементы обхода. Неверное выражение не бросает исключений: проверяйте
/// `isValid()` и `error()`.
class DirectorySearchMatcher {
public:
	explicit DirectorySearchMatcher(const DirectorySearchQuery& query);

	/// Запрос разобран успешно (в частности, регулярное выражение корректно).
	bool isValid() const;
	/// Текст ошибки разбора запроса; пустой — ошибки нет.
	QString error() const;

	/// Совпадает ли имя элемента.
	bool matchesName(const QString& name) const;
	/// Совпадает ли содержимое файла (декодируется как UTF-8).
	bool matchesContent(const QByteArray& data) const;
	/// Похожи ли данные на текст: в начале нет нулевых байтов.
	static bool looksLikeText(const QByteArray& data);

	/// Упрощённая форма запроса, превращённая в регулярное выражение:
	/// `*` — любая последовательность символов (в том числе пустая),
	/// `\r`, `\n`, `\t` и `\\` — соответствующие символы.
	static QString simplifiedExpression(const QString& pattern);

private:
	bool matches(const QString& text) const;

	DirectorySearchQuery _query;
	QRegularExpression _expression;
	bool _valid = true;
	QString _error;
};
