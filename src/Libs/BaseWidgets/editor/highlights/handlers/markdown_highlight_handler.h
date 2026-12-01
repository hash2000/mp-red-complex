#pragma once
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/handlers/highlight_state_table.h"

#include <QChar>
#include <QString>
#include <QTextCharFormat>

class HighlightTheme;
class SimpleHighlightRules;

/// Встроенный обработчик Markdown.
///
/// Обычные элементы разметки (заголовки, выделение, ссылки, списки) берутся
/// из базы простых правил языка, а блоки кода ``` обрабатываются здесь:
/// это динамические вложенные блоки, которых нет в простых правилах.
/// Содержимое блока подсвечивается обработчиком языка, указанного в начале
/// блока; без языка строки получают стиль блока кода.
class MarkdownHighlightHandler final : public IHighlightHandler {
public:
	MarkdownHighlightHandler(const HighlightTheme& theme, const SimpleHighlightRules& rules);
	~MarkdownHighlightHandler() override;

	bool hasState() const override;
	int highlightLine(const QString& text, int state,
		const HighlightSpanVisitor& visitor) const override;

private:
	struct State {
		/// Символ ограждения блока кода (` или ~); нулевой — вне блока.
		QChar marker;
		/// Длина ограждения: закрыть блок может только такое же или большее.
		int markerLength = 0;
		QString language;
		int nestedState = 0;

		bool operator==(const State& other) const = default;
	};

	const HighlightTheme& theme;
	const SimpleHighlightRules& rules;
	const QTextCharFormat* codeFormat = nullptr;

	mutable HighlightStateTable<State> states;
};
