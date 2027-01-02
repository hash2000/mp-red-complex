#pragma once

#include "Content/CollabModule/services/collab_debug_event.h"

#include <QObject>
#include <QStringList>
#include <QVector>
#include <QString>

#include <memory>

class CollabHostService;
class Resources;

/// Параметры встроенного в Launcher сервера комнат поверх TCP/TLS.
/// Работает на отдельном порту и не занимает транспорт сетевого узла GNS.
struct CollabRoomHostConfig {
	QString dataDir;                 ///< room.db/server.seed/db.key; пусто — из профиля/Resources
	QString bindAddress = QStringLiteral("0.0.0.0");
	quint16 port = 49000;            ///< 0 — эфемерный порт (фактический см. localPort())
	bool insecurePlainTcp = false;   ///< true — открытый TCP только для dev-теста LAN; false — TLS
	QString tlsCertFile;             ///< Пусто — встроенный dev-сертификат из ресурсов
	QString tlsKeyFile;              ///< Пусто — встроенный dev-ключ из ресурсов
	QString roomPassword;            ///< Сетевой ключ (пароль комнаты): только память, не пишется на диск
	/// Необязательная дополнительная комната, создаваемая на старте. По умолчанию
	/// пусто — сервер не подкладывает свой «Общий чат», а отдаёт чат-сервисы узла.
	QString defaultRoomId;
	QString defaultRoomName = QStringLiteral("Общий чат");
	/// Модель гостевая комната → одобрение лобби → сервисные чаты по ACL.
	bool lobbyApprovalRequired = true;
	QString guestRoomId = QStringLiteral("guest-lobby");
};

struct CollabRoomHostRoomSummary {
	QString id;
	QString name;
	int peers = 0;
	int chatSubscribers = 0;
	qint64 chatMessages = 0;
};

struct CollabRoomLobbyGuest {
	QString peerIdHex;
	QString subject;
	QString displayName;
};

/// Встроенный сервер комнат (тот же стек, что CollabRoom: TcpPeerTransport(true),
/// CollabE2ESession с groupAuthority и CollabRoomCore) на отдельном порту.
///
/// Принадлежит ServicesRegistry (unique_ptr без QObject-родителя). Сам по себе
/// при создании сеть и БД не открывает — только явный start(). События пишет в
/// общий аудит CollabHostService (serviceId = "" — «Аудит сервера») и в сигнал
/// debugEvent того же типа, что CollabHostService, поэтому документы «Аудит» и
/// «Отладка Collab» показывают активность этого сервера.
class CollabRoomHostService final : public QObject {
	Q_OBJECT

public:
	explicit CollabRoomHostService(Resources* resources,
		CollabHostService* auditHost = nullptr, QObject* parent = nullptr);
	~CollabRoomHostService() override;

	bool start(const CollabRoomHostConfig& config, QString* error = nullptr);
	void stop();
	bool isRunning() const;

	quint16 localPort() const;
	QByteArray localPeerIdHex() const;
	QString certificatePinSha256Hex() const;
	QString serverEndpointHint() const;
	/// Все доступные адреса host:port: при wildcard bind — сначала LAN IPv4
	/// интерфейсов машины, затем 127.0.0.1:port; при явном bind — только он.
	QStringList serverEndpointHints() const;
	CollabRoomHostConfig config() const;
	int connectedClientCount() const;

	bool addOrUpdateChatRoom(const QString& serviceId, const QString& title,
		bool openAccess = true, QString* error = nullptr);
	bool removeChatRoom(const QString& serviceId, QString* error = nullptr);
	QVector<CollabRoomHostRoomSummary> roomsSummary() const;

	/// Синхронизировать чат-сервисы общего пространства из CollabHostService:
	/// локальные чат-сервисы узла и чат-сервисы каталога/подключённых сервисов сети
	/// (дескрипторы, AccessPolicy и роли). Доски и нечатовые сервисы не попадают.
	/// Эти комнаты обслуживаются мостом CollabRoomChatBridge: общие сообщения,
	/// история и исходный автор телефона.

	void syncHostChatServices();

	/// Очередь гостей сервера комнат и одобрение в лобби (админ/модератор сервера).
	QVector<CollabRoomLobbyGuest> pendingLobbyGuests() const;
	bool isLobbyApprovedSubject(const QString& subject) const;
	bool approveLobbyGuest(const QString& peerIdHex,
		const QString& approverSubject = QString(), QString* error = nullptr);
	bool denyLobbyGuest(const QString& peerIdHex,
		const QString& reason = QString(),
		const QString& approverSubject = QString(), QString* error = nullptr);

signals:
	void statusChanged();
	void clientsChanged();
	void roomsChanged();
	void lobbyGuestsChanged();
	void auditAppended();
	void debugEvent(const CollabDebugEvent& event);
	void logMessage(const QString& message);

private:
	struct Private;
	std::unique_ptr<Private> d;
};
