#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"

#include <QString>

#include <functional>

class HighlightTheme;
class SimpleHighlightRules;

/// Обработчик подсветки языка.
///
/// Обработчик не зависит от QTextDocument: он получает строку, состояние
/// предыдущей строки и отдаёт фрагменты через visitor. Поэтому одна и та же
/// логика работает и в редакторе на QSyntaxHighlighter, и в paged-редакторе,
/// и в списке сообщений чата, где подсвечивается отдельный блок текста.
///
/// Простой обработчик (`SimpleRuleHighlightHandler`) применяет базу простых
/// правил. Сложные (`MarkdownHighlightHandler`, `HtmlHighlightHandler`)
/// ведут собственное состояние, находят вложенные языки и делегируют им
/// подсветку содержимого.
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

/// Обработчик, который применяет базу простых правил языка.
class SimpleRuleHighlightHandler final : public IHighlightHandler {
public:
	explicit SimpleRuleHighlightHandler(const SimpleHighlightRules* rules);
	~SimpleRuleHighlightHandler() override;

	bool hasState() const override;
	int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const override;

private:
	const SimpleHighlightRules* rules = nullptr;
};
