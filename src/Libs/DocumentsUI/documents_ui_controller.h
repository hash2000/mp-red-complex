#pragma once
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <memory>

class WidgetRegistry;
class MainWindow;
class CommandContext;

/// Контроллер UI-слоя: владеет реестром типов виджетов и активной оболочкой.
///
/// Engine остаётся независимым от Qt Widgets: базовый CommandController знает
/// только команды, контексты, сервисы и конфигурацию. Всё, что связано с
/// документами и окнами, живёт здесь и доступно через этот класс.
class DocumentsUiController : public CommandController {
	Q_OBJECT
public:
	DocumentsUiController(Resources* resources, QObject* parent = nullptr);
	~DocumentsUiController() override;

	/// Реестр типов документов и панелей.
	WidgetRegistry* widgets() const;

	/// Активная оболочка; указатель не владеет окном и может быть nullptr.
	MainWindow* mainWindow() const;
	void setMainWindow(MainWindow* window);

	/// Приводит контроллер контекста к UI-контроллеру. nullptr — контроллер
	/// не принадлежит UI-слою (например, консольное приложение).
	static DocumentsUiController* from(CommandController* controller);
	static DocumentsUiController* from(const std::shared_ptr<CommandContext>& context);

private:
	class Private;
	std::unique_ptr<Private> d;
};
