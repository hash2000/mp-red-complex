#pragma once
#include "Content/CollabModule/storage/i_collab_storage.h"
#include "Content/CollabModule/services/collab_debug_event.h"
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/access/i_access_rules.h"
#include "Libs/Collab/access/service_role.h"
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Collab/authority/authority_state.h"
#include "Libs/Collab/catalog/service_catalog.h"
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/locks/lock_registry.h"
#include "Libs/Net/net_types.h"
#include "Libs/Replica/replica/replica_sync.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

class CollabNetworkService;
class CollabNamesService;
class ChatJournal;
class StickerPackService;
class CollabMediaStore;
class DatabasesService;
class TextReplica;
class UsersService;
class WhiteboardReplica;

/// Неизвестный участник, ожидающий решения в гостевой комнате.
struct PendingGuest {
	PeerId peer;
	QString subject;
	QString displayName;
	qint64 requestedAtMs = 0;
};

/// Комната в «Коридоре»: локальный или удалённый сервис.
struct LobbyService {
	ServiceDescriptor descriptor;
	PeerId hostPeer;
	bool local = false;
};

/// Подключение, ожидающее решения в серверной гостевой комнате.
struct ServerGuest {
	PeerId peer;
	QString subject;
	QString displayName;
	qint64 requestedAtMs = 0;
};

/// Служба узла: сервисы, их реплики, каталог и обмен с пирами.
///
/// Локальный сервис раздаёт свои документы: хранит реплики и рассылает
/// операции подключённым пирам. Удалённый сервис можно подключить (join):
/// тогда служба держит гостевые реплики и отправляет правки хозяину.
class CollabHostService final : public QObject {
	Q_OBJECT

public:
	explicit CollabHostService(CollabNetworkService* network, UsersService* users,
		std::unique_ptr<ICollabStorage> storage,
		CollabNamesService* names = nullptr,
		DatabasesService* databases = nullptr, QObject* parent = nullptr);
	~CollabHostService() override;

	CollabNetworkService* network() const;

	QVector<ServiceDescriptor> services() const;
	QVector<LobbyService> lobby() const;
	bool enterLobbyService(const PeerId& hostPeer, const QString& serviceId,
		QString* error = nullptr);
	bool ejectAll(const QString& serviceId, QString* error = nullptr);
	QVector<ServerGuest> serverGuests() const;
	bool approveServerGuest(const PeerId& peer, QString* error = nullptr);
	bool denyServerGuest(const PeerId& peer, const QString& reason = {},
		QString* error = nullptr);
	bool isLobbyApproved(const PeerId& peer) const;
	bool hasLocalServices() const;
	QString serverName() const;
	void setServerName(const QString& name);
	QString chatDatabasePath(const QString& chatId) const;
	QVector<PeerAccessRecord> peerAccessRecords() const;
	bool setPeerAccessDecision(const QString& subject, const QString& decision,
		QString* error = nullptr);
	bool sendGuestChat(const PeerId& peer, const QString& text,
		QString* error = nullptr);
	bool sendReplicaOperation(const PeerId& peer, const ReplicaOp& op,
		QString* error = nullptr);
	void relayBoardReplicaOperation(const QString& serviceId,
		const QString& documentId, const ReplicaOp& op, const PeerId& exclude = {});
	bool refreshPeerBoardView(const PeerId& peer, const QString& serviceId,
		const QString& documentId);
	bool broadcastReplicaOperation(const QString& serviceId,
		const ReplicaOp& op, const PeerId& exclude = {},
		QString* error = nullptr);
	bool sendReplicaSyncResponse(const PeerId& peer,
		const ReplicaSyncResponse& response, QString* error = nullptr);
	bool sendReplicaSyncRequest(const PeerId& peer,
		const ReplicaSyncRequest& request, QString* error = nullptr);
	std::optional<ServiceDescriptor> service(const QString& id) const;
	/// Дескриптор для отображения общего документа (локального или подключённого):
	/// учитывает каталог конкретного hostPeer, каталог владельца join и локальный каталог.
	std::optional<ServiceDescriptor> sharedServiceDescriptor(
		const QString& serviceId, const PeerId& hostPeer = {}) const;
	ServiceCatalog catalog() const;
	ServiceCatalog advertisedCatalog() const;
	quint64 catalogRevision() const;
	QString lastError() const;
	CollabNamesService* names() const;
	QString subjectForPeer(const PeerId& peer) const;

