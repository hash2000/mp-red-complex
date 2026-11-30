#pragma once
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"

/// Проводник с одной панелью, адресной строкой и тем же набором
/// настроек свойств, что и у двухпанельного проводника.
class SingleExplorerDocument final : public DualExplorerDocument {
	Q_OBJECT
public:
	explicit SingleExplorerDocument(DirectoryExplorerService* service,
		QWidget* parent = nullptr);
	~SingleExplorerDocument() override;

	DualExplorerPanel* mainPanel() const;
};
