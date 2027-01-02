#include "Content/CollabModule/commands/collab_access_command.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/Collab/access/document_rights.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QDateTime>
#include <QStringList>

#include <algorithm>

namespace {

QString valueText(const QJsonValue& value) {
	if (value.isBool()) {
		return value.toBool() ? QStringLiteral("allow") : QStringLiteral("deny");
	}
	if (value.isArray()) {
		QStringList parts;
		for (const auto& entry : value.toArray()) {
			parts.append(entry.toString());
		}
		return parts.join(QStringLiteral(", "));
	}
	if (value.isDouble()) {
		return QString::number(value.toInteger());
	}
	return value.toString();
}

bool parseValue(const RightDeclaration& declaration, const QString& text,
	QJsonValue* value, QString* error) {
	const QString trimmed = text.trimmed();
	if (declaration.type == RightType::Bool) {
		const QString lower = trimmed.toLower();
		if (lower == QStringLiteral("allow") || lower == QStringLiteral("true")
			|| lower == QStringLiteral("1")) {
			*value = QJsonValue(true);
			return true;
		}
		if (lower == QStringLiteral("deny") || lower == QStringLiteral("false")
			|| lower == QStringLiteral("0")) {
			*value = QJsonValue(false);
			return true;
		}
		if (error) {
			*error = QStringLiteral("Право %1: ожидается allow или deny.")
				.arg(declaration.key);
		}
		return false;
	}
	if (declaration.type == RightType::Integer) {
		bool ok = false;
		const int number = trimmed.toInt(&ok);
		if (!ok) {
			if (error) {
				*error = QStringLiteral("Право %1: ожидается целое число.")
					.arg(declaration.key);
			}
			return false;
		}
		*value = QJsonValue(number);
		return true;
	}
	if (trimmed.toLower() == QStringLiteral("allow")
		|| trimmed.toLower() == QStringLiteral("deny")) {
		*value = QJsonValue(trimmed.toLower());
		return true;
	}
	QJsonArray array;
	for (const auto& part : trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		array.append(part.trimmed());
	}
	*value = array;
	return true;
}

} // namespace

CollabAccessCommand::CollabAccessCommand(QObject* parent)
	: ICommand(parent) {
}

QString CollabAccessCommand::name() const {
	return QStringLiteral("collab-access");
}

QString CollabAccessCommand::description() const {
	return QStringLiteral("Политика доступа сервиса и эффективные права");
}

QString CollabAccessCommand::help() const {
	return QStringLiteral(
		"collab-access action=list, service=<id>\n"
		"collab-access action=set, service=..., subject=all|user:<hash>,"
		" scope=service|docclass:<c>|doc:<id>|item:<id>, key=..., value=allow|deny|<...>\n"
		"collab-access action=remove, service=..., subject=..., scope=..., key=...\n"
		"collab-access action=effective, service=..., subject=...,"
		" [document=<id>], [item=<id>]\n"
		"collab-access action=roles, service=<id>\n"
		"collab-access action=role, service=<id>, subject=user:<hash>,"
		" role=admin|moderator|member|guest\n"
		"collab-access action=audit, service=<id>, [limit=100]\n"
		"collab-access action=trust, service=<id>, mode=open|guest-room|approval\n"
		"collab-access action=guests, service=<id>\n"
		"collab-access action=approve, service=<id>, guest=<peerHex>,"
		" role=member\n"
		"collab-access action=deny, service=<id>, guest=<peerHex>, [reason=...]");
}

