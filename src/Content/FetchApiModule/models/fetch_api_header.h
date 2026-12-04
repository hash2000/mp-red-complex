#pragma once
#include <QList>
#include <QString>

/// Известный HTTP-заголовок редактора запросов FetchApi.
///
/// Список хранится в базе `fetch_api` (таблица `headers`): стандартный набор
/// помечен `builtin`, добавленные пользователем — нет.
struct FetchApiHeader {
	QString name;
	QString value;
	QString description;
	bool builtin = false;
};

/// Стандартный набор заголовков.
namespace FetchApiHeaders {
/// Используется, пока база `fetch_api` недоступна (нет профиля, база не
/// открыта). Совпадает с сидом миграции Add known headers.
QList<FetchApiHeader> standard();
} // namespace FetchApiHeaders
