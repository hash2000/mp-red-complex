#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/highlight_state_table.h"

#include <QString>
#include <QTextCharFormat>

class HighlightTheme;
class SimpleHighlightRules;

/// Встроенный обработчик HTML.
///
/// Теги, атрибуты и сущности подсвечиваются простыми правилами языка.
/// Здесь обрабатывается то, что простая база правил не умеет: комментарии,
/// CDATA и серверные вставки на несколько строк, многострочные открывающие
/// теги и содержимое `<script>`/`<style>`, которое подсвечивается отдельным
/// языком (JSON, CSS и т.д.).
class HtmlHighlightHandler final : public IHighlightHandler {
public:
	HtmlHighlightHandler(const HighlightTheme& theme, const SimpleHighlightRules& rules);
	~HtmlHighlightHandler() override;

	bool hasState() const override;
	int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const override;

private:
	struct State {
		enum class Kind {
			Normal,
			/// Многострочный участок с закрывающим маркером (комментарий,
			/// CDATA, серверная вставка).
			Raw,
			/// Открывающий тег не закрылся на этой строке.
			OpenTag,
			/// Идёт содержимое `script`/`style`.
			Embedded,
		};

		Kind kind = Kind::Normal;
		/// Стиль участка Raw.
		QString style;
		/// Закрывающий маркер участка Raw.
		QString marker;
		/// Имя тега для OpenTag/Embedded.
		QString tag;
		/// Язык содержимого для OpenTag/Embedded.
		QString language;
		int nestedState = 0;

		bool operator==(const State& other) const = default;
	};

	const QTextCharFormat* styleFormat(const QString& style) const;
	void highlightEmbedded(const QString& text, int from, int to, const QString& language,
		int& nestedState, const HighlightSpanVisitor& visitor) const;

	const SimpleHighlightRules& rules;
	const QTextCharFormat* commentFormat = nullptr;
	const QTextCharFormat* cdataFormat = nullptr;
	const QTextCharFormat* serverFormat = nullptr;
	const QTextCharFormat* textFormat = nullptr;
	const QTextCharFormat* tagFormat = nullptr;

	mutable HighlightStateTable<State> states;
};
