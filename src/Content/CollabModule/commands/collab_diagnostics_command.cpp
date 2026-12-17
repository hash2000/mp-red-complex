#include "Content/CollabModule/commands/collab_diagnostics_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Engine/console/console_table.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/services/services_registry.h"

#include <QJsonObject>

CollabDiagnosticsCommand::CollabDiagnosticsCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabDiagnosticsCommand::name() const {
	return QStringLiteral("collab-diagnostics");
}

QString CollabDiagnosticsCommand::description() const {
	return QStringLiteral("Сводка сети, сервисов, блокировок и метрик Collab");
}

QString CollabDiagnosticsCommand::help() const {
	return QStringLiteral("collab-diagnostics");
}

bool CollabDiagnosticsCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}
	auto* services = controller->services();
	auto* network = services ? services->get<CollabNetworkService>() : nullptr;
	auto* host = services ? services->get<CollabHostService>() : nullptr;
	if (!network || !host) {
		controller->printError(QStringLiteral(
			"collab-diagnostics: сетевые службы недоступны"));
		return false;
	}

	ConsoleTable summary({ QStringLiteral("Поле"), QStringLiteral("Значение") });
	summary.addRow({ QStringLiteral("Сеть"),
		network->isRunning() ? QStringLiteral("включена") : QStringLiteral("выключена") });
	summary.addRow({ QStringLiteral("E2E"),
		network->isE2EEnabled() ? QStringLiteral("обязательно") : QStringLiteral("выключено") });
	summary.addRow({ QStringLiteral("Порт"), QString::number(network->localPort()) });
	summary.addRow({ QStringLiteral("PeerId"),
		QString::fromLatin1(network->localPeerId().toHex().left(16)) });
	summary.addRow({ QStringLiteral("Подключено"),
		QString::number(network->peers().size()) });
	summary.addRow({ QStringLiteral("Рядом"),
		QString::number(network->discoveredPeers().size()) });
	summary.addRow({ QStringLiteral("Сервисов"),
		QString::number(host->services().size()) });
	summary.addRow({ QStringLiteral("Каталог"),
		QString::number(host->catalogRevision()) });
	summary.addRow({ QStringLiteral("Аренд блокировок"),
		QString::number(host->locks().size()) });
	summary.addRow({ QStringLiteral("Подключённых сервисов"),
		QString::number(host->joinedServices().size()) });
	controller->print(summary);

	for (const auto& descriptor : host->services()) {
		ConsoleTable service({ QStringLiteral("Сервис"), QStringLiteral("Значение") });
		service.addRow({ QStringLiteral("ID"), descriptor.id });
		service.addRow({ QStringLiteral("Имя"), descriptor.name });
		service.addRow({ QStringLiteral("Включён"),
			descriptor.enabled ? QStringLiteral("да") : QStringLiteral("нет") });
		service.addRow({ QStringLiteral("Эпоха"),
			QString::number(descriptor.authority.epoch) });
		service.addRow({ QStringLiteral("Политика"),
			QString::number(host->accessPolicy(descriptor.id).revision()) });
		int presenceCount = 0;
	if (!descriptor.document.id.isEmpty()) {
		const auto& document = descriptor.document;
			presenceCount += host->presence(descriptor.id, document.id).size();
		}
		service.addRow({ QStringLiteral("Presence"),
			QString::number(presenceCount) });
		const auto authority = host->authority(descriptor.id);
		if (authority) {
			service.addRow({ QStringLiteral("Ведущий"), authority->leader() });
		}
		controller->print(service);
	}

	if (auto* metrics = MetricsService::active()) {
		const MetricSnapshot snapshot = metrics->snapshot();
		ConsoleTable table({ QStringLiteral("Метрика"), QStringLiteral("Значение") });
		for (const auto& point : snapshot.points) {
			if (!point.name.startsWith(QStringLiteral("redcomplex.collab."))) {
				continue;
			}
			const QString value = point.isGauge
				? QString::number(point.doubleValue) : QString::number(point.intValue);
			table.addRow({ point.name, value });
		}
		controller->print(table);
	}
	return true;
}
