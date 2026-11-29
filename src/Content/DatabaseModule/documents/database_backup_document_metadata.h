#pragma once
#include "Libs/Engine/scripting/widgets/i_document_metadata.h"

/// Метаданные документа резервного копирования: переменная `store`
/// восстанавливает выбранную базу после повторного открытия.
class DatabaseBackupDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	/// Подсказка вкладки — имя выбранной базы.
	QString tooltipVariable() const override;
};
