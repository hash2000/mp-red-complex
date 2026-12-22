#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"

/// Метаданные однопанельного проводника: адрес и конфигурация колонок.
class SingleExplorerDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	QStringList restoreVariables() const override;
};
