#pragma once
#include <QList>
#include <QString>

class DatabasesService;

/// Ранее открытая доска для меню «Открыть заново».
struct BoardRecentFile {
	QString path;
	QString title;
	qint64 openedAt = 0;
};

/// Список недавних досок в базе по умолчанию типа `board`.
///
/// У каждой доски своя база, поэтому общий список хранится в
/// `data/board.db` (алиас `board`), а не в файле конкретной доски.
class BoardRecentFilesService {
public:
	explicit BoardRecentFilesService(DatabasesService* databases);

	bool record(const QString& path, const QString& title, QString* error = nullptr);
	QList<BoardRecentFile> recent(int limit = 20, QString* error = nullptr) const;
	bool remove(const QString& path);
	bool clear();
	QString lastError() const;

private:
	DatabasesService* _databases = nullptr;
	mutable QString _lastError;
};