	bool createService(const ServiceDescriptor& descriptor, QString* error = nullptr);
	bool updateService(const ServiceDescriptor& descriptor, QString* error = nullptr);
	bool removeService(const QString& id, QString* error = nullptr);
	bool setEnabled(const QString& id, bool enabled, QString* error = nullptr);
	/// Создать сервис из документа; владелец — текущий пользователь.
	bool shareDocument(const QString& documentClass, const QString& documentId,
		const QString& title, const QString& name, const QString& storageKind,
		const QString& storageRef, QString* id = nullptr, QString* error = nullptr);

	/// Подключиться к сервису пира и запросить снимок документа.
	bool joinService(const PeerId& peer, const QString& serviceId,
		const QString& documentId, QString* error = nullptr);
	bool leaveService(const QString& serviceId);
	bool isServiceHostedLocally(const QString& serviceId) const;
	bool isServiceJoined(const QString& serviceId) const;
	QVector<QString> joinedServices() const;
	PeerId serviceHostPeer(const QString& serviceId) const;

	/// Реплики документов локального сервиса или подключённого чужого.
	/// Возвращают nullptr, если служба/документ ещё не загружены.
	TextReplica* textReplica(const QString& serviceId,
		const QString& documentId) const;
	WhiteboardReplica* boardReplica(const QString& serviceId,
		const QString& documentId) const;
	bool insertText(const QString& serviceId, const QString& documentId,
		int index, const QString& value, QString* error = nullptr);
	bool removeText(const QString& serviceId, const QString& documentId,
		int index, int count, QString* error = nullptr);
	bool addBoardShape(const QString& serviceId, const QString& documentId,
		const QString& type, const QVector<QPointF>& points, const QString& color,
		double width = 2.0, QString* error = nullptr);
	bool removeBoardShape(const QString& serviceId, const QString& documentId,
		const QString& shapeId, QString* error = nullptr);

