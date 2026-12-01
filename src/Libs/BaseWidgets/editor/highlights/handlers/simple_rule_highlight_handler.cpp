#include "Libs/BaseWidgets/editor/highlights/handlers/simple_rule_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"

SimpleRuleHighlightHandler::SimpleRuleHighlightHandler(const SimpleHighlightRules* rules)
	: rules(rules) {
}

SimpleRuleHighlightHandler::~SimpleRuleHighlightHandler() = default;

bool SimpleRuleHighlightHandler::hasState() const {
	return rules && rules->hasBlockRules();
}

int SimpleRuleHighlightHandler::highlightLine(const QString& text, int state,
	const HighlightSpanVisitor& visitor) const {
	if (!rules) {
		return 0;
	}

	return rules->highlightLine(text, state, visitor);
}
