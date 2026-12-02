#include "Content/FetchApiModule/documents/fetch_api_document_metadata.h"

QList<DocumentVariable> FetchApiDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("location"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("method"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("body"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("params"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("headers"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("ssl-policy"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("handler"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("timeout-ms"),
			{ QString::fromLatin1(DocumentVariableMime::kInteger) } },
		{ QStringLiteral("connection-timeout-ms"),
			{ QString::fromLatin1(DocumentVariableMime::kInteger) } },
		{ QStringLiteral("verbose"),
			{ QString::fromLatin1(DocumentVariableMime::kBoolean) } },
	};
}

QString FetchApiDocumentMetadata::tooltipVariable() const {
	// Подсказка вкладки — адрес, введённый пользователем; адрес ответа
	// (`response-url`) на вкладку не влияет.
	return QStringLiteral("location");
}
