#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

class BackgroundTaskRegistry;
class DirectoryExplorerService;

/// Поиск по файловой системе как фоновая задача.
///
/// Обход идёт порциями: за один проход обрабатывается один каталог, затем
/// управление возвращается циклу событий. Поэтому интерфейс не подвисает,
/// а `BackgroundTaskRegistry` показывает прогресс, паузу и отмену. Поиск по
/// содержимому читает файлы через `DirectoryExplorerService`, поэтому работает
/// для любого источника (локальная ФС, zip, http).
class DirectorySearchOperation : public QObject {
	Q_OBJECT
public:
	DirectorySearchOperation(DirectoryExplorerService* service,
		BackgroundTaskRegistry* registry, QObject* parent = nullptr);
	~DirectorySearchOperation() override;

	bool isRunning() const;
	/// Идентификатор задачи в реестре.
	QString taskId() const;

	/// Запустить поиск. Предыдущая незавершённая операция отменяется.
	void start(const DirectoryAddress& root, const DirectorySearchQuery& query);
	/// Попросить остановку: результат придёт сигналом `finished` с cancelled.
	void cancel();

signals:
	void finished(const DirectoryEntryList& entries, bool cancelled,
		const QString& error);

private:
	void schedule();
	void step();
	void finish(const DirectoryEntryList& entries, bool cancelled,
		const QString& error);
	void updateLabel();

	struct Private;
	std::unique_ptr<Private> d;
};
