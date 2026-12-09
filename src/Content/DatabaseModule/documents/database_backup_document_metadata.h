#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"

/// Метаданные документа резервного копирования: переменная `store`
/// восстанавливает выбранную базу после повторного открытия.
class DatabaseBackupDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	QStringList restoreVariables() const override;
	/// Подсказка вкладки — имя выбранной базы.
};
