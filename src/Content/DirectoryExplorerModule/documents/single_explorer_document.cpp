#include "Content/DirectoryExplorerModule/documents/single_explorer_document.h"

SingleExplorerDocument::SingleExplorerDocument(DirectoryExplorerService* service,
	QWidget* parent)
	: DualExplorerDocument(service, 1, parent) {
	// Заголовок вкладки — имя каталога активной панели (см.
	// updateTitleFromActivePanel): отдельного «однопанельного» имени нет.
}

SingleExplorerDocument::~SingleExplorerDocument() = default;

DualExplorerPanel* SingleExplorerDocument::mainPanel() const {
	return panel(0);
}
