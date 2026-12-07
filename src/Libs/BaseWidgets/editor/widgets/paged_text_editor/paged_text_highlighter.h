#pragma once
#include <QMap>
#include <QString>
#include <QTextCharFormat>
#include <QVector>

#include <functional>

class HighlightLanguage;
class LanguageService;

/// Фрагмент подсветки одной строки: границы в символах и формат.
struct PagedTextSpan {
	int start = 0;
	int length = 0;
	QTextCharFormat format;
};

/// Построчная подсветка для paged-редактора.
///
/// Использует обработчик языка из LanguageService, но не QSyntaxHighlighter:
/// редактор не держит QTextDocument, поэтому подсвечиваются только видимые
/// строки. Состояние разбора (например, блок кода в Markdown) считается
/// лениво по запросу строки и кэшируется контрольными точками; после правки
/// кэш сбрасывается от изменённой строки.
class PagedTextHighlighter {
public:
	void setLanguageService(const LanguageService* service);
	void setLanguage(const HighlightLanguage* language);
	const HighlightLanguage* language() const;

	/// Масштаб размеров шрифта подсветки относительно базового размера
	/// документа. Форматы темы задают абсолютный `pointSize` (например,
	/// заголовки Markdown); при изменении размера шрифта документа их нужно
	/// растягивать вместе с остальным текстом, иначе заголовки «отстают».
	/// 1.0 — размеры темы как есть.
	void setFontScale(qreal scale);
	qreal fontScale() const;

	/// Источник текста строк (обычно PagedDocumentBuffer::lineAt).
	void setLineSource(std::function<QString(int)> source);
	/// Текущее число строк; кэш не сбрасывает (см. invalidateFrom).
	void setLineCount(int count);
	/// Сбросить состояние разбора, начиная со строки `line`:
	/// строки выше не изменились и остаются валидными.
	void invalidateFrom(int line);
	void invalidateAll();

	/// Подсветка строки без учёта состояния предыдущих строк.
	QVector<PagedTextSpan> spansForLine(const QString& line) const;
	/// Подсветка строки с учётом состояния разбора.
	QVector<PagedTextSpan> spansForLine(int lineNumber, const QString& line) const;

private:
	/// Состояние разбора перед строкой `line`.
	int stateAt(int line) const;

	const LanguageService* languageService = nullptr;
	const HighlightLanguage* highlightingLanguage = nullptr;
	std::function<QString(int)> lineSource;
	int lineCount = 0;
	qreal fontScaleValue = 1.0;
	/// Состояние перед строкой-ключом (контрольные точки и запрошенные строки).
	mutable QMap<int, int> states;
};
