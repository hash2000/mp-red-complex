#include "Content/SystemRouter/commands/system_router_routes_command.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

/// Свойства узла в виде JSON: значение и mime-типы.
QString nodeProperties(const TreeNodePtr& node) {
	if (!node) {
		return {};
	}

	QJsonObject data;
	const auto values = node->properties();
	for (auto it = values.constBegin(); it != values.constEnd(); it++) {
		QJsonObject property;
		property.insert(QStringLiteral("mime"),
			QJsonArray::fromStringList(node->propertyMimeTypes(it.key())));

		property.insert(QStringLiteral("value"), QJsonValue::fromVariant(it.value()));

		data.insert(it.key(), property);
	}

	return QString::fromUtf8(
		QJsonDocument(data).toJson(QJsonDocument::Compact));
}

} // namespace

SystemRouterRoutesCommand::SystemRouterRoutesCommand(QObject* parent)
	: ICommand(parent) {
}

SystemRouterRoutesCommand::~SystemRouterRoutesCommand() = default;

QString SystemRouterRoutesCommand::name() const {
	return QStringLiteral("system-router-routes");
}

QString SystemRouterRoutesCommand::description() const {
	return QStringLiteral("Выводит таблицу всех узлов SystemRouter");
}

QString SystemRouterRoutesCommand::help() const {
	return QStringLiteral(
		"system-router-routes\n"
		"Выводит таблицу со всеми записями nodes: id, parent_id, name, "
		"properties (свойства узла).");
}

bool SystemRouterRoutesCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	auto* controller = context->commandController();
	auto* services = controller->services();
	auto* routerService = services ? services->get<SystemRouterService>() : nullptr;
	if (!routerService) {
		controller->printError(QStringLiteral(
			"Сервис системного маршрутизатора недоступен"));
		return false;
	}

	const auto nodes = routerService->allNodes();
	if (!routerService->lastError().isEmpty()) {
		controller->printError(routerService->lastError());
		return false;
	}

	ConsoleTable table({ QStringLiteral("id"), QStringLiteral("parent_id"),
		QStringLiteral("name"), QStringLiteral("properties") });
	for (const auto& node : nodes) {
		table.addRow({
			node->id(),
			node->parentId(),
			node->name(),
			nodeProperties(node)
			});
	}

	printConsole(controller, table);
	return true;
}
