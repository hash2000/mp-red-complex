#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"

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
