#pragma once

#include <QObject>
#include <QMap>
#include <memory>

class CommandProcessor;
class CommandContext;
class ServicesRegistry;
class SystemOptionsRegistry;
class WidgetRegistry;
class BackgroundTaskRegistry;
class MainWindow;
class Resources;
class ConsoleTable;
class ConsoleJson;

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

	virtual CommandProcessor* commandProcessor() const = 0;
	virtual ServicesRegistry* services() const = 0;
	WidgetRegistry* widgets() const;
	/// Реестр описаний системных параметров (переменных глобального контекста).
	SystemOptionsRegistry* systemOptions() const;
	/// Реестр фоновых задач приложения: индексация файлов, поиск,
	/// форматирование. Живёт в контроллере; виджеты получают его через
	/// контекст документа, а не из глобального синглтона.
	BackgroundTaskRegistry* backgroundTasks() const;
	Resources* resources() const;

	/// Активная оболочка; указатель не владеет окном и может быть nullptr.
	MainWindow* mainWindow() const;
	void setMainWindow(MainWindow* window);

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
	void print(const ConsoleTable& table, const QString& styleClass = "info");
	void print(const ConsoleJson& json, const QString& styleClass = "info");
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
