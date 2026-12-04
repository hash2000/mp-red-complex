#include "Content/FetchApiModule/documents/fetch_api_document_metadata.h"
#include "Content/FetchApiModule/models/fetch_api_types.h"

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

QStringList FetchApiDocumentMetadata::restoreVariables() const {
	// Только параметры запроса: адрес, метод, тайм-ауты, SSL, лог и
	// заголовки. `body`/`params` и ответ (`data`, `response-headers`,
	// `status-code`, ...) сюда не входят: их можно сохранить вручную, но
	// без признака восстановления — узел не должен хранить результат запроса.
	return {
		QString::fromLatin1(FetchApiVariables::kMethod),
		QString::fromLatin1(FetchApiVariables::kTitle),
		QString::fromLatin1(FetchApiVariables::kBody),
		QString::fromLatin1(FetchApiVariables::kParams),
		QString::fromLatin1(FetchApiVariables::kHeaders),
		QString::fromLatin1(FetchApiVariables::kTimeoutMs),
		QString::fromLatin1(FetchApiVariables::kConnectionTimeoutMs),
		QString::fromLatin1(FetchApiVariables::kSslPolicy),
		QString::fromLatin1(FetchApiVariables::kVerbose),
		QString::fromLatin1(FetchApiVariables::kHandler),
	};
}

