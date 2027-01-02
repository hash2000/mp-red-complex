#include "Content/CollabModule/commands/collab_service_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/Net/net_types.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QHostAddress>
#include <QPointer>
#include <QTimer>

namespace {

constexpr auto kActionList = "list";
constexpr auto kActionStatus = "status";
constexpr auto kActionCreate = "create";
constexpr auto kActionEnable = "enable";
constexpr auto kActionDisable = "disable";
constexpr auto kActionRemove = "remove";
constexpr auto kActionRename = "rename";
constexpr auto kActionPort = "port";
constexpr auto kActionJoin = "join";
constexpr auto kActionLeave = "leave";
constexpr auto kActionRemote = "remote";
constexpr auto kActionJoined = "joined";

QString boolText(bool value) {
	return value ? QStringLiteral("да") : QStringLiteral("нет");
}

void printServices(CommandController* controller, CollabHostService* host) {
	ConsoleTable table({ QStringLiteral("ID"), QStringLiteral("Имя"),
		QStringLiteral("Включён"), QStringLiteral("Документы") });
	for (const auto& descriptor : host->services()) {
		table.addRow({
			descriptor.id.left(8),
			descriptor.name,
			boolText(descriptor.enabled),
		descriptor.document.id.isEmpty() ? QStringLiteral("0") : QStringLiteral("1"),
		});
	}
	printConsole(controller, table);
	controller->print(QStringLiteral("Ревизия каталога: %1, опубликовано: %2")
		.arg(host->catalogRevision())
		.arg(host->advertisedCatalog().services().size()));
	if (!host->joinedServices().isEmpty()) {
		controller->print(QStringLiteral("Подключённые сервисы: %1")
			.arg(host->joinedServices().join(QStringLiteral(", "))));
	}
}

void printRemote(CommandController* controller, CollabHostService* host) {
	ConsoleTable table({ QStringLiteral("Пир"), QStringLiteral("ID"),
		QStringLiteral("Имя"), QStringLiteral("Документы") });
	bool any = false;
	for (const auto& peer : host->peersWithCatalog()) {
		const auto catalog = host->remoteCatalog(peer);
		if (!catalog) {
			continue;
		}
		for (const auto& descriptor : catalog->services()) {
			table.addRow({
				QString::fromLatin1(peer.toHex().left(8)),
				descriptor.id.left(8),
				descriptor.name,
		descriptor.document.id.isEmpty() ? QStringLiteral("0") : QStringLiteral("1"),
			});
			any = true;
		}
	}
	if (!any) {
		controller->print(QStringLiteral("Каталогов соседей нет."));
		return;
	}
	printConsole(controller, table);
}

} // namespace

CollabServiceCommand::CollabServiceCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabServiceCommand::name() const {
	return QStringLiteral("collab-service");
}

QString CollabServiceCommand::description() const {
	return QStringLiteral("Сервисы узла: создание, включение, параметры");
}

QString CollabServiceCommand::help() const {
	return QStringLiteral(
		"collab-service action=list|status\n"
		"collab-service action=create, name=..., class=collab-whiteboard,"
		" document=..., title=..., storage-kind=file, storage-ref=...\n"
		"collab-service action=enable|disable|remove, id=<serviceId>\n"
		"collab-service action=rename, id=..., name=...\n"
		"collab-service action=port, id=..., mode=inherit|fixed, port=...\n"
		"collab-service action=remote\n"
		"collab-service action=joined\n"
		"collab-service action=join, peer=<hex>, service=<id>, [document=<id>]\n"
		"collab-service action=join, address=<host:port>, service=<id>, [document=<id>]\n"
		"collab-service action=leave, service=<id>");
}

