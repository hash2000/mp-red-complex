#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"

#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

/// Адрес результатов поиска в виде web-запроса:
/// `search://<каталог>?pattern=<запрос>&name=1&...`.
///
/// Каталог кодируется процентами, чтобы `?`, `&` и разделители пути не ломали
/// разбор. Запрос — строка параметров через `&`:
///  - `ключ=значение` — значение параметра;
///  - одиночный `ключ` — флаг со значением true;
///  - `ключ[0]=x&ключ[1]=y` — массив значений (индексы идут по порядку).
///
/// Известные ключи: `pattern` (строка запроса), `name`, `contents`,
/// `mode` (`plain`, `regex`, `simplified`), `case`, `recursive`, `files`,
/// `dirs`. Незаданные параметры берут значения по умолчанию, а неизвестные
/// ключи и массивы сохраняются в `extraParameters`, поэтому адрес переживает
/// разбор без потерь.
struct DirectorySearchAddress {
	/// Каталог, откуда начался поиск.
	DirectoryAddress root;
	DirectorySearchQuery query;

	/// Дополнительные параметры запроса (включая массивы), которых нет среди
	/// известных ключей: ключ -> значения в порядке индексов.
	QMap<QString, QStringList> extraParameters;

	static constexpr const char* kScheme = "search";

	/// Разобрать адрес. `base` разрешает относительный каталог.
	static std::optional<DirectorySearchAddress> parse(const QString& text,
		const DirectoryAddress& base = DirectoryAddress());

	/// Канонический адрес поиска (все параметры, проценты).
	QString toString() const;
	/// Адрес для поля ввода: `<путь>?pattern=<запрос>&...` без префикса.
	/// Параметры со значениями по умолчанию опускаются.
	QString display() const;
	/// Заголовок вкладки: `search:<каталог>`.
	QString title() const;
};
