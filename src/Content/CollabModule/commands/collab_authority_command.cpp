#include "Content/CollabModule/commands/collab_authority_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Engine/console/console_table.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/services/services_registry.h"

namespace {

QString statusText(AuthorityStatus status) {
	switch (status) {
	case AuthorityStatus::Running:
		return QStringLiteral("running");
	case AuthorityStatus::Standby:
		return QStringLiteral("standby");
	case AuthorityStatus::Degraded:
		return QStringLiteral("degraded");
	case AuthorityStatus::NoLeader:
		return QStringLiteral("no-leader");
	}
	return {};
}

} // namespace

CollabAuthorityCommand::CollabAuthorityCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabAuthorityCommand::name() const {
	return QStringLiteral("collab-authority");
}

QString CollabAuthorityCommand::description() const {
	return QStringLiteral("Авторитет сервиса: ведущий, эпоха и заместители");
}

QString CollabAuthorityCommand::help() const {
	return QStringLiteral(
		"collab-authority action=status, service=<id>\n"
		"collab-authority action=standby, service=<id>, subject=user:<hash>,"
		" priority=0 (режим hot)\n"
		"collab-authority action=promote, service=<id>");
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
		table.addRow({ QStringLiteral("Ведущий"), state->leader() });
		table.addRow({ QStringLiteral("Эпоха"), QString::number(state->epoch()) });
		table.addRow({ QStringLiteral("Ревизия"), QString::number(state->revision()) });
		table.addRow({ QStringLiteral("Состояние"), statusText(state->status()) });
		table.addRow({ QStringLiteral("Заместители"),
			state->successors().join(QStringLiteral(", ")) });
		table.addRow({ QStringLiteral("Участники"),
			state->members().join(QStringLiteral(", ")) });
		controller->print(table);
		return true;
	}

	if (action == QStringLiteral("standby")) {
		const QString mode = context->variable(QStringLiteral("mode"),
			QStringLiteral("hot")).toString().trimmed().toLower();
		if (mode != QStringLiteral("hot")) {
			controller->printError(QStringLiteral(
				"collab-authority standby: режим cold пока не поддерживается."));
			return false;
		}
		const QString subject = context->variable(QStringLiteral("subject"))
			.toString().trimmed();
		const int priority = context->variable(QStringLiteral("priority"), 0).toInt();
		QString error;
		if (!host->addSuccessor(serviceId, subject, priority, &error)) {
			controller->printError(QStringLiteral("collab-authority standby: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Заместитель добавлен."));
		return true;
	}

	if (action == QStringLiteral("promote")) {
		QString error;
		if (!host->promoteStandby(serviceId, &error)) {
			controller->printError(QStringLiteral("collab-authority promote: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Сервис поднят из резерва."));
		return true;
	}

	controller->printError(QStringLiteral(
		"collab-authority: действие '%1' пока не реализовано.").arg(action));
	return false;
}
