#include "Content/CollabModule/commands/collab_network_command.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

namespace {

constexpr auto kActionEnable = "enable";
constexpr auto kActionDisable = "disable";
constexpr auto kActionStatus = "status";
constexpr auto kActionRefresh = "refresh";
constexpr auto kActionConnect = "connect";
constexpr auto kActionDisconnect = "disconnect";
constexpr auto kActionDiscovery = "discovery";
constexpr auto kActionNat = "nat";

QString boolText(bool value) {
	return value ? QStringLiteral("да") : QStringLiteral("нет");
}

void printStatus(CommandController* controller, CollabNetworkService* service) {
	ConsoleTable table({ QStringLiteral("Параметр"), QStringLiteral("Значение") });
	table.addRow({ QStringLiteral("Сеть включена"),
		boolText(service->isNetworkEnabled()) });
	table.addRow({ QStringLiteral("Транспорт"), boolText(service->isRunning()) });
	table.addRow({ QStringLiteral("Локальный peerId"),
		QString::fromLatin1(service->localPeerId()) });
	table.addRow({ QStringLiteral("Порт"), QString::number(service->localPort()) });
	table.addRow({ QStringLiteral("Пиров"), QString::number(service->peers().size()) });
	table.addRow({ QStringLiteral("Рядом"),
		QString::number(service->discoveredPeers().size()) });
	table.addRow({ QStringLiteral("Автообнаружение"),
		boolText(service->isDiscoveryEnabled()) });
	table.addRow({ QStringLiteral("NAT"), service->natStatusText() });
	if (!service->externalEndpointText().isEmpty()) {
		table.addRow({ QStringLiteral("Внешний адрес"), service->externalEndpointText() });
	}
	if (!service->manualExternalAddress().isEmpty()) {
		table.addRow({ QStringLiteral("Внешний адрес вручную"), service->manualExternalAddress() });
	}
	printConsole(controller, table);
}

} // namespace

CollabNetworkCommand::CollabNetworkCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabNetworkCommand::name() const {
	return QStringLiteral("collab-network");
}

QString CollabNetworkCommand::description() const {
	return QStringLiteral("Сетевой режим узла: включение, статус, подключения");
}

QString CollabNetworkCommand::help() const {
	return QStringLiteral(
		"collab-network action=enable|disable|status|refresh\n"
		"collab-network action=discovery, value=true|false\n"
		"collab-network action=nat[, mode=off|auto][, external=<host:port>|\"\"]\n"
		"collab-network action=connect|disconnect[, address=<host:port>]"
		"[, password=<пароль>][, peer=<peerId>]\n"
		"  enable  — включить сетевой режим и поднять транспорт узла\n"
		"  disable — выключить режим и закрыть порт\n"
		"  status  — состояние, peerId, порт, подключения, соседи и NAT\n"
		"  discovery — включить или выключить автообнаружение в локальной сети\n"
		"  nat — статус NAT; mode=off|auto — режим UPnP/NAT-PMP; external=<host:port> — задать внешний адрес вручную (external=\"\" — сброс)\n"
		"  connect — подключиться по host:port, [IPv6]:port, доменному имени или p2p:<peerId>\n"
		"  disconnect — отключиться от пира или от всех");
}

bool CollabNetworkCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	auto* services = controller->services();
	auto* service = services ? services->get<CollabNetworkService>() : nullptr;
	if (!service) {
		controller->printError(QStringLiteral("collab-network: служба сети недоступна"));
		return false;
	}

	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();
	if (action.isEmpty() || action == QLatin1String(kActionStatus)) {
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionRefresh)) {
		service->refreshPeers();
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionEnable)
		|| action == QLatin1String(kActionDisable)) {
		const bool enabled = action == QLatin1String(kActionEnable);
		QString error;
		if (!service->setEnabled(enabled, &error)) {
			controller->printError(QStringLiteral("collab-network %1: %2")
				.arg(action, error));
			return false;
		}
		controller->printSuccess(enabled
			? QStringLiteral("Сетевой режим включён.")
			: QStringLiteral("Сетевой режим выключен."));
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionDiscovery)) {
		const QString value = context->variable(QStringLiteral("value"))
			.toString().trimmed().toLower();
		if (value != QStringLiteral("true") && value != QStringLiteral("false")) {
			controller->printError(QStringLiteral(
				"collab-network discovery: нужен value=true|false"));
			return false;
		}
		QString error;
		const bool enabled = value == QStringLiteral("true");
		if (!service->setDiscoveryEnabled(enabled, &error)) {
			controller->printError(QStringLiteral("collab-network discovery: %1")
				.arg(error));
			return false;
		}
		controller->printSuccess(enabled
			? QStringLiteral("Автообнаружение включено.")
			: QStringLiteral("Автообнаружение выключено."));
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionNat)) {
		if (context->hasVariable(QStringLiteral("external"))) {
			QString error;
			const QString external = context->variable(QStringLiteral("external")).toString();
			if (!service->setManualExternalAddress(external, &error)) {
				controller->printError(QStringLiteral("collab-network nat external: %1").arg(error));
				return false;
			}
		}
		const QString mode = context->variable(QStringLiteral("mode")).toString().trimmed();
		if (!mode.isEmpty()) {
			QString error;
			if (!service->setNatMode(mode, &error)) {
				controller->printError(QStringLiteral("collab-network nat: %1").arg(error));
				return false;
			}
			controller->printSuccess(QStringLiteral("NAT-режим изменён: %1").arg(service->natMode()));
		}
		printStatus(controller, service);
		return true;
	}

	if (action == QLatin1String(kActionConnect)) {
		const auto address = context->variable(QStringLiteral("address"))
			.toString().trimmed();
		if (address.isEmpty()) {
			controller->printError(QStringLiteral("collab-network connect: нужен address=host:port"));
			return false;
		}
		const auto password = context->variable(QStringLiteral("password")).toString();
		QString error;
		if (!service->connectTo(address, password, &error)) {
			controller->printError(QStringLiteral("collab-network connect: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Подключение к %1 запущено.").arg(address));
		return true;
	}

	if (action == QLatin1String(kActionDisconnect)) {
		const auto peer = context->variable(QStringLiteral("peer")).toString().trimmed();
		if (peer.isEmpty()) {
			service->disconnectAll();
			controller->printSuccess(QStringLiteral("Все подключения завершены."));
		}
		else {
			service->disconnectPeer(peer.toLatin1());
			controller->printSuccess(QStringLiteral("Подключение завершено: %1").arg(peer));
		}
		return true;
	}

	controller->printError(QStringLiteral("collab-network: неизвестное действие '%1'")
		.arg(action));
	return false;
}
