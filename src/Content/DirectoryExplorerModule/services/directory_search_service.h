#pragma once
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"

#include <QString>

#include <functional>

class DirectoryExplorerService;

/// Поиск по файловой системе через DirectoryExplorerService.
///
/// Обходит каталог (при `recursive` — вложенные тоже), сопоставляет имена или
/// содержимое файлов и возвращает найденные записи. Обход синхронный: для
/// больших деревьев вызывающая сторона запускает его в фоне и передаёт
/// `progress`, чтобы обновлять счётчики и прерывать работу.
class DirectorySearchService {
public:
	/// Шаг обхода: сколько просмотрено, сколько найдено и где идёт поиск.
	/// Возврат false — поиск прекращается (отмена).
	using Progress = std::function<bool(int scanned, int found, const QString& current)>;

	explicit DirectorySearchService(DirectoryExplorerService* service);

	/// Найти элементы, начиная с `root`. `progress` может быть пустым.
	/// Ошибка разбора запроса или обхода заполняется в `error`.
	DirectoryEntryList search(const DirectoryAddress& root,
		const DirectorySearchQuery& query, const Progress& progress,
		QString& error) const;

private:
	void walk(const DirectoryAddress& directory, int depth,
		const DirectorySearchQuery& query, const DirectorySearchMatcher& matcher,
		const Progress& progress, int& scanned, DirectoryEntryList& results,
		QString& error, bool& cancelled) const;

	DirectoryExplorerService* _service = nullptr;
};
