#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"

#include <QString>

#include <functional>

/// Обработчик подсветки языка.
///
/// Обработчик не зависит от QTextDocument: он получает строку, состояние
/// предыдущей строки и отдаёт фрагменты через visitor. Поэтому одна и та же
/// логика работает и в редакторе на QSyntaxHighlighter, и в paged-редакторе,
/// и в списке сообщений чата, где подсвечивается отдельный блок текста.
///
/// Встроенные обработчики лежат в `highlights/handlers`:
/// `SimpleRuleHighlightHandler` применяет базу простых правил,
/// `MarkdownHighlightHandler` и `HtmlHighlightHandler` ведут собственное
/// состояние, находят вложенные языки и делегируют им подсветку содержимого.
class IHighlightHandler {
public:
	virtual ~IHighlightHandler();

	/// Зависит ли подсветка строки от предыдущих строк.
	virtual bool hasState() const = 0;

	/// Подсветить строку и вернуть состояние следующей строки.
	/// @param state состояние предыдущей строки; 0 — начало документа.
	virtual int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const = 0;

	/// Подключить поиск обработчика вложенного языка. Вызывает сервис,
	/// который владеет обработчиками: так сложные обработчики не зависят
	/// от LanguageService напрямую.
	void setLanguageResolver(
		std::function<const IHighlightHandler*(const QString&)> resolver);

protected:
	/// Обработчик вложенного языка; nullptr — языка нет или он без обработчика.
	const IHighlightHandler* resolveLanguage(const QString& languageId) const;

private:
	std::function<const IHighlightHandler*(const QString&)> languageResolver;
};
