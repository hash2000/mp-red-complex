#include "Content/CollabModule/commands/collab_command.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"

namespace {

constexpr auto kActionHost = "host";
constexpr auto kActionJoin = "join";
constexpr auto kActionLeave = "leave";
constexpr auto kActionStatus = "status";

QString boolText(bool value) {
	return value ? QStringLiteral("да") : QStringLiteral("нет");
}

void printStatus(CommandController* controller, CollabService* service) {
	ConsoleTable table({ QStringLiteral("Параметр"), QStringLiteral("Значение") });
	table.addRow({ QStringLiteral("Активна"), boolText(service->isActive()) });
	table.addRow({ QStringLiteral("Роль"),
		service->isHosting() ? QStringLiteral("хост") : QStringLiteral("гость") });
	table.addRow({ QStringLiteral("Локальный peerId"),
		QString::fromLatin1(service->localPeerId()) });
	table.addRow({ QStringLiteral("Порт"), QString::number(service->localPort()) });
	table.addRow({ QStringLiteral("Пиров"), QString::number(service->peers().size()) });

	QStringList names;
	for (const auto& peer : service->peers()) {
		names.append(peer.displayName.isEmpty()
			? QString::fromLatin1(peer.id)
			: peer.displayName);
	}
	table.addRow({ QStringLiteral("Участники"), names.join(QStringLiteral(", ")) });
	table.addRow({ QStringLiteral("Символов"), QString::number(service->text()->length()) });
	table.addRow({ QStringLiteral("Фигур"), QString::number(service->board()->shapes().size()) });

	printConsole(controller, table);
}

} // namespace

CollabCommand::CollabCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabCommand::name() const {
	return QStringLiteral("collab");
}

QString CollabCommand::description() const {
	return QStringLiteral("Совместная работа: хост/подключение, статус, выход");
}

QString CollabCommand::help() const {
	return QStringLiteral(
		"collab action=host|join|leave|status[, port=<порт>][, address=<host:port>]"
		"[, password=<пароль>]\n"
		"  host   — поднять сессию и ждать пиров (port, по умолчанию 48630)\n"
		"  join   — подключиться к хосту по адресу host:port\n"
		"  leave  — завершить сессию\n"
		"  status — показать локальный peerId, порт, пиров и размер документа\n"
		"Документы: documents action=create, target=collab-text | collab-whiteboard");
}

bool CollabCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	auto* services = controller->services();
	auto* service = services ? services->get<CollabService>() : nullptr;
	if (!service) {
		controller->printError(QStringLiteral("collab: служба совместной работы недоступна"));
		return false;
	}

	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();
	if (action.isEmpty() || action == QLatin1String(kActionStatus)) {
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionLeave)) {
		service->leave();
		controller->printSuccess(QStringLiteral("Совместная сессия завершена."));
		return true;
	}

	const auto password = context->variable(QStringLiteral("password")).toString();

	if (action == QLatin1String(kActionHost)) {
		int defaultPort = SystemOptions::kCollabListenPortDefault;
		if (const auto global = controller->globalContext()) {
			defaultPort = global->variable(
				QString::fromLatin1(SystemOptions::kCollabListenPort),
				defaultPort).toInt();
		}
		const auto port = static_cast<quint16>(qBound(1,
			context->variable(QStringLiteral("port"), defaultPort).toInt(), 65535));
		QString error;
		if (!service->host(port, password, &error)) {
			controller->printError(QStringLiteral("collab host: %1").arg(error));
			return false;
		}

		controller->printSuccess(QStringLiteral(
			"Сессия запущена. peerId=%1, порт=%2. Документы: "
			"documents action=create, target=collab-text")
			.arg(QString::fromLatin1(service->localPeerId()))
			.arg(service->localPort()));
		return true;
	}

	if (action == QLatin1String(kActionJoin)) {
		const auto address = context->variable(QStringLiteral("address")).toString().trimmed();
		if (address.isEmpty()) {
			controller->printError(QStringLiteral("collab join: нужен address=host:port"));
			return false;
		}

		QString error;
		if (!service->join(address, password, &error)) {
			controller->printError(QStringLiteral("collab join: %1").arg(error));
			return false;
		}

		controller->printSuccess(QStringLiteral(
			"Подключение к %1 запущено. Откройте collab-text или collab-whiteboard.")
			.arg(address));
		return true;
	}

	controller->printError(QStringLiteral("collab: неизвестное действие '%1'").arg(action));
	return false;
}
