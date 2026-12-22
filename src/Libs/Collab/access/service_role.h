#pragma once
#include <QString>

#include <optional>

/// Роль участника сервиса. Роль — набор возможностей, а не одно право.
enum class ServiceRole {
	Owner,
	Admin,
	Moderator,
	Member,
	Guest,
};

QString serviceRoleName(ServiceRole role);
std::optional<ServiceRole> serviceRoleFromName(const QString& name);

bool roleCanEditAllRules(ServiceRole role);
bool roleCanManageService(ServiceRole role);
bool roleCanModerate(ServiceRole role);
bool roleCanInvite(ServiceRole role);
