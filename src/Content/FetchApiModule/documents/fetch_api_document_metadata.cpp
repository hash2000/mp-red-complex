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
		{ QStringLiteral("body-mode"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("body"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("body-form"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("body-multipart"),
			{ QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("params"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("headers"), { QString::fromLatin1(DocumentVariableMime::kMultiline) } },
		{ QStringLiteral("ssl-policy"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		// Файл CA нужен политике trust-custom-ca; в набор восстановления он
		// не входит (путь к локальному файлу), но документ его читает и
		// пишет, поэтому имя объявлено.
		{ QStringLiteral("ssl-ca-file"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } },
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
	// Параметры запроса, по которым документ восстанавливается: введённый
	// адрес (`title`), метод, query-параметры (`params`), заголовки, тело,
	// тип обработчика, тайм-ауты, политика TLS и подробный лог. `location` —
	// вычисляемый документом собранный адрес с query-параметрами
	// (документ восстанавливает его из
	// `title`), поэтому в наборе его нет. Результат ответа (`data`,
	// `response-headers`, `status-code`, ...) сюда не входит: узел не должен
	// хранить результат запроса.
	return {
		QString::fromLatin1(FetchApiVariables::kTitle),
		QString::fromLatin1(FetchApiVariables::kMethod),
		QString::fromLatin1(FetchApiVariables::kHeaders),
		QString::fromLatin1(FetchApiVariables::kParams),
		// Режим тела и данные всех режимов: переключение режима не стирает
		// остальные переменные, а сохранение узла восстанавливает их все.
		QString::fromLatin1(FetchApiVariables::kBodyMode),
		QString::fromLatin1(FetchApiVariables::kBody),
		QString::fromLatin1(FetchApiVariables::kBodyForm),
		QString::fromLatin1(FetchApiVariables::kBodyMultipart),
		QString::fromLatin1(FetchApiVariables::kTimeoutMs),
		QString::fromLatin1(FetchApiVariables::kConnectionTimeoutMs),
		QString::fromLatin1(FetchApiVariables::kSslPolicy),
		QString::fromLatin1(FetchApiVariables::kVerbose),
		QString::fromLatin1(FetchApiVariables::kHandler),
	};
}

