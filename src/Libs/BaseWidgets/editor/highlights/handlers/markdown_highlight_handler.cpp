#include "Libs/BaseWidgets/editor/highlights/handlers/markdown_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"

#include <QRegularExpression>

namespace {

/// Начало блока кода: до трёх пробелов, ограждение и необязательный язык.
const QRegularExpression& fenceStartPattern() {
	static const QRegularExpression pattern(
		QStringLiteral(R"(^ {0,3}(`{3,}|~{3,})[ \t]*([^\s`]*))"));
	return pattern;
}

/// Строка закрытия блока кода: только ограждение.
const QRegularExpression& fenceEndPattern() {
	static const QRegularExpression pattern(QStringLiteral(R"(^ {0,3}(`{3,}|~{3,})[ \t]*$)"));
	return pattern;
}

} // namespace

MarkdownHighlightHandler::MarkdownHighlightHandler(const HighlightTheme& theme,
	const SimpleHighlightRules& rules)
	: theme(theme)
	, rules(rules)
	, codeFormat(theme.format(QStringLiteral("markdown"), QStringLiteral("fenced_code"))) {
}

MarkdownHighlightHandler::~MarkdownHighlightHandler() = default;

bool MarkdownHighlightHandler::hasState() const {
	return true;
}

int MarkdownHighlightHandler::highlightLine(const QString& text, int state,
	const HighlightSpanVisitor& visitor) const {
	const State current = states.stateFor(state);

	if (current.marker.isNull()) {
		const auto match = fenceStartPattern().match(text);
		if (match.hasMatch()) {
			if (codeFormat) {
				visitor({ 0, static_cast<int>(text.size()), codeFormat });
			}

			State next;
			next.marker = match.captured(1).at(0);
			next.markerLength = static_cast<int>(match.capturedLength(1));
			next.language = match.captured(2).trimmed();
			return states.tokenFor(next);
		}

		// Обычная строка Markdown: база простых правил.
		rules.highlightLine(text, 0, visitor);
		return states.tokenFor(State());
	}

	const auto endMatch = fenceEndPattern().match(text);
	if (endMatch.hasMatch()
		&& endMatch.captured(1).at(0) == current.marker
		&& static_cast<int>(endMatch.capturedLength(1)) >= current.markerLength) {
		if (codeFormat) {
			visitor({ 0, static_cast<int>(text.size()), codeFormat });
		}

		return states.tokenFor(State());
	}

	// Содержимое блока кода: вложенный язык важнее правил Markdown.
	if (const IHighlightHandler* handler = resolveLanguage(current.language)) {
		State next = current;
		next.nestedState = handler->highlightLine(text, current.nestedState, visitor);
		return states.tokenFor(next);
	}

	if (codeFormat) {
		visitor({ 0, static_cast<int>(text.size()), codeFormat });
	}

	return states.tokenFor(current);
}
