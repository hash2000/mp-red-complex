#include "Content/DirectoryExplorerModule/documents/single_explorer_document.h"

SingleExplorerDocument::SingleExplorerDocument(DirectoryExplorerService* service,
	QWidget* parent)
	: DualExplorerDocument(service, 1, parent) {
	setTitle(tr("Проводник (одна панель)"));
}

SingleExplorerDocument::~SingleExplorerDocument() = default;

DualExplorerPanel* SingleExplorerDocument::mainPanel() const {
	return panel(0);
}
