#include "Content/CollabModule/commands/collab_invite_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QDateTime>

CollabInviteCommand::CollabInviteCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabInviteCommand::name() const {
	return QStringLiteral("collab-invite");
}

QString CollabInviteCommand::description() const {
	return QStringLiteral("Приглашения в сервис Collab");
}

QString CollabInviteCommand::help() const {
	return QStringLiteral(
		"collab-invite action=create, service=<id>, role=guest|member|moderator,"
		" [ttl=3600], [uses=1]\n"
		"collab-invite action=list, [service=<id>]\n"
		"collab-invite action=open, [service=<id>]\n"
		"collab-invite action=revoke, jti=<id>\n"
		"collab-invite action=verify, token=<base64url>\n"
		"collab-invite action=accept, address=host:port, token=<base64url>");
}

bool CollabInviteCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}
	auto* services = controller->services();
	auto* host = services ? services->get<CollabHostService>() : nullptr;
	if (!host) {
		controller->printError(QStringLiteral("collab-invite: служба сервисов недоступна"));
		return false;
	}
	const QString action = context->variable(QStringLiteral("action"),
		QStringLiteral("list")).toString().trimmed().toLower();

	if (action == QStringLiteral("create")) {
		const QString serviceId = context->variable(QStringLiteral("service"))
			.toString().trimmed();
		const auto role = serviceRoleFromName(context->variable(
			QStringLiteral("role"), QStringLiteral("guest")).toString());
		if (serviceId.isEmpty() || !role || *role == ServiceRole::Owner) {
			controller->printError(QStringLiteral(
				"collab-invite: нужны service и role=guest|member|moderator."));
			return false;
		}
		const int ttl = context->variable(QStringLiteral("ttl"), 3600).toInt();
		const int uses = context->variable(QStringLiteral("uses"), 1).toInt();
		QString token;
		QString error;
		if (!host->createInvite(serviceId, *role, ttl, uses, &token, &error)) {
			controller->printError(QStringLiteral("collab-invite: %1").arg(error));
			return false;
		}
		controller->print(token);
		return true;
	}

	if (action == QStringLiteral("list")) {
		const QString serviceId = context->variable(QStringLiteral("service"))
			.toString().trimmed();
		ConsoleTable table({ QStringLiteral("JTI"), QStringLiteral("Сервис"),
			QStringLiteral("Роль"), QStringLiteral("Статус"),
			QStringLiteral("Использовано"), QStringLiteral("Истекает") });
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		for (const auto& invite : host->invites(serviceId)) {
			table.addRow({ invite.jti, invite.serviceId, invite.role,
				inviteStatusTitle(inviteStatus(invite, now)),
				QStringLiteral("%1/%2").arg(invite.uses).arg(invite.maxUses),
				QDateTime::fromMSecsSinceEpoch(invite.expiresAtMs)
					.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) });
		}
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("open")) {
		const QString serviceId = context->variable(QStringLiteral("service"))
			.toString().trimmed();
		controller->executeCommand(QStringLiteral("documents"), {
			{ QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("target"), QStringLiteral("collab-invites") },
			{ QStringLiteral("collab.service"), serviceId }
		});
		controller->printSuccess(QStringLiteral("Документ приглашений открыт."));
		return true;
	}

	if (action == QStringLiteral("revoke")) {
		const QString jti = context->variable(QStringLiteral("jti"))
			.toString().trimmed();
		QString error;
		if (!host->revokeInvite(jti, &error)) {
			controller->printError(QStringLiteral("collab-invite: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Приглашение отозвано."));
		return true;
	}

	if (action == QStringLiteral("verify")) {
		InvitePayload payload;
		QString error;
		if (!host->verifyInvite(context->variable(QStringLiteral("token"))
			.toString(), &payload, &error)) {
			controller->printError(QStringLiteral("collab-invite: %1").arg(error));
			return false;
		}
		ConsoleTable table({ QStringLiteral("Поле"), QStringLiteral("Значение") });
		table.addRow({ QStringLiteral("Сервис"), payload.serviceId });
		table.addRow({ QStringLiteral("Роль"), payload.role });
		table.addRow({ QStringLiteral("JTI"), payload.jti });
		table.addRow({ QStringLiteral("Использований"), QString::number(payload.maxUses) });
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("accept")) {
		const QString address = context->variable(QStringLiteral("address"))
			.toString().trimmed();
		const QString token = context->variable(QStringLiteral("token"))
			.toString().trimmed();
		QString error;
		if (!host->acceptInvite(address, token, &error)) {
			controller->printError(QStringLiteral("collab-invite: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Приглашение принято."));
		return true;
	}

	controller->printError(QStringLiteral("collab-invite: неизвестное действие."));
	return false;
}
