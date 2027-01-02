#include "Content/SystemRouter/commands/system_router_save_node_command.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_save_node_dialog.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/documents/document_state_commands.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"

#include <QThread>

namespace {

/// Контекст, состояние которого сохраняется: параметр `context` (namespace)
/// либо вызывающая сторона.
std::shared_ptr<CommandContext> sourceContext(
	const std::shared_ptr<CommandContext>& commandContext) {
	if (!commandContext) {
		return nullptr;
	}

	const QString requested = commandContext->variable(QStringLiteral("context"))
		.toString().trimmed();
	if (requested.isEmpty()) {
		const auto parent = commandContext->parentContext();
		return parent ? parent : commandContext;
	}

	QString nameSpace = requested;
	if (!nameSpace.startsWith(QLatin1Char('.'))) {
		nameSpace.prepend(QLatin1Char('.'));
	}

	return commandContext->context(nameSpace);
}

} // namespace

SystemRouterSaveNodeCommand::SystemRouterSaveNodeCommand(QObject* parent)
	: ICommand(parent) {
}

SystemRouterSaveNodeCommand::~SystemRouterSaveNodeCommand() = default;

QString SystemRouterSaveNodeCommand::name() const {
	return QString::fromLatin1(DocumentStateCommands::kSaveNode);
}

QString SystemRouterSaveNodeCommand::description() const {
	return QStringLiteral("Сохраняет состояние документа в узел SystemRouter");
}

QString SystemRouterSaveNodeCommand::help() const {
	return QStringLiteral(
		"system-router-save-node context=<namespace>\n"
		"Открывает диалог сохранения состояния документа в узел маршрутизатора:\n"
		"слева дерево узлов (выбор базы, создание/удаление/переименование),\n"
		"справа глиф узла и переменные контекста (по умолчанию отмечены\n"
		"параметры восстановления из метаданных типа документа), ниже —\n"
		"параметры выбранного узла.\n"
		"В узел записываются отмеченные переменные, глиф и команда\n"
		"`documents action=create, target=<класс документа>`; признак\n"
		"application/x-mp-context-variable получают только параметры\n"
		"восстановления, поэтому запуск узла открывает виджет с ними.\n"
		"context — namespace контекста документа; по умолчанию вызывающая сторона.");
}

bool SystemRouterSaveNodeCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = DocumentsUiController::from(context);
	if (!controller) {
		return false;
	}

	auto* window = controller->mainWindow();
	if (!window) {
		controller->printError(QStringLiteral(
			"Сохранение узла доступно только в окне приложения"));
		return false;
	}

	if (window->thread() != QThread::currentThread()) {
		controller->printError(QStringLiteral(
			"Сохранение узла выполняется только в GUI-потоке"));
		return false;
	}

	auto* services = controller->services();
	auto* routerService = services ? services->get<SystemRouterService>() : nullptr;
	if (!routerService) {
		controller->printError(QStringLiteral(
			"Сервис системного маршрутизатора недоступен"));
		return false;
	}

	const auto source = sourceContext(context);
	if (!source) {
		controller->printError(QStringLiteral(
			"Не найден контекст документа: проверьте параметр context"));
		return false;
	}

	SystemRouterSaveNodeDialog dialog(routerService, source, window);
	if (dialog.exec() != QDialog::Accepted) {
		// Отмена — не ошибка: пользователь просто закрыл диалог.
		return true;
	}

	controller->printSuccess(QStringLiteral("Состояние документа сохранено в узел «%1»")
		.arg(dialog.savedNodeName()));
	return true;
}
