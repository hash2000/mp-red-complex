#pragma once
#include <QWidget>

#include <memory>

class DatabasesService;

/// Панель управления базами маршрутизации.
///
/// Самостоятельный виджет: показывает базы типа `system_router`, создаёт
/// новую базу (общую открытую в общем `data` или личную зашифрованную в `data`
/// пользователя), копирует выбранную и удаляет её. Произвольный путь не задаётся.
/// Все операции выполняет `DatabasesService`; виджет показывает список и
/// сообщает о результате.
class SystemRouterDatabasesWidget final : public QWidget {
	Q_OBJECT
public:
	explicit SystemRouterDatabasesWidget(DatabasesService* databases,
		QWidget* parent = nullptr);
	~SystemRouterDatabasesWidget() override;

	DatabasesService* databasesService() const;

	/// Имя выбранной базы; пустая строка — ничего не выбрано.
	QString selectedDatabase() const;
	bool selectDatabase(const QString& name);

	/// Перечитать список баз, сохранив текущий выбор.
	void refresh();

public slots:
	void createDatabase();
	void copySelectedDatabase();
	void deleteSelectedDatabase();

signals:
	void databaseSelected(const QString& name);
	void errorOccurred(const QString& message);
	void statusChanged(const QString& message, bool error);

private:
	class Private;
	std::unique_ptr<Private> d;
};
