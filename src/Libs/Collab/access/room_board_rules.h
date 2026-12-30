#pragma once

#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QHash>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Общие серверные проверки прав доски и проекции контента.
/// Чистые функции над дескриптором и политикой — общий код для GUI-хоста
/// (CollabHostService) и headless-сервера комнат (CollabRoomCore).
namespace RoomBoardRules {

QString canonicalSubject(const QString& subject);
QString bareSubject(const QString& subject);
bool isOwnerSubject(const ServiceDescriptor& descriptor, const QString& subject);

EffectiveRights ownerRights(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QVector<RightDeclaration>& declarations);

std::optional<EffectiveRights> rightsForSubject(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId = {},
	const QString& itemId = {});

bool allowedByRights(const EffectiveRights& rights, const QString& key,
	const QString& itemId = {});

bool canItemKey(const ServiceDescriptor& descriptor, const AccessPolicy& policy,
	const QString& subject, const QString& documentId, const QString& key,
	const QString& itemId = {});
bool canView(const ServiceDescriptor& descriptor, const AccessPolicy& policy,
	const QString& subject, const QString& documentId);
bool canEdit(const ServiceDescriptor& descriptor, const AccessPolicy& policy,
	const QString& subject, const QString& documentId);
QString editKey(const ServiceDescriptor& descriptor, const QString& documentId);

bool canCreateKind(const ServiceDescriptor& descriptor, const AccessPolicy& policy,
	const QString& subject, const QString& documentId, const QString& kind);

QHash<QString, QJsonObject> boardItemsById(const QJsonObject& state);

bool canModifyBoardItem(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& oldItem, const QJsonObject& newItem, QString* deniedKey = nullptr);

bool canPerformBoardOp(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& currentBoardState, bool legacyShapeExists,
	const QString& type, const QJsonObject& payload, QString* deniedKey = nullptr);

bool validateBoardStateDiff(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& currentState, const QJsonObject& incomingState,
	QString* deniedKey = nullptr);

QJsonObject projectBoardItem(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	QJsonObject item);
QJsonObject projectBoardState(const ServiceDescriptor& descriptor,
	const AccessPolicy& policy, const QString& subject, const QString& documentId,
	const QJsonObject& state);

} // namespace RoomBoardRules
