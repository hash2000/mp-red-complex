#include "Content/DirectoryExplorerModule/services/directory_search_service.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

#include <QDir>

DirectorySearchService::DirectorySearchService(DirectoryExplorerService* service)
	: _service(service) {
}

DirectoryEntryList DirectorySearchService::search(const DirectoryAddress& root,
	const DirectorySearchQuery& query, const Progress& progress, QString& error) const {
	DirectoryEntryList results;
	error.clear();
	if (!_service) {
		error = QStringLiteral("Сервис проводника недоступен");
		return results;
	}

	const DirectorySearchMatcher matcher(query);
	if (!matcher.isValid()) {
		error = matcher.error();
		return results;
	}

	int scanned = 0;
	bool cancelled = false;
	walk(root, 0, query, matcher, progress, scanned, results, error, cancelled);
	if (cancelled) {
		error.clear();
	}

	return results;
}

void DirectorySearchService::walk(const DirectoryAddress& directory, int depth,
	const DirectorySearchQuery& query, const DirectorySearchMatcher& matcher,
	const Progress& progress, int& scanned, DirectoryEntryList& results,
	QString& error, bool& cancelled) const {
	if (cancelled || results.size() >= query.maxResults) {
		return;
	}

	QString listError;
	const auto entries = _service->list(directory, listError);
	if (!listError.isEmpty()) {
		// Один недоступный каталог не прекращает поиск: запоминаем первую
		// ошибку и продолжаем обход.
		if (error.isEmpty()) {
			error = listError;
		}
		return;
	}

	for (const auto& entry : entries) {
		if (results.size() >= query.maxResults) {
			return;
		}

		if (entry.isHidden && !query.includeHidden) {
			continue;
		}

		scanned++;
		// Фильтры типа: файлы и каталоги ищутся независимо. Каталог
		// проверяется только по имени (его содержимое не читается), но
		// обход в него заходит при рекурсивном поиске независимо от фильтра.
		const bool typeAllowed = entry.isDirectory
			? query.byDirectories : query.byFiles;
		bool matches = false;
		if (typeAllowed) {
			matches = query.byName && matcher.matchesName(entry.name);
			if (!matches && query.byContents && !entry.isDirectory) {
				QString readError;
				const auto data = _service->readFile(entry.address, readError);
				if (readError.isEmpty() && data.size() <= query.maxContentBytes) {
					matches = matcher.matchesContent(data);
				}
			}
		}

		if (matches) {
			results.append(entry);
		}

		if (progress && !progress(scanned, results.size(), entry.address.toString())) {
			cancelled = true;
			return;
		}

		if (entry.isDirectory && query.recursive) {
			walk(entry.address, depth + 1, query, matcher, progress, scanned,
				results, error, cancelled);
			if (cancelled) {
				return;
			}
		}
	}
}
