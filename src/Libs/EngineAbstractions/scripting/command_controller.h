#pragma once

#include <QObject>
#include <QMap>
#include <memory>

class CommandProcessor;
class CommandContext;
class ServicesRegistry;
class SystemOptionsRegistry;
class BackgroundTaskRegistry;
class Resources;
class ISystemOptionsPersistence;

constexpr const char* kCommandPrintStyle_Plane = "text/plain";
constexpr const char* kCommandPrintStyle_Table = "application/table";
constexpr const char* kCommandPrintStyle_Json = "application/json";

class CommandController : public QObject {
	Q_OBJECT
public:
	CommandController(Resources* resources, QObject* parent = nullptr);
	~CommandController();

	void init();

	/// Готовит служебные контексты системных настроек: `.documents` открывается
	/// только для чтения, создаётся `.options` (Mutable), а значения системных
	/// параметров по умолчанию записываются в глобальный контекст.
	/// init() вызывает метод автоматически; он же используется тестами.
	void initSystemContexts();

	/// Перечитывает системные параметры из options.yaml текущего профиля
	/// Resources (вызывается при смене профиля настроек пользователя).
	/// Параметры сначала сбрасываются к значениям по умолчанию, чтобы настройки
	/// прежнего профиля не утекали в новый; автосохранение на время загрузки
	/// отключено, а уведомления variableChanged для слушателей сохраняются.
	/// Сессионные параметры состояния (collab.enabled) не меняются, чтобы
	/// сохранённое collab.enabled=true само не поднимало сеть.
	void reloadSystemOptions();

	/// Подключает хранилище профиля параметров (на desktop вызывается из
	/// композиции с ResourcesSystemOptionsPersistence; без него — только defaults
	/// и память процесса, без записи файлов профиля).
	void setSystemOptionsPersistence(
		std::shared_ptr<ISystemOptionsPersistence> persistence);

	virtual CommandProcessor* commandProcessor() const = 0;
	virtual ServicesRegistry* services() const = 0;
	/// Реестр описаний системных параметров (переменных глобального контекста).
	SystemOptionsRegistry* systemOptions() const;
	/// Реестр фоновых задач приложения: индексация файлов, поиск,
	/// форматирование. Живёт в контроллере; виджеты получают его через
	/// контекст документа, а не из глобального синглтона.
	BackgroundTaskRegistry* backgroundTasks() const;
	Resources* resources() const;

	std::shared_ptr<CommandContext> globalContext();

	/// Контекст документов приложения (`.documents`). Создаётся при init().
	std::shared_ptr<CommandContext> documentsContext();

	/// Удаляет из дерева контексты, которые уже никто не держит.
	/// Возвращает количество удалённых записей. Выполняется в потоке
	/// контроллера; периодический вызов делает фоновый поток очистки.
	int pruneDeadContexts();

	/// Запускает и останавливает фоновый поток, который периодически
	/// вызывает pruneDeadContexts(). init() запускает его автоматически.
	void startContextCleanup();
	void stopContextCleanup();

	bool execute(const QString& commandText, QObject* requester = nullptr);
	bool executeCommand(const QString& commandName, const QMap<QString, QString>& args, QObject* requester = nullptr);

	// Вывод в консоль (безопасный из любого потока)
	void print(const QString& message, const QString& styleClass = "info", const QString& type = kCommandPrintStyle_Plane);
	void printSystem(const QString& message);
	void printError(const QString& message);
	void printSuccess(const QString& message);
	void printWarning(const QString& message);

private:
	virtual void initContext() = 0;

signals:
	void outputRequested(const QString& message, const QString& styleClass, const QString& type);

signals:
	void commandExecuted(const QString& commandName);
	void commandFailed(const QString& commandName, const QString& errorMessage);

private:
	class Private;
	std::unique_ptr<Private> d;
};
