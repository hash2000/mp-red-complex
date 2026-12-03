#include "Content/FetchApiModule/documents/fetch_api_document_metadata.h"

QList<DocumentVariable> FetchApiDocumentMetadata::variables() const {
	return {
		// Введённый адрес — стандартная переменная документа `title`.
		// `location` — его собранный вид с параметрами; документ пишет её сам,
		// но имя объявлено и в метаданных: по нему документ можно найти.
		{ QStringLiteral("title"), { QString::fromLatin1(DocumentVariableMime::kText) } },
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