bool CollabAccessCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}
	auto* services = controller->services();
	auto* host = services ? services->get<CollabHostService>() : nullptr;
	if (!host) {
		controller->printError(QStringLiteral("collab-access: служба сервисов недоступна"));
		return false;
	}

	const QString action = context->variable(QStringLiteral("action"),
		QStringLiteral("list")).toString().trimmed().toLower();
	const QString serviceId = context->variable(QStringLiteral("service"))
		.toString().trimmed();
	if (serviceId.isEmpty()) {
		controller->printError(QStringLiteral("collab-access: нужен service=<id>"));
		return false;
	}
	const auto descriptor = host->service(serviceId);
	if (!descriptor) {
		controller->printError(QStringLiteral("collab-access: сервис %1 не найден.")
			.arg(serviceId));
		return false;
	}

	if (action == QStringLiteral("list")) {
		const AccessPolicy policy = host->accessPolicy(serviceId);
		ConsoleTable table({ QStringLiteral("Субъект"), QStringLiteral("Область"),
			QStringLiteral("Ключ"), QStringLiteral("Значение") });
		for (const auto& rule : policy.rules()) {
			table.addRow({ rule.subject, rule.scope, rule.key, valueText(rule.value) });
		}
		printConsole(controller, table);
		controller->print(QStringLiteral("Ревизия политики: %1, ключей объявлено: %2")
			.arg(policy.revision())
			.arg(host->accessDeclarations(serviceId).size()));
		return true;
	}

	if (action == QStringLiteral("set")) {
		const QString key = context->variable(QStringLiteral("key"))
			.toString().trimmed();
		const auto declarations = host->accessDeclarations(serviceId);
		auto declaration = std::find_if(declarations.cbegin(), declarations.cend(),
			[&key](const RightDeclaration& entry) { return entry.key == key; });
		if (declaration == declarations.cend()) {
			controller->printError(QStringLiteral("collab-access: неизвестное право '%1'.")
				.arg(key));
			return false;
		}
		QJsonValue value;
		QString valueError;
		if (!parseValue(*declaration, context->variable(QStringLiteral("value"))
			.toString(), &value, &valueError)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(valueError));
			return false;
		}
		AccessRule rule;
		rule.subject = context->variable(QStringLiteral("subject"),
			QStringLiteral("all")).toString().trimmed();
		rule.scope = context->variable(QStringLiteral("scope"),
			QStringLiteral("service")).toString().trimmed();
		rule.key = key;
		rule.value = value;
		QString error;
		if (!host->setAccessRule(serviceId, rule, &error)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Правило сохранено, ревизия %1.")
			.arg(host->accessPolicy(serviceId).revision()));
		return true;
	}

	if (action == QStringLiteral("roles")) {
		ConsoleTable table({ QStringLiteral("Субъект"), QStringLiteral("Роль") });
		const auto roles = host->serviceRoles(serviceId);
		for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
			table.addRow({ it.key(), serviceRoleName(it.value()) });
		}
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("role")) {
		const QString subject = context->variable(QStringLiteral("subject"))
			.toString().trimmed();
		const QString roleText = context->variable(QStringLiteral("role"))
			.toString().trimmed().toLower();
		const auto role = serviceRoleFromName(roleText);
		if (subject.isEmpty() || !role) {
			controller->printError(QStringLiteral(
				"collab-access: нужны subject и role=admin|moderator|member|guest."));
			return false;
		}
		QString error;
		if (!host->setServiceRole(serviceId, subject, *role, &error)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Роль сохранена: %1.")
			.arg(serviceRoleName(*role)));
		return true;
	}

	if (action == QStringLiteral("audit")) {
		const int limit = context->variable(QStringLiteral("limit"), 100).toInt();
		ConsoleTable table({ QStringLiteral("Время"), QStringLiteral("Кто"),
			QStringLiteral("Действие"), QStringLiteral("Цель"),
			QStringLiteral("Детали") });
		const auto entries = host->audit(serviceId, qMax(1, limit));
		for (const auto& entry : entries) {
			table.addRow({ QDateTime::fromMSecsSinceEpoch(entry.timestampMs)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
				entry.actor, entry.action, entry.target, entry.details });
		}
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("trust")) {
		const auto mode = serviceTrustModeFromName(
			context->variable(QStringLiteral("mode")).toString());
		if (!mode) {
			controller->printError(QStringLiteral(
				"collab-access: mode=open|guest-room|approval."));
			return false;
		}
		QString error;
		if (!host->setTrustMode(serviceId, *mode, &error)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Режим доверия обновлён."));
		return true;
	}

	if (action == QStringLiteral("guests")) {
		ConsoleTable table({ QStringLiteral("Peer"), QStringLiteral("Субъект"),
			QStringLiteral("Запрошен") });
		for (const auto& guest : host->pendingGuests(serviceId)) {
			table.addRow({ QString::fromLatin1(guest.peer.toHex()),
				guest.subject,
				QDateTime::fromMSecsSinceEpoch(guest.requestedAtMs)
					.toString(QStringLiteral("HH:mm:ss")) });
		}
		printConsole(controller, table);
		return true;
	}

	if (action == QStringLiteral("approve") || action == QStringLiteral("deny")) {
		const PeerId peer = QByteArray::fromHex(context->variable(
			QStringLiteral("guest")).toString().toLatin1());
		QString error;
		if (action == QStringLiteral("approve")) {
			const auto role = serviceRoleFromName(context->variable(
				QStringLiteral("role"), QStringLiteral("member")).toString());
			if (!role || !host->approveGuest(serviceId, peer, *role, &error)) {
				controller->printError(QStringLiteral("collab-access: %1").arg(error));
				return false;
			}
		}
		else if (!host->denyGuest(serviceId, peer,
			context->variable(QStringLiteral("reason")).toString(), &error)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Гость обновлён."));
		return true;
	}

	if (action == QStringLiteral("remove")) {
		QString error;
		if (!host->removeAccessRule(serviceId,
			context->variable(QStringLiteral("subject")).toString().trimmed(),
			context->variable(QStringLiteral("scope")).toString().trimmed(),
			context->variable(QStringLiteral("key")).toString().trimmed(),
			&error)) {
			controller->printError(QStringLiteral("collab-access: %1").arg(error));
			return false;
		}
		controller->printSuccess(QStringLiteral("Правило удалено."));
		return true;
	}

	if (action == QStringLiteral("effective")) {
		const QString subject = context->variable(QStringLiteral("subject"),
			QStringLiteral("all")).toString().trimmed();
		const QString documentId = context->variable(QStringLiteral("document"))
			.toString().trimmed();
		const QString itemId = context->variable(QStringLiteral("item"))
			.toString().trimmed();
		const auto rights = host->effectiveRightsForSubject(serviceId, subject,
			documentId, itemId);
		if (!rights) {
			controller->printError(QStringLiteral("collab-access: права не вычислены."));
			return false;
		}
		ConsoleTable table({ QStringLiteral("Ключ"), QStringLiteral("Значение") });
		for (auto it = rights->values.constBegin(); it != rights->values.constEnd(); ++it) {
			table.addRow({ it.key(), it.value().toString() });
		}
		for (auto item = rights->items.constBegin(); item != rights->items.constEnd(); ++item) {
			for (auto value = item.value().constBegin();
				value != item.value().constEnd(); ++value) {
				table.addRow({ QStringLiteral("item:%1/%2").arg(item.key(), value.key()),
					value.value().toString() });
			}
		}
		printConsole(controller, table);
		controller->print(QStringLiteral("Ревизия: %1, эпоха: %2")
			.arg(rights->revision).arg(rights->epoch));
		return true;
	}

	controller->printError(QStringLiteral("collab-access: неизвестное действие '%1'")
		.arg(action));
	return false;
}
