#include "Content/TextEditorModule/services/block_link_registry.h"

#include "Content/TextEditorModule/documents/paged_text_document.h"

void BlockLinkRegistry::registerParent(const QString& sessionId,
	PagedTextDocument* document) {
	if (sessionId.isEmpty() || !document) {
		return;
	}
	parents.insert(sessionId, document);
	emit parentAvailable(sessionId);
}

void BlockLinkRegistry::unregisterParent(const QString& sessionId,
	PagedTextDocument* document) {
	const auto it = parents.find(sessionId);
	if (it == parents.end() || it.value() != document) {
		return;
	}
	parents.erase(it);
}

PagedTextDocument* BlockLinkRegistry::parent(const QString& sessionId) const {
	const auto it = parents.constFind(sessionId);
	return it == parents.constEnd() ? nullptr : it.value().data();
}