	AccessPolicy accessPolicy(const QString& serviceId) const;
	QVector<RightDeclaration> accessDeclarations(const QString& serviceId) const;
	bool setAccessRule(const QString& serviceId, const AccessRule& rule,
		QString* error = nullptr);
	bool removeAccessRule(const QString& serviceId, const QString& subject,
		const QString& scope, const QString& key, QString* error = nullptr);
	std::optional<EffectiveRights> effectiveRights(const QString& serviceId) const;
	std::optional<EffectiveRights> effectiveRightsForSubject(const QString& serviceId,
		const QString& subject, const QString& documentId = {},
		const QString& itemId = {}) const;
	bool can(const QString& serviceId, const QString& key,
		const QString& itemId = {}) const;
	/// Право на конкретную карточку доски для пользователя (пусто — текущий).
	bool canBoardCard(const QString& serviceId, const QString& documentId,
		const QString& itemId, const QString& key,
		const QString& subject = {}) const;
	/// Администратор доски хранится правилом `board.admin` на уровне сервиса.
	bool setBoardAdministrator(const QString& serviceId, const QString& subject,
		bool administrator, QString* error = nullptr);
	bool isBoardAdministrator(const QString& serviceId,
		const QString& subject = {}) const;
	bool setServiceRole(const QString& serviceId, const QString& subject,
		ServiceRole role, QString* error = nullptr);
	ServiceRole serviceRole(const QString& serviceId,
		const QString& subject = {}) const;
	QHash<QString, ServiceRole> serviceRoles(const QString& serviceId) const;
	QVector<AuditEntry> audit(const QString& serviceId, int limit = 100) const;
	QVector<AuditEntry> auditServer(int limit = 500) const;
	/// Записать внешнее событие в общий аудит профиля (используется встроенным
	/// сервером комнат, чтобы записи видели документы аудита). При пустом actor
	/// или timestampMs они подставляются контроллером.
	void recordAuditEntry(const AuditEntry& entry);
	bool createInvite(const QString& serviceId, ServiceRole role, int ttlSeconds,
		int maxUses, QString* token, QString* error = nullptr);
	bool verifyInvite(const QString& token, InvitePayload* payload,
		QString* error = nullptr) const;
	QVector<InviteRecord> invites(const QString& serviceId = {}) const;
	QVector<InviteUse> inviteUses(const QString& serviceId = {}) const;
	bool revokeInvite(const QString& jti, QString* error = nullptr);
	bool redeemInvite(const PeerId& peer, const QString& token,
		QString* error = nullptr);
	bool sendInvite(const PeerId& peer, const QString& token,
		QString* error = nullptr);
	bool acceptInvite(const QString& address, const QString& token,
		QString* error = nullptr);
	/// Асинхронное принятие приглашения без блокировки потока UI.
	/// Callback вызывается один раз при успехе, отказе или таймауте (не при
	/// разрушении службы до завершения).
	void acceptInviteAsync(const QString& address, const QString& token,
		std::function<void(bool, const QString&)> callback);
	QVector<PendingGuest> pendingGuests(const QString& serviceId) const;
	bool approveGuest(const QString& serviceId, const PeerId& peer,
		ServiceRole role, QString* error = nullptr);
	bool denyGuest(const QString& serviceId, const PeerId& peer,
		const QString& reason = {}, QString* error = nullptr);
	bool setTrustMode(const QString& serviceId, ServiceTrustMode mode,
		QString* error = nullptr);
	bool sendChat(const QString& serviceId, const QString& text,
		QString* error = nullptr);
	/// Мост общего пространства TCP/TLS Room ↔ узел GNS: записать сообщение
	/// локального телефона в журнал чата ведущего (дедупликация по id) и при
	/// broadcastLive разослать GNS-участникам сервиса и локальному UI.
	/// Право chat.send проверяется для субъекта message.author.
	bool ingestLocalBridgedChat(const QString& serviceId,
		const ChatMessage& message, bool broadcastLive = true,
		QString* error = nullptr);
	/// Передать на гостевом узле сообщение локального TCP-клиента ведущему
	/// сервиса по GNS с исходным субъектом автора в поле bridge.
	bool sendBridgedChatToLeader(const QString& serviceId,
		const ChatMessage& message, const QString& originPeerHex,
		QString* error = nullptr);
	/// Служебное JSON-сообщение моста общего пространства пиру сети узла
	/// (канал control, app-level E2E через CollabNetworkService).
	bool sendBridgeMessage(const PeerId& target, const QJsonObject& body,
		QString* error = nullptr);
	QVector<ChatMessage> chatHistory(const QString& serviceId,
		int limit = 200) const;
	QVector<ChatMessage> localChatHistory(const QString& chatId,
		int limit = 200) const;
	bool appendLocalChat(const QString& chatId, const QString& text,
		QString* error = nullptr);
	/// Редактировать или удалить своё сообщение в чате/локальной истории.
	/// `roomId` совпадает с ключом истории (`serviceId` для комнаты, `chatId`
	/// для личного чата). Чужие сообщения отклоняются.
	bool editChatMessage(const QString& roomId, const QString& messageId,
		const QString& text, QString* error = nullptr);
	bool deleteChatMessage(const QString& roomId, const QString& messageId,
		QString* error = nullptr);

	/// Общее медиа-хранилище вложений (sha256, тип БД collab_media). Если
	/// владелец не подключил внешнее, создаёт собственный экземпляр при первом обращении.
	CollabMediaStore* mediaStore() const;
	void setMediaStore(CollabMediaStore* store);
	void setStickerPackService(StickerPackService* service);
	/// Отправить объект медиа конкретному пиру чанками (по каналу assets, при
	/// его отсутствии — по control). Перед отправкой целостность известна хранилищу.
	bool sendMediaToPeer(const PeerId& peer, const QString& hash,
		QString* error = nullptr);
	/// Запросить недостающий медиа-объект у пиров комнаты `serviceId` (или у всех
	/// подключённых пиров, если комната не задана). Повторные запросы троттлятся.
	bool requestMedia(const QString& hash, const QString& serviceId = {},
		QString* error = nullptr);
	bool canEditAllRules(const QString& serviceId,
		const QString& subject = {}) const;
	bool canModerate(const QString& serviceId,
		const QString& subject = {}) const;

