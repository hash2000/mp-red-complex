#include "Content/CollabModule/commands/collab_authority_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

namespace {

QString statusText(AuthorityStatus status) {
	return authorityStatusName(status);
}

} // namespace

CollabAuthorityCommand::CollabAuthorityCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabAuthorityCommand::name() const {
	return QStringLiteral("collab-authority");
}

QString CollabAuthorityCommand::description() const {
	return QStringLiteral("Авторитет сервиса: ведущий, эпоха, кворумные выборы и заместители");
}

QString CollabAuthorityCommand::help() const {
	return QStringLiteral(
		"collab-authority action=status, service=<id>\n"
		"collab-authority action=standby, service=<id>, subject=user:<hash>, mode=hot|cold[, priority=0]\n"
		"collab-authority action=unstandby, service=<id>, subject=user:<hash>\n"
		"collab-authority action=promote, service=<id>[, force=true]\n"
		"collab-authority action=transfer, service=<id>, to=user:<hash>|peer:<hex>\n"
		"collab-authority action=handback, service=<id>[, accept=true|false]\n"
		"  standby — назначить заместителя (hot — активная копия, cold — снимок на диске; "
		"требуется согласие collab.autoStandby/кнопки в «Сервисе»)\n"
		"  promote — ручной подъём резерва только при недоступном ведущем/NoLeader "
		"(пара «ведущий+заместитель» без кворума требует явного ручного решения; force=true — обход)\n"
		"  transfer — двухфазная передача ведущего hot-заместителю\n"
		"  handback — запрос владельца на возврат; на текущем ведущем accept=true|false отвечает на запрос");
}

bool CollabAuthorityCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}
	auto* services = controller->services();
	auto* host = services ? services->get<CollabHostService>() : nullptr;
	if (!host) {
		controller->printError(QStringLiteral("collab-authority: служба сервисов недоступна"));
		return false;
	}
	const QString action = context->variable(QStringLiteral("action"),
		QStringLiteral("status")).toString().trimmed().toLower();
	const QString serviceId = context->variable(QStringLiteral("service"))
		.toString().trimmed();
	if (serviceId.isEmpty()) {
		controller->printError(QStringLiteral("collab-authority: нужен service=<id>"));
		return false;
	}

	if (action == QStringLiteral("status")) {
		const auto state = host->authority(serviceId);
		if (!state) {
			controller->printError(QStringLiteral("collab-authority: сервис %1 не активен.")
				.arg(serviceId));
			return false;
		}
		ConsoleTable table({ QStringLiteral("Поле"), QStringLiteral("Значение") });
		table.addRow({ QStringLiteral("Сервис"), serviceId });
		table.addRow({ QStringLiteral("Владелец"), state->owner() });
		table.addRow({ QStringLiteral("Ведущий (peerId)"), state->leader() });
		table.addRow({ QStringLiteral("Эпоха"), QString::number(state->epoch()) });
		table.addRow({ QStringLiteral("Ревизия"), QString::number(state->revision()) });
		table.addRow({ QStringLiteral("Состояние"), statusText(state->status()) });
		table.addRow({ QStringLiteral("Endpoint"), state->endpoint() });
		table.addRow({ QStringLiteral("Заместители"),
			state->successors().join(QStringLiteral(", ")) });
		table.addRow({ QStringLiteral("Участники"),
			state->members().join(QStringLiteral(", ")) });
		table.addRow({ QStringLiteral("Кворум"),
			QString::number(state->quorumSize()) });
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("standby")) {
		const QString mode = context->variable(QStringLiteral("mode"),
			QStringLiteral("hot")).toString().trimmed().toLower();
		const QString subject = context->variable(QStringLiteral("subject"))
			.toString().trimmed();
		const int priority = context->variable(QStringLiteral("priority"), 0).toInt();
		QString error;
		if (!host->addSuccessor(serviceId, subject, priority, mode, &error)) {
			controller->printError(QStringLiteral("collab-authority standby: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Заместитель добавлен (%1). "
			"Копия применится после согласия узла-заместителя.").arg(mode));
		return true;
	}

	if (action == QStringLiteral("unstandby") || action == QStringLiteral("remove")) {
		const QString subject = context->variable(QStringLiteral("subject"))
			.toString().trimmed();
		QString error;
		if (!host->removeSuccessor(serviceId, subject, &error)) {
			controller->printError(QStringLiteral("collab-authority unstandby: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Заместитель снят."));
		return true;
	}

	if (action == QStringLiteral("promote")) {
		const bool force = context->variable(QStringLiteral("force"), false).toBool();
		QString error;
		if (!host->promoteStandby(serviceId, &error, force)) {
			controller->printError(QStringLiteral("collab-authority promote: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис поднят из резерва."));
		return true;
	}

	if (action == QStringLiteral("transfer")) {
		QString target = context->variable(QStringLiteral("to")).toString().trimmed();
		if (target.isEmpty()) {
			target = context->variable(QStringLiteral("target")).toString().trimmed();
		}
		QString error;
		if (!host->transferAuthority(serviceId, target, &error)) {
			controller->printError(QStringLiteral("collab-authority transfer: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Передача полномочий запущена (prepare → ready → commit)."));
		return true;
	}

	if (action == QStringLiteral("handback")) {
		QString error;
		if (context->hasVariable(QStringLiteral("accept"))
			|| !host->pendingHandbackInfo(serviceId).isEmpty()) {
			const bool accept = context->variable(QStringLiteral("accept"), true).toBool();
			if (!host->respondToHandback(serviceId, accept, &error)) {
				controller->printError(QStringLiteral("collab-authority handback: %1").arg(error));
				return false;
			}
			controller->printSuccess(accept
				? QStringLiteral("Возврат владельцу подтверждён.")
				: QStringLiteral("Возврат владельцу отклонён — полномочия остаются прежними."));
			return true;
		}
		if (!host->requestHandback(serviceId, &error)) {
			controller->printError(QStringLiteral("collab-authority handback: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Запрос на возврат полномочий отправлен ведущему."));
		return true;
	}

	controller->printError(QStringLiteral(
		"collab-authority: неизвестное действие '%1' (см. help)").arg(action));
	return false;
}
