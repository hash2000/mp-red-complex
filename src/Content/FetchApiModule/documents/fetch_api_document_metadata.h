#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"

/// Метаданные документа FetchApi: переменные контекста, из которых документ
/// восстанавливает параметры запроса после открытия.
class FetchApiDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;

	/// Параметры запроса, по которым документ восстанавливается: введённый
	/// адрес (`title`), метод, query-параметры (`params`), заголовки, тело,
	/// тип обработчика и параметры отправки (тайм-ауты, TLS, подробный лог).
	/// `location` — вычисляемый документом собранный адрес (с query-параметрами),
	/// поэтому в наборе его нет. Результат ответа (`data`, `response-headers`,
	/// `status-code`, ...) тоже не входит: узел не должен хранить результат запроса.
	QStringList restoreVariables() const override;
};
