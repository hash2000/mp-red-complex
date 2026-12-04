#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"

#include <QString>

#include <optional>

/// Адрес результатов поиска: `search://<каталог>|<запрос>|<параметры>`.
///
/// Каталог и запрос кодируются процентами, чтобы `|` и разделители пути не
/// ломали разбор. Параметры — пары `ключ=значение`, разделённые `;`:
/// `name`, `contents`, `pattern`, `case`, `recursive`, `highlight`.
/// Незаданные параметры берут значения по умолчанию.
struct DirectorySearchAddress {
	/// Каталог, откуда начался поиск.
	DirectoryAddress root;
	DirectorySearchQuery query;
	/// true — только подсветка найденного, false — список результатов.
	bool highlightOnly = false;

	static constexpr const char* kScheme = "search";

	/// Разобрать адрес. `base` разрешает относительный каталог.
	static std::optional<DirectorySearchAddress> parse(const QString& text,
		const DirectoryAddress& base = DirectoryAddress());

	/// Канонический адрес поиска (с процентами).
	QString toString() const;
	/// Адрес для поля ввода — без префикса и процентов:
	/// `<путь>|<запрос>|<параметры>`.
	QString display() const;
	/// Заголовок вкладки: `search:<каталог>`.
	QString title() const;
};