bool CollabServiceCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	auto* services = controller->services();
	auto* host = services ? services->get<CollabHostService>() : nullptr;
	if (!host) {
		controller->printError(QStringLiteral("collab-service: служба сервисов недоступна"));
		return false;
	}

	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();
	if (action.isEmpty() || action == QLatin1String(kActionList)
		|| action == QLatin1String(kActionStatus)) {
		printServices(controller, host);
		return true;
	}
	if (action == QLatin1String(kActionRemote)) {
		printRemote(controller, host);
		return true;
	}
	if (action == QLatin1String(kActionJoined)) {
		if (host->joinedServices().isEmpty()) {
			controller->print(QStringLiteral("Подключённых сервисов нет."));
			return true;
		}
		ConsoleTable table({ QStringLiteral("Сервис"), QStringLiteral("Пир") });
		for (const auto& serviceId : host->joinedServices()) {
			table.addRow({
				serviceId,
				QString::fromLatin1(host->serviceHostPeer(serviceId).toHex().left(8)),
			});
		}
		printConsole(controller, table);
		return true;
	}
	if (action == QLatin1String(kActionJoin)) {
		const QString peerText = context->variable(QStringLiteral("peer"))
			.toString().trimmed();
		const QString addressText = context->variable(QStringLiteral("address"))
			.toString().trimmed();
		const QString serviceId = context->variable(QStringLiteral("service"))
			.toString().trimmed();
		const QString documentId = context->variable(QStringLiteral("document"))
			.toString().trimmed();
		if (serviceId.isEmpty()) {
			controller->printError(QStringLiteral(
				"collab-service join: нужен service=<id>"));
			return false;
		}
		QString error;
		if (!addressText.isEmpty()) {
			const int colon = addressText.lastIndexOf(QLatin1Char(':'));
			if (colon <= 0 || colon == addressText.size() - 1) {
				controller->printError(QStringLiteral(
					"collab-service join: address должен быть host:port"));
				return false;
			}
			QString hostPart = addressText.left(colon).trimmed();
			if (hostPart.startsWith(QLatin1Char('[')) && hostPart.endsWith(QLatin1Char(']'))) {
				hostPart = hostPart.mid(1, hostPart.size() - 2);
			}
			bool portOk = false;
			const int port = addressText.mid(colon + 1).toInt(&portOk);
			QHostAddress address;
			if (hostPart.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0) {
				address = QHostAddress::LocalHost;
			}
			else {
				address.setAddress(hostPart);
			}
			CollabNetworkService* network = host->network();
			if (!network || !portOk || port <= 0 || port > 65535 || address.isNull()) {
				controller->printError(QStringLiteral(
					"collab-service join: сеть выключена или неверный address"));
				return false;
			}
			if (!network->isRunning()) {
				if (!network->setEnabled(true, &error)) {
					controller->printError(QStringLiteral("collab-service join: %1").arg(error));
					return false;
				}
			}
			const QString password = context->variable(QStringLiteral("password")).toString();
			network->connectTo(address, static_cast<quint16>(port), password, &error);
			const QPointer<CommandController> guard = controller;
			const QPointer<CollabHostService> hostGuard = host;
			auto* timer = new QTimer(host);
			timer->setInterval(50);
			auto elapsed = std::make_shared<qint64>(0);
			QObject::connect(timer, &QTimer::timeout, timer,
				[guard, hostGuard, timer, elapsed, address, port, serviceId, documentId]() {
					*elapsed += 50;
					if (!hostGuard || !hostGuard->network()) {
						timer->stop();
						timer->deleteLater();
						return;
					}
					const auto peers = hostGuard->network()->peers();
					for (const auto& session : peers) {
						if (session.port != 0 && session.port != port) {
							continue;
						}
						const auto catalog = hostGuard->remoteCatalog(session.id);
						if (!catalog || !catalog->service(serviceId).has_value()) {
							continue;
						}
						QString joinError;
						const bool ok = hostGuard->joinService(session.id, serviceId, documentId, &joinError);
						timer->stop();
						timer->deleteLater();
						if (guard) {
							if (ok) {
								guard->printSuccess(QStringLiteral("Сервис подключён: %1").arg(serviceId));
							}
							else {
								guard->printError(QStringLiteral("collab-service join: %1").arg(joinError));
							}
						}
						return;
					}
					if (*elapsed >= 5000) {
						timer->stop();
						timer->deleteLater();
						if (guard) {
							guard->printError(QStringLiteral(
								"collab-service join: сервис не найден в каталоге сервера по адресу %1:%2")
								.arg(address.toString()).arg(port));
						}
					}
				});
			timer->start();
			controller->print(QStringLiteral("Подключение к %1 ...").arg(addressText));
			return true;
		}
		PeerId peer = normalizePeerId(peerText.toLatin1());
		if (peer.isEmpty()) {
			peer = QByteArray::fromHex(peerText.toLatin1());
		}
		if (peer.isEmpty()) {
			controller->printError(QStringLiteral(
				"collab-service join: нужны peer=<hex> или address=<host:port>"));
			return false;
		}
		if (!host->joinService(peer, serviceId, documentId, &error)) {
			controller->printError(QStringLiteral("collab-service join: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис подключён: %1").arg(serviceId));
		return true;
	}
	if (action == QLatin1String(kActionLeave)) {
		QString serviceId = context->variable(QStringLiteral("service"))
			.toString().trimmed();
		if (serviceId.isEmpty()) {
			serviceId = context->variable(QStringLiteral("id")).toString().trimmed();
		}
		if (serviceId.isEmpty() || !host->leaveService(serviceId)) {
			controller->printError(QStringLiteral("collab-service leave: сервис не подключён."));
			return false;
		}
		controller->printSuccess(QStringLiteral("Подключение к сервису закрыто."));
		return true;
	}

	if (action == QLatin1String(kActionCreate)) {
		const QString name = context->variable(QStringLiteral("name")).toString().trimmed();
		const QString documentClass = context->variable(QStringLiteral("class"),
			QStringLiteral("collab-whiteboard")).toString().trimmed();
		const QString documentId = context->variable(QStringLiteral("document"))
			.toString().trimmed();
		const QString title = context->variable(QStringLiteral("title"), documentId)
			.toString().trimmed();
		const QString storageKind = context->variable(QStringLiteral("storage-kind"),
			QStringLiteral("file")).toString().trimmed();
		const QString storageRef = context->variable(QStringLiteral("storage-ref"))
			.toString().trimmed();
		if (documentId.isEmpty() || storageRef.isEmpty()) {
			controller->printError(QStringLiteral(
				"collab-service create: нужны document=<id> и storage-ref=<путь или буфер>"));
			return false;
		}
		QString id;
		QString error;
		if (!host->shareDocument(documentClass, documentId, title, name,
			storageKind, storageRef, &id, &error)) {
			controller->printError(QStringLiteral("collab-service create: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис создан: %1 (%2)").arg(name, id));
		return true;
	}

	const QString id = context->variable(QStringLiteral("id")).toString().trimmed();
	if (id.isEmpty()) {
		controller->printError(QStringLiteral("collab-service: нужен id=<serviceId>"));
		return false;
	}

	QString error;
	if (action == QLatin1String(kActionEnable) || action == QLatin1String(kActionDisable)) {
		const bool enabled = action == QLatin1String(kActionEnable);
		if (!host->setEnabled(id, enabled, &error)) {
			controller->printError(QStringLiteral("collab-service %1: %2").arg(action, error));
			return false;
		}
		controller->printSuccess(enabled
			? QStringLiteral("Сервис включён.")
			: QStringLiteral("Сервис выключен."));
		return true;
	}

	if (action == QLatin1String(kActionRemove)) {
		if (!host->removeService(id, &error)) {
			controller->printError(QStringLiteral("collab-service remove: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис удалён."));
		return true;
	}

	const auto existing = host->service(id);
	if (!existing) {
		controller->printError(QStringLiteral("collab-service: сервис %1 не найден.").arg(id));
		return false;
	}
	ServiceDescriptor updated = *existing;

	if (action == QLatin1String(kActionRename)) {
		const QString name = context->variable(QStringLiteral("name")).toString().trimmed();
		if (name.isEmpty()) {
			controller->printError(QStringLiteral("collab-service rename: нужен name=..."));
			return false;
		}
		updated.name = name;
		if (!host->updateService(updated, &error)) {
			controller->printError(QStringLiteral("collab-service rename: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис переименован."));
		return true;
	}

	if (action == QLatin1String(kActionPort)) {
		const QString modeText = context->variable(QStringLiteral("mode"),
			QStringLiteral("inherit")).toString().trimmed();
		const auto mode = servicePortModeFromName(modeText);
		if (!mode) {
			controller->printError(QStringLiteral("collab-service port: неизвестный режим %1")
				.arg(modeText));
			return false;
		}
		updated.portMode = *mode;
		const int port = context->variable(QStringLiteral("port"), 0).toInt();
		if (port < 0 || port > 65535) {
			controller->printError(QStringLiteral("collab-service port: порт вне диапазона."));
			return false;
		}
		if (*mode == ServicePortMode::Fixed && port == 0) {
			controller->printError(QStringLiteral("collab-service port: для fixed нужен port=..."));
			return false;
		}
		updated.port = static_cast<quint16>(port);
		if (!host->updateService(updated, &error)) {
			controller->printError(QStringLiteral("collab-service port: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Порт сервиса обновлён."));
		return true;
	}

	controller->printError(QStringLiteral("collab-service: неизвестное действие '%1'")
		.arg(action));
	return false;
}
