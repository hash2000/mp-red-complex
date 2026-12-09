#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"

/// Метаданные документа «Проводник»: адреса панелей и активная панель.
///
/// Документ восстанавливает состояние из этих переменных контекста,
/// поэтому его можно открыть командой с нужными каталогами.
class DualExplorerDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	QStringList restoreVariables() const override;
	/// Подсказка вкладки — адрес активной панели.
};
