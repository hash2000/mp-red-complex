#include "Libs/Collab/access/service_role.h"

QString serviceRoleName(ServiceRole role) {
	switch (role) {
	case ServiceRole::Owner:
		return QStringLiteral("owner");
	case ServiceRole::Admin:
		return QStringLiteral("admin");
	case ServiceRole::Moderator:
		return QStringLiteral("moderator");
	case ServiceRole::Member:
		return QStringLiteral("member");
	case ServiceRole::Guest:
		return QStringLiteral("guest");
	}
	return QStringLiteral("member");
}

std::optional<ServiceRole> serviceRoleFromName(const QString& name) {
	const QString normalized = name.trimmed().toLower();
	if (normalized == QStringLiteral("owner")) {
		return ServiceRole::Owner;
	}
	if (normalized == QStringLiteral("admin")) {
		return ServiceRole::Admin;
	}
	if (normalized == QStringLiteral("moderator")) {
		return ServiceRole::Moderator;
	}
	if (normalized == QStringLiteral("member")) {
		return ServiceRole::Member;
	}
	if (normalized == QStringLiteral("guest")) {
		return ServiceRole::Guest;
	}
	return std::nullopt;
}

bool roleCanEditAllRules(ServiceRole role) {
	return role == ServiceRole::Owner || role == ServiceRole::Admin;
}

bool roleCanManageService(ServiceRole role) {
	return role == ServiceRole::Owner || role == ServiceRole::Admin;
}

bool roleCanModerate(ServiceRole role) {
	return role == ServiceRole::Owner || role == ServiceRole::Admin
		|| role == ServiceRole::Moderator;
}

bool roleCanInvite(ServiceRole role) {
	return role != ServiceRole::Guest;
}
