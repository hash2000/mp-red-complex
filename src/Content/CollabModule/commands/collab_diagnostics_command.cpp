#include "Content/CollabModule/commands/collab_diagnostics_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QJsonDocument>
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
	return QStringLiteral(
		"collab-diagnostics [format=table|json] — сводка сети, discovery, NAT, сервисов, аренд, presence и метрик redcomplex.collab.*.\n"
		"format=json (по умолчанию format=table) выводит одну строку компактного JSON без токенов, ключей, матриц ACL и содержимого документов.");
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

	const QString format = context->variable(QStringLiteral("format"), QStringLiteral("table"))
		.toString().trimmed().toLower();
	if (format == QLatin1String("json")) {
		const QJsonObject summary = host->diagnosticSummary();
		controller->print(QString::fromUtf8(
			QJsonDocument(summary).toJson(QJsonDocument::Compact)));
		return true;
	}

	const auto natInfo = network->natMapping();
	ConsoleTable summary({ QStringLiteral("Поле"), QStringLiteral("Значение") });
	summary.addRow({ QStringLiteral("Сеть"),
		network->isRunning() ? QStringLiteral("включена") : QStringLiteral("выключена") });
	summary.addRow({ QStringLiteral("E2E"),
		network->isE2EEnabled() ? QStringLiteral("обязательно") : QStringLiteral("выключено") });
	summary.addRow({ QStringLiteral("collab.discovery (факт/глоб.)"),
		QStringLiteral("%1 / %2").arg(network->isDiscoveryEnabled() ? QStringLiteral("вкл") : QStringLiteral("выкл"))
			.arg(context->variable(QStringLiteral("collab.discovery"), false).toBool()
				? QStringLiteral("true") : QStringLiteral("false")) });
	summary.addRow({ QStringLiteral("NAT"),
		QStringLiteral("%1 (%2), mapped=%3, cgnat/double=%4").arg(network->natMode())
			.arg(natInfo.status).arg(natInfo.mapped ? QStringLiteral("да") : QStringLiteral("нет"))
			.arg(natInfo.cgnatOrDoubleNat ? QStringLiteral("да") : QStringLiteral("нет")) });
	if (natInfo.mapped && natInfo.externalPort > 0) {
		summary.addRow({ QStringLiteral("Внешний адрес NAT"),
			QStringLiteral("%1:%2").arg(natInfo.externalAddress.toString()).arg(natInfo.externalPort) });
	}
	summary.addRow({ QStringLiteral("Сессий через relay"),
		QString::number(network->relayedSessionCount()) });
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
	printConsole(controller, summary);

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
			service.addRow({ QStringLiteral("Статус авторитета"),
				authorityStatusName(authority->status()) });
		}
		service.addRow({ QStringLiteral("Копия резерва"),
			host->hasStandbyCopy(descriptor.id) ? QStringLiteral("есть") : QStringLiteral("нет") });
		service.addRow({ QStringLiteral("Fanout"),
			QStringLiteral("%1, relays=%2").arg(host->isFanoutTreeActive(descriptor.id)
				? QStringLiteral("relay-tree") : QStringLiteral("star"))
				.arg(host->fanoutActiveRelayCount(descriptor.id)) });
		printConsole(controller, service);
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
		printConsole(controller, table);
	}
	return true;
}
