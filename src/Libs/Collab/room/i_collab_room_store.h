#pragma once

#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/catalog/service_descriptor.h"
#include "Libs/Collab/chat/chat_message.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QVector>

struct CollabRoomPersistedState {
	quint64 epoch = 1;
	QString leaderPeerId;
	QJsonObject documentsState;
};

/// Узкий контракт хранения комнат для headless/модульного сервера.
/// Не зависит от QSqlDatabase, DatabasesService и профиля рабочего стола.
class ICollabRoomStore {
public:
	virtual ~ICollabRoomStore() = default;

	virtual bool loadServices(QVector<ServiceDescriptor>* out, QString* error = nullptr) = 0;
	virtual bool saveService(const ServiceDescriptor& descriptor, QString* error = nullptr) = 0;
	virtual bool removeService(const QString& id, QString* error = nullptr) = 0;

	virtual bool saveAccessPolicy(const QString& serviceId, const AccessPolicy& policy,
		QString* error = nullptr) = 0;
	virtual bool loadAccessPolicy(const QString& serviceId, AccessPolicy* out,
		QString* error = nullptr) = 0;

	virtual bool saveRoomState(const QString& serviceId,
		const CollabRoomPersistedState& state, QString* error = nullptr) = 0;
	virtual bool loadRoomState(const QString& serviceId,
		CollabRoomPersistedState* out, QString* error = nullptr) = 0;

	virtual bool appendChatMessage(const ChatMessage& message, QString* error = nullptr) = 0;
	virtual bool loadRecentChat(const QString& serviceId, int limit,
		QVector<ChatMessage>* out, QString* error = nullptr) = 0;

	virtual bool saveRole(const QString& serviceId, const QString& subject,
		const QString& role, QString* error = nullptr) = 0;
	virtual bool loadRoles(const QString& serviceId, QHash<QString, QString>* out,
		QString* error = nullptr) = 0;
};