	/// Presence документа: отправка своего кадра и список известных кадров.
	QJsonObject diagnosticSummary() const;
	bool isFanoutTreeActive(const QString& serviceId) const;
	int fanoutActiveRelayCount(const QString& serviceId) const;
	QString fanoutLocalParent(const QString& serviceId) const;
	quint64 rootPresenceCopiesSent(const QString& serviceId) const;

	bool sendPresence(const QString& serviceId, const QString& documentId,
		const CollabPresence& presence, QString* error = nullptr);
	QVector<CollabPresence> presence(const QString& serviceId,
		const QString& documentId) const;
	/// Участник только с правом просмотра (для настройки showObservers).
	bool isPeerObserver(const QString& serviceId, const PeerId& peer) const;
	QString localPresencePeerId() const;

	/// Аренды блокировок: намерение редактировать карточку/объект.
	bool acquireLock(const QString& serviceId, const QString& documentId,
		const QString& itemId, QString* error = nullptr);
	bool releaseLock(const QString& serviceId, const QString& documentId,
		const QString& itemId, QString* error = nullptr);
	bool stealLock(const QString& serviceId, const QString& documentId,
		const QString& itemId, QString* error = nullptr);
	std::optional<LockLease> lock(const QString& serviceId,
		const QString& documentId, const QString& itemId) const;
	QVector<LockLease> locks() const;
	bool isLockHeldByOther(const QString& serviceId, const QString& documentId,
		const QString& itemId) const;
	void clearLocks(const QString& serviceId = {});
	QString lockHolderName(const LockLease& lease) const;

	/// Ключ текущего пользователя: им подписаны свои сообщения чата.
	/// Пусто — пользователь не определён, и свои сообщения не отличаются.
	QString localSubject() const;

	/// Состояние авторитета локального или подключённого сервиса.
	std::optional<AuthorityState> authority(const QString& serviceId) const;
	void setAuthorityTimings(const AuthorityTimings& timings);
	AuthorityTimings authorityTimings() const;
	/// Можно ли сейчас отправлять правки: false при NoLeader/Degraded/выборах/переезде.
	bool isServiceWritable(const QString& serviceId) const;
	/// Добавить заместителя с приоритетом (чем меньше priority, тем выше).
	bool addSuccessor(const QString& serviceId, const QString& subject,
		int priority, QString* error = nullptr);
	bool addSuccessor(const QString& serviceId, const QString& subject,
		int priority, const QString& mode, QString* error = nullptr);
	bool removeSuccessor(const QString& serviceId, const QString& subject,
		QString* error = nullptr);
	/// Ручной подъём резерва: только при недоступном ведущем/NoLeader или force=true.
	bool promoteStandby(const QString& serviceId, QString* error = nullptr,
		bool force = false);
	bool transferAuthority(const QString& serviceId, const QString& target,
		QString* error = nullptr);
	bool requestHandback(const QString& serviceId, QString* error = nullptr);
	bool respondToHandback(const QString& serviceId, bool accept,
		QString* error = nullptr);
	bool respondToStandbyOffer(const QString& serviceId, bool accept,
		bool always = false, QString* error = nullptr);
	QVariantMap pendingStandbyOffer(const QString& serviceId) const;
	QVariantMap pendingHandbackInfo(const QString& serviceId) const;
	bool hasStandbyCopy(const QString& serviceId) const;
	AccessPolicy standbyPolicy(const QString& serviceId) const;

	/// Состояние доски сервисного документа (полный JSON, LWW-ревизия).
	bool setBoardState(const QString& serviceId, const QString& documentId,
		const QJsonObject& state, QString* error = nullptr);
	bool storeBoardSnapshot(const QString& serviceId,
		const QString& documentId, const QJsonObject& state,
		QString* error = nullptr);
	QJsonObject boardState(const QString& serviceId,
		const QString& documentId) const;
	quint64 boardStateRevision(const QString& serviceId,
		const QString& documentId) const;
	quint64 boardRevision(const QString& serviceId,
		const QString& documentId) const;

