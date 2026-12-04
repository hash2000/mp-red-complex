#include "Content/FetchApiModule/models/fetch_api_header.h"

namespace FetchApiHeaders {

QList<FetchApiHeader> standard() {
	return {
		{ QStringLiteral("Accept"), QStringLiteral("application/json"),
			QStringLiteral("Ожидаемый тип ответа"), true },
		{ QStringLiteral("Accept-Encoding"), QStringLiteral("gzip, deflate, br"),
			QStringLiteral("Поддерживаемые кодировки сжатия"), true },
		{ QStringLiteral("Accept-Language"), QStringLiteral("ru-RU,ru;q=0.9,en;q=0.8"),
			QStringLiteral("Предпочитаемые языки"), true },
		{ QStringLiteral("Authorization"), QStringLiteral("Bearer <token>"),
			QStringLiteral("Аутентификация: Bearer-токен или Basic"), true },
		{ QStringLiteral("Cache-Control"), QStringLiteral("no-cache"),
			QStringLiteral("Управление кешированием"), true },
		{ QStringLiteral("Connection"), QStringLiteral("keep-alive"),
			QStringLiteral("Параметры соединения"), true },
		{ QStringLiteral("Content-Type"), QStringLiteral("application/json"),
			QStringLiteral("Тип тела запроса"), true },
		{ QStringLiteral("Cookie"), QStringLiteral("name=value"),
			QStringLiteral("Куки запроса"), true },
		{ QStringLiteral("If-Modified-Since"),
			QStringLiteral("Wed, 21 Oct 2015 07:28:00 GMT"),
			QStringLiteral("Условный запрос по дате"), true },
		{ QStringLiteral("If-None-Match"), QStringLiteral("\"etag\""),
			QStringLiteral("Условный запрос по ETag"), true },
		{ QStringLiteral("Origin"), QStringLiteral("https://example.com"),
			QStringLiteral("Источник запроса (CORS)"), true },
		{ QStringLiteral("Range"), QStringLiteral("bytes=0-1023"),
			QStringLiteral("Часть содержимого"), true },
		{ QStringLiteral("Referer"), QStringLiteral("https://example.com"),
			QStringLiteral("Адрес предыдущей страницы"), true },
		{ QStringLiteral("User-Agent"), QStringLiteral("RedComplex-FetchApi/1.0"),
			QStringLiteral("Клиент запроса"), true },
		{ QStringLiteral("X-API-Key"), QStringLiteral("<key>"),
			QStringLiteral("API-ключ приложения"), true },
		{ QStringLiteral("X-CSRF-Token"), QStringLiteral("<token>"),
			QStringLiteral("CSRF-токен"), true },
		{ QStringLiteral("X-Request-Id"), QStringLiteral("<uuid>"),
			QStringLiteral("Идентификатор запроса"), true },
		{ QStringLiteral("X-Requested-With"), QStringLiteral("XMLHttpRequest"),
			QStringLiteral("Признак AJAX-запроса"), true },
	};
}

} // namespace FetchApiHeaders
