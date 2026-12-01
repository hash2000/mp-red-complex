#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"

IHighlightHandler::~IHighlightHandler() = default;

void IHighlightHandler::setLanguageResolver(
	std::function<const IHighlightHandler*(const QString&)> resolver) {
	languageResolver = std::move(resolver);
}

const IHighlightHandler* IHighlightHandler::resolveLanguage(const QString& languageId) const {
	if (!languageResolver || languageId.isEmpty()) {
		return nullptr;
	}

	return languageResolver(languageId);
}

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
