-- Известные HTTP-заголовки для редактора запросов FetchApi.
--
-- Таблица пополняется стандартным набором (builtin = 1) и пользовательскими
-- заголовками (builtin = 0). Диалог выбора заголовка читает список отсюда,
-- а добавленный пользователем заголовок сохраняется в базу.

CREATE TABLE IF NOT EXISTS "headers" (
	"name" TEXT NOT NULL,
	"value" TEXT,
	"description" TEXT,
	"builtin" INTEGER NOT NULL DEFAULT 0,
	CONSTRAINT "PK_headers" PRIMARY KEY ("name")
);

INSERT OR IGNORE INTO "headers" ("name", "value", "description", "builtin") VALUES
	('Accept', 'application/json', 'Ожидаемый тип ответа', 1),
	('Accept-Encoding', 'gzip, deflate, br', 'Поддерживаемые кодировки сжатия', 1),
	('Accept-Language', 'ru-RU,ru;q=0.9,en;q=0.8', 'Предпочитаемые языки', 1),
	('Authorization', 'Bearer <token>', 'Аутентификация: Bearer-токен или Basic', 1),
	('Cache-Control', 'no-cache', 'Управление кешированием', 1),
	('Connection', 'keep-alive', 'Параметры соединения', 1),
	('Content-Type', 'application/json', 'Тип тела запроса', 1),
	('Cookie', 'name=value', 'Куки запроса', 1),
	('If-Modified-Since', 'Wed, 21 Oct 2015 07:28:00 GMT', 'Условный запрос по дате', 1),
	('If-None-Match', '"etag"', 'Условный запрос по ETag', 1),
	('Origin', 'https://example.com', 'Источник запроса (CORS)', 1),
	('Range', 'bytes=0-1023', 'Часть содержимого', 1),
	('Referer', 'https://example.com', 'Адрес предыдущей страницы', 1),
	('User-Agent', 'RedComplex-FetchApi/1.0', 'Клиент запроса', 1),
	('X-API-Key', '<key>', 'API-ключ приложения', 1),
	('X-CSRF-Token', '<token>', 'CSRF-токен', 1),
	('X-Request-Id', '<uuid>', 'Идентификатор запроса', 1),
	('X-Requested-With', 'XMLHttpRequest', 'Признак AJAX-запроса', 1);
