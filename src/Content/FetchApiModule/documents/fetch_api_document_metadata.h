#pragma once
#include "Libs/Engine/scripting/widgets/i_document_metadata.h"

/// Метаданные документа FetchApi: переменные контекста, из которых документ
/// восстанавливает параметры запроса после открытия.
class FetchApiDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;

	/// Только параметры запроса: по ним документ восстанавливается.
	/// Результат ответа (`data`, `response-headers`, `status-code`, ...) и
	/// введённый адрес (`title`) сюда не входят: их можно сохранить вручную,
	/// но признак восстановления им не ставится.
	QStringList restoreVariables() const override;

	/// Подсказка вкладки — фактический URL последнего ответа.
};