	std::optional<ServiceCatalog> remoteCatalog(const PeerId& peer) const;
	QVector<PeerId> peersWithCatalog() const;
	void requestCatalog(const PeerId& peer);

signals:
	void servicesChanged();
	void remoteCatalogChanged(const PeerId& peer);
	void errorOccurred(const QString& message);
	void serviceDocumentChanged(const QString& serviceId, const QString& documentId);
	void joinedServicesChanged();
	void accessChanged(const QString& serviceId);
	void accessDenied(const QString& serviceId, const QString& key,
		const QString& reason);
	void presenceChanged(const QString& serviceId, const QString& documentId);
	void locksChanged(const QString& serviceId, const QString& documentId);
	void lockDenied(const QString& serviceId, const QString& documentId,
		const QString& itemId, const QString& holder, qint64 remainingMs,
		const QString& reason);
	void authorityChanged(const QString& serviceId);
	void standbyOffered(const QString& serviceId, const QString& mode);
	void handbackRequested(const QString& serviceId, const QString& requesterLabel);
	void boardStateChanged(const QString& serviceId, const QString& documentId);
	void rolesChanged(const QString& serviceId);
	void inviteRedeemed(const QString& serviceId, const QString& role);
	void inviteDenied(const QString& serviceId, const QString& reason);
	/// Изменение записи выданного приглашения (создание, отзыв, погашение).
	void invitesChanged(const QString& serviceId);
	/// Ответ сервера на redeem конкретному узлу: для адресного сопоставления.
	void inviteRedeemResponse(const PeerId& peer, const QString& serviceId,
		bool accepted, const QString& role, const QString& reason);
	void guestRequested(const QString& serviceId, const PeerId& peer,
		const QString& displayName);
	void guestChanged(const QString& serviceId);
	/// Новое или отредактированное сообщение (при редактировании id уже известен).
	void chatMessageReceived(const QString& serviceId, const ChatMessage& message);
	/// Сообщение моста общего пространства типа chat-bridge-* от пира сети узла
	/// (кроме chat-bridge-access-request, который обрабатывает сама служба).
	void bridgeMessageReceived(const PeerId& peer, const QString& type,
		const QJsonObject& body);
	void chatMessageRemoved(const QString& serviceId, const QString& messageId);
	void serverGuestsChanged();
	void lobbyAccessGranted(const PeerId& peer);
	void guestChatMessageReceived(const PeerId& peer, const QString& author,
		const QString& text, qint64 timestampMs);
	void replicaOperationReceived(const PeerId& peer, const ReplicaOp& op);
	void replicaSyncRequested(const PeerId& peer,
		const ReplicaSyncRequest& request);
	void replicaSyncResponseReceived(const PeerId& peer,
		const ReplicaSyncResponse& response);
	void peerAccessChanged();
	/// Сетевое событие для collab-devtools.
	void debugEvent(const CollabDebugEvent& event);
	/// В журнал аудита добавлена запись (для автообновления документа аудита).
	void auditAppended();

private:
	void onPeerConnected(const PeerSessionInfo& session);
	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason);
	void onMessageReceived(const PeerId& peer, ChannelId channel,
		const QByteArray& payload);
	void onNetworkStatusChanged();
	void onServiceMessage(const PeerId& peer, const QByteArray& payload);
	void onPresenceMessage(const PeerId& peer, const QByteArray& payload);
	void syncLocalRuntimes();
	void rebuildAdvertisedCatalog();
	void sendToPeer(const PeerId& peer, const QByteArray& payload);
	void sendCatalogResponse(const PeerId& peer);
	void sendCatalogChangedToPeers(const ServiceCatalogChange& change);
	void notifyServiceDocumentChanged(const QString& serviceId, const QString& documentId);
	void notifyJoinedServicesChanged();
	void notifyPresenceChanged(const QString& serviceId, const QString& documentId);
	void notifyLocksChanged(const QString& serviceId, const QString& documentId);
	void notifyAuthorityChanged(const QString& serviceId);
	void notifyBoardStateChanged(const QString& serviceId,
		const QString& documentId);

	class Private;
	std::unique_ptr<Private> d;
};
