#include "Content/CollabModule/services/collab_room_host_service.h"

#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_chat_bridge.h"
#include "Libs/Collab/access/access_policy.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/access/room_board_rules.h"
#include "Libs/Collab/access/service_role.h"
#include "Libs/Collab/catalog/service_descriptor.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Libs/Collab/e2e/collab_e2e_session.h"
#include "Libs/Collab/room/collab_room_core.h"
#include "Libs/CollabRoomStore/sqlcipher_room_store.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"
#include "Libs/Resources/resources.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QAbstractSocket>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkInterface>
#include <QPointer>
#include <QRandomGenerator>
#include <QResource>
#include <QSaveFile>
#include <QSet>
#include <QJsonParseError>
#include <QSslCertificate>
#include <QStandardPaths>
#include <QTimer>

#include <utility>

namespace {

constexpr int kControlChannel = 0;

QByteArray randomSeed(int count) {
	QByteArray bytes(count, Qt::Uninitialized);
	const qsizetype words = count / static_cast<int>(sizeof(quint32));
	QRandomGenerator::system()->fillRange(
		reinterpret_cast<quint32*>(bytes.data()), words);
	return bytes;
}

bool writeSecretFile(const QString& path, const QByteArray& data, QString* error) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()
		|| !file.commit()) {
		if (error) {
			*error = QStringLiteral("Не удалось записать файл ключа: %1").arg(path);
		}
		return false;
	}
	QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	return true;
}

bool isHexString(const QByteArray& value) {
	if (value.isEmpty()) {
		return false;
	}
	for (const char c : value) {
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
			|| (c >= 'A' && c <= 'F'))) {
			return false;
		}
	}
	return true;
}

bool ensureServerSeed(const QString& dataDir, QByteArray* outSeed, QString* error) {
	const QString path = QDir(dataDir).filePath(QStringLiteral("server.seed"));
	QFile existing(path);
	if (existing.exists()) {
		if (!existing.open(QIODevice::ReadOnly)) {
			*error = QStringLiteral("Не удалось прочитать ключ сервера: %1").arg(path);
			return false;
		}
		const QByteArray raw = existing.readAll();
		QByteArray seed;
		if (raw.size() == 32) {
			seed = raw;
		}
		else if (raw.trimmed().size() == 64 && isHexString(raw.trimmed())) {
			seed = QByteArray::fromHex(raw.trimmed());
		}
		if (seed.size() != 32) {
			*error = QStringLiteral("Файл server.seed должен содержать 32 байта или 64 hex.");
			return false;
		}
		*outSeed = seed;
		return true;
	}
	const QByteArray seed = randomSeed(32);
	if (!writeSecretFile(path, seed, error)) {
		return false;
	}
	*outSeed = seed;
	return true;
}

bool resolveDbKeyHex(const QString& dataDir, QString* outHex, QString* error) {
	const QString path = QDir(dataDir).filePath(QStringLiteral("db.key"));
	QFile existing(path);
	if (existing.exists()) {
		if (!existing.open(QIODevice::ReadOnly)) {
			*error = QStringLiteral("Не удалось прочитать ключ БД сервера: %1").arg(path);
			return false;
		}
		const QByteArray hex = existing.readAll().trimmed();
		if (!isHexString(hex)) {
			*error = QStringLiteral("Файл ключа БД сервера повреждён: %1").arg(path);
			return false;
		}
		*outHex = QString::fromLatin1(hex);
		return true;
	}
	const QByteArray hex = randomSeed(32).toHex();
	if (!writeSecretFile(path, hex + QByteArray("\n"), error)) {
		return false;
	}
	*outHex = QString::fromLatin1(hex);
	return true;
}

bool writeIfChanged(const QString& path, const QByteArray& content,
	bool secretPermissions, QString* error) {
	if (QFileInfo::exists(path)) {
		QFile check(path);
		if (check.open(QIODevice::ReadOnly) && check.readAll() == content) {
			return true;
		}
	}
	if (!writeSecretFile(path, content, error)) {
		return false;
	}
	if (!secretPermissions) {
		QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
			| QFileDevice::ReadGroup | QFileDevice::ReadOther);
	}
	return true;
}

bool isChatServiceClass(const QString& documentClass) {
	const QString lower = documentClass.toLower();
	return lower.contains(QStringLiteral("chat"))
		&& !lower.contains(QStringLiteral("board"));
}

QJsonObject redactForDebug(const QJsonObject& source) {
	QJsonObject result;
	for (auto it = source.constBegin(); it != source.constEnd(); ++it) {
		const QString keyLower = it.key().toLower();
		const bool secretKey = keyLower.contains(QStringLiteral("password"))
			|| keyLower.contains(QStringLiteral("secret"))
			|| keyLower.contains(QStringLiteral("token"))
			|| keyLower.contains(QStringLiteral("private"))
			|| keyLower.contains(QStringLiteral("seed"));
		result.insert(it.key(), secretKey ? QJsonValue(QStringLiteral("***")) : it.value());
	}
	return result;
}

} // namespace

struct CollabRoomHostService::Private : public IPeerTransportListener {
	CollabRoomHostService* q = nullptr;
	Resources* resources = nullptr;
	QPointer<CollabHostService> auditHost;

	CollabRoomHostConfig config;
	IdentityKeys keys;
	QByteArray serverPeerId;
	QString pinHex;
	QString lastTransportError;
	QStringList roomOrderCache;

	std::unique_ptr<SqlCipherRoomStore> store;
	std::unique_ptr<IPeerTransport> transport;
	std::unique_ptr<CollabE2ESession> e2eSession;
	std::unique_ptr<CollabRoomCore> core;
	std::unique_ptr<CollabRoomChatBridge> bridge;
	std::unique_ptr<QTimer> tickTimer;

	QSet<PeerId> connectedPeers;
	QHash<PeerId, IdentityCard> sessionCards;
	QHash<QString, QHash<QString, QString>> roomRoles;
	QSet<QString> lobbyApprovedSubjects;
	QSet<QString> syncedHostServiceIds;
	QSet<QString> combinedLobbySubjects;
	QSet<PeerId> knownLobbyApprovedPeers;
	QSet<PeerId> seenLobbyPeers;
	bool running = false;

	explicit Private(CollabRoomHostService* owner, Resources* resourcesPtr,
		CollabHostService* audit)
		: q(owner), resources(resourcesPtr), auditHost(audit) {
		tickTimer = std::make_unique<QTimer>();
		tickTimer->setInterval(200);
		QObject::connect(tickTimer.get(), &QTimer::timeout, q, [this] {
			if (core) {
				core->tick();
			}
			if (bridge) {
				bridge->tick();
			}
		});
	}

	~Private() override {
		keys.wipe();
	}

	QString subjectForPeer(const PeerId& peer) const {
		const QString hash = sessionCards.value(peer).userHash;
		if (!hash.isEmpty()) {
			return QStringLiteral("user:") + hash;
		}
		return QStringLiteral("peer:") + QString::fromLatin1(normalizePeerId(peer));
	}

	QString serverSubject() const {
		return QStringLiteral("room-server:") + QString::fromLatin1(serverPeerId);
	}

	QString lobbyAccessFilePath() const {
		return QDir(config.dataDir).filePath(QStringLiteral("lobby-access.json"));
	}

	void loadLobbyAccess() {
		lobbyApprovedSubjects.clear();
		QFile file(lobbyAccessFilePath());
		if (!file.open(QIODevice::ReadOnly)) {
			return;
		}
		const auto doc = QJsonDocument::fromJson(file.readAll());
		for (const auto& value : doc.object().value(QStringLiteral("approvedSubjects")).toArray()) {
			const QString subject = value.toString();
			if (!subject.isEmpty()) {
				lobbyApprovedSubjects.insert(subject);
			}
		}
	}

	/// Единый лобби-допуск узла по субъекту: объединение peerAccess CollabHostService
	/// (одобрения на вкладке GNS Node) и списка лобби TCP (lobby-access.json) за
	/// вычетом отозванных/забаненных. Сессия с таким субъектом одобрена в обеих сетях.
	void applyUnifiedLobbyAccess() {
		if (!core) {
			return;
		}
		QSet<QString> combined = lobbyApprovedSubjects;
		QSet<QString> restricted;
		if (auditHost) {
			for (const PeerAccessRecord& record : auditHost->peerAccessRecords()) {
				if (record.decision == QLatin1String("approved")) {
					combined.insert(record.subject);
				}
				else if (record.decision == QLatin1String("revoked")
					|| record.decision == QLatin1String("banned")) {
					restricted.insert(record.subject);
				}
			}
		}
		for (const QString& subject : restricted) {
			combined.remove(subject);
		}
		combinedLobbySubjects = combined;
		core->setLobbyApprovedSubjects(combined);
		for (const PeerId& peer : connectedPeers) {
			const bool approved = combined.contains(subjectForPeer(peer));
			const bool known = knownLobbyApprovedPeers.contains(peer);
			if (approved && !known) {
				knownLobbyApprovedPeers.insert(peer);
				if (seenLobbyPeers.contains(peer)) {
					core->notifyPeerLobbyApproved(peer);
				}
			}
			else if (!approved && known) {
				knownLobbyApprovedPeers.remove(peer);
			}
		}
		emit q->lobbyGuestsChanged();
	}

	bool saveLobbyAccess(QString* error) {
		QJsonArray array;
		QStringList sorted = lobbyApprovedSubjects.values();
		std::sort(sorted.begin(), sorted.end());
		for (const QString& subject : sorted) {
			array.append(subject);
		}
		const QJsonObject root{
			{ QStringLiteral("approvedSubjects"), array },
		};
		QSaveFile file(lobbyAccessFilePath());
		if (!file.open(QIODevice::WriteOnly)
			|| file.write(QJsonDocument(root).toJson(QJsonDocument::Compact)) < 0
			|| !file.commit()) {
			if (error) {
				*error = QStringLiteral("Не удалось сохранить список одобренных в лобби (lobby-access.json).");
			}
			return false;
		}
		return true;
	}

	bool applyRoomConfig(const ServiceDescriptor& desc, const AccessPolicy& policy,
		const QHash<QString, QString>& roles, QString* error) {
		if (!core || !store) {
			if (error) {
				*error = QStringLiteral("Сервер комнат не запущен.");
			}
			return false;
		}
		const auto prevRoles = core->rolesForService(desc.id);
		for (auto it = prevRoles.constBegin(); it != prevRoles.constEnd(); ++it) {
			if (!roles.contains(it.key())) {
				store->removeRole(desc.id, it.key(), nullptr);
			}
		}
		roomRoles.insert(desc.id, roles);
		return core->addOrUpdateService(desc, policy, roles, error);
	}

	bool canModerateSubject(const QString& subject) const {
		if (subject.isEmpty()) {
			return false;
		}
		if (subject == serverSubject() || !core) {
			return subject == serverSubject();
		}
		for (const auto& desc : core->catalog().services()) {
			if (RoomBoardRules::isOwnerSubject(desc, subject)) {
				return true;
			}
			const auto roles = core->rolesForService(desc.id);
			const QString roleName = roles.value(subject).isEmpty()
				? roles.value(RoomBoardRules::bareSubject(subject)) : roles.value(subject);
			if (const auto role = serviceRoleFromName(roleName)) {
				if (roleCanModerate(*role)) {
					return true;
				}
			}
		}
		return false;
	}

	void emitLog(const QString& line) {
		qInfo().noquote() << QStringLiteral("CollabRoomHost:") << line;
		emit q->logMessage(line);
	}

	void appendAudit(const QString& action, const QString& target,
		const QString& details, const QString& actor) {
		AuditEntry entry;
		entry.serviceId.clear(); // серверный аудит: виден в host->auditServer()
		entry.actor = actor.isEmpty() ? serverSubject() : actor;
		entry.action = action;
		entry.target = target;
		entry.details = details;
		entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
		if (auditHost) {
			auditHost->recordAuditEntry(entry);
		}
		emit q->auditAppended();
	}

	void emitDebugEvent(const PeerId& peer, const QString& direction,
		const QString& userLabel, const QByteArray& plainPayload) {
		const auto doc = QJsonDocument::fromJson(plainPayload);
		const QJsonObject body = doc.isObject() ? doc.object() : QJsonObject();
		QString serviceId = body.value(QStringLiteral("service")).toString();
		if (serviceId.isEmpty()) {
			serviceId = body.value(QStringLiteral("serviceId")).toString();
		}
		if (serviceId.isEmpty()) {
			serviceId = config.defaultRoomId;
		}
		QString serviceName;
		if (core) {
			if (const auto descriptor = core->catalog().service(serviceId)) {
				serviceName = descriptor->name;
			}
		}

		CollabDebugEvent event;
		event.timestampMs = QDateTime::currentMSecsSinceEpoch();
		event.direction = direction;
		event.serviceId = serviceId;
		event.serviceName = serviceName;
		event.user = userLabel;
		const QJsonObject redacted = redactForDebug(body);
		event.payload = body.isEmpty()
			? plainPayload
			: QJsonDocument(redacted).toJson(QJsonDocument::Compact);
		Q_UNUSED(peer);
		emit q->debugEvent(event);
	}

	QString resolveDataDir(const CollabRoomHostConfig& requested) const {
		if (!requested.dataDir.trimmed().isEmpty()) {
			return QDir(requested.dataDir.trimmed()).absolutePath();
		}
		if (resources) {
			if (const auto dbDir = resources->Directories.get(QStringLiteral("path.databases"))) {
				return QDir(dbDir->filePath(QStringLiteral("collab-room-host"))).absolutePath();
			}
			if (const auto profileDir = resources->currentProfilePath()) {
				return QDir(profileDir->filePath(QStringLiteral("room-host"))).absolutePath();
			}
		}
		return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
			.filePath(QStringLiteral("redcomplex-collab-room-host"));
	}

	bool extractDefaultTlsFiles(QString* certOut, QString* keyOut, QString* error) {
		// Статическая библиотека модуля: явно инициализируем .qrc, чтобы линковщик
		// не отбросил объектный файл ресурсов из архива.
		Q_INIT_RESOURCE(collab_module_resources);
		const QString tlsDir = QDir(config.dataDir).filePath(QStringLiteral("tls"));
		QFile certRes(QStringLiteral(":/collab/dev-room-tls/server.pem"));
		QFile keyRes(QStringLiteral(":/collab/dev-room-tls/server.key"));
		if (!certRes.open(QIODevice::ReadOnly) || !keyRes.open(QIODevice::ReadOnly)) {
			*error = QStringLiteral("Встроенный dev-сертификат отсутствует в ресурсах приложения.");
			return false;
		}
		*certOut = QDir(tlsDir).filePath(QStringLiteral("dev-server.pem"));
		*keyOut = QDir(tlsDir).filePath(QStringLiteral("dev-server.key"));
		if (!writeIfChanged(*certOut, certRes.readAll(), false, error)
			|| !writeIfChanged(*keyOut, keyRes.readAll(), true, error)) {
			return false;
		}
		return true;
	}

	void inspectOutgoingForAudit(const PeerId& peer, const QByteArray& plainPayload) {
		const auto decoded = CollabMessages::decode(plainPayload, nullptr);
		if (!decoded) {
			return;
		}
		const QString& type = decoded->type;
		const QJsonObject& body = decoded->body;
		const QString peerText = QString::fromLatin1(peer);
		const QString peerSubject = subjectForPeer(peer);

		if (type == QLatin1String("chat-joined")) {
			ChatSyncMessages::ChatJoinedInfo info;
			if (ChatSyncMessages::decodeChatJoined(body, &info, nullptr)) {
				appendAudit(QStringLiteral("roomhost.chat.join"), peerText,
					QStringLiteral("Комната %1; роль %2; canSend=%3")
						.arg(info.serviceId, info.role.isEmpty() ? QStringLiteral("member") : info.role)
						.arg(info.canSend ? QStringLiteral("true") : QStringLiteral("false")),
					peerSubject);
			}
		}
		else if (type == QLatin1String("chat-error")) {
			ChatSyncMessages::ChatError chatError;
			if (ChatSyncMessages::decodeChatError(body, &chatError, nullptr)) {
				appendAudit(QStringLiteral("roomhost.chat.error"), peerText,
					QStringLiteral("Код %1; комната %2; %3")
						.arg(chatError.code, chatError.serviceId, chatError.reason),
					peerSubject);
			}
		}
		else if (type == QLatin1String("access-denied")) {
			const QString key = body.value(QStringLiteral("key")).toString(
				body.value(QStringLiteral("reason")).toString());
			appendAudit(QStringLiteral("roomhost.access.denied"), peerText,
				QStringLiteral("Отказ доступа к комнате: %1").arg(key), peerSubject);
		}
	}

	// IPeerTransportListener
	void onPeerConnected(const PeerSessionInfo& session) override {
		if (!running || !e2eSession) {
			return;
		}
		if (!e2eSession->addPeer(session)) {
			qWarning() << "CollabRoomHost: пир без обязательного E2E отключён" << session.id;
			appendAudit(QStringLiteral("roomhost.client.denied"), QString::fromLatin1(session.id),
				QStringLiteral("Пир без feature collab.e2e.v1 / box-ключа отключён"), serverSubject());
			if (transport) {
				transport->disconnect(session.id, DisconnectReason::ProtocolError);
			}
			return;
		}
		connectedPeers.insert(session.id);
		sessionCards.insert(session.id, session.identity);
		if (core) {
			core->onPeerConnected(session);
		}
		seenLobbyPeers.insert(session.id);
		if (core && core->isPeerLobbyApproved(session.id)) {
			knownLobbyApprovedPeers.insert(session.id);
		}
		appendAudit(QStringLiteral("roomhost.client.connect"), QString::fromLatin1(session.id),
			QStringLiteral("Клиент подключён к серверу комнат (E2E); порт %1").arg(localPortSafe()),
			subjectForPeer(session.id));
		emitLog(QStringLiteral("Клиент подключён: %1").arg(subjectForPeer(session.id)));
		emit q->clientsChanged();
		emit q->lobbyGuestsChanged();
	}

	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override {
		connectedPeers.remove(peer);
		knownLobbyApprovedPeers.remove(peer);
		seenLobbyPeers.remove(peer);
		sessionCards.remove(peer);
		if (e2eSession) {
			e2eSession->removePeer(peer);
		}
		if (core) {
			core->onPeerDisconnected(peer);
		}
		appendAudit(QStringLiteral("roomhost.client.disconnect"), QString::fromLatin1(peer),
			QStringLiteral("Причина разрыва: %1").arg(static_cast<int>(reason)), serverSubject());
		emit q->clientsChanged();
		emit q->lobbyGuestsChanged();
	}

	void onMessage(const PeerId& peer, ChannelId channel, const QByteArray& payload) override {
		if (!running || !e2eSession || !core) {
			return;
		}
		const auto plain = e2eSession->decryptIncoming(peer, channel, payload);
		if (!plain) {
			return;
		}
		emitDebugEvent(peer, QStringLiteral("in"), subjectForPeer(peer), *plain);
		if (bridge && bridge->interceptTcpMessage(peer, channel, *plain)) {
			return;
		}
		core->handleMessage(peer, channel, *plain);
	}

	void onTransportError(const QString& context, const QString& message) override {
		lastTransportError = message;
		qWarning() << "CollabRoomHost transport error:" << context << message;
		emitLog(QStringLiteral("Ошибка транспорта [%1]: %2").arg(context, message));
	}

	quint16 localPortSafe() const {
		return transport ? transport->localPort() : 0;
	}
};

CollabRoomHostService::CollabRoomHostService(Resources* resources,
	CollabHostService* auditHost, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this, resources, auditHost)) {
	if (auditHost) {
		connect(auditHost, &CollabHostService::servicesChanged, this,
			&CollabRoomHostService::syncHostChatServices);
		connect(auditHost, &CollabHostService::accessChanged, this,
			[this](const QString&) { syncHostChatServices(); });
		connect(auditHost, &CollabHostService::rolesChanged, this,
			[this](const QString&) { syncHostChatServices(); });
		connect(auditHost, &CollabHostService::joinedServicesChanged, this,
			[this]() { syncHostChatServices(); });
		connect(auditHost, &CollabHostService::remoteCatalogChanged, this,
			[this](const PeerId&) { syncHostChatServices(); });
		connect(auditHost, &CollabHostService::authorityChanged, this,
			[this](const QString&) { syncHostChatServices(); });
		connect(auditHost, &CollabHostService::peerAccessChanged, this,
			[this]() { if (d->running) { d->applyUnifiedLobbyAccess(); } });
	}
}

CollabRoomHostService::~CollabRoomHostService() {
	stop();
}

bool CollabRoomHostService::start(const CollabRoomHostConfig& requested,
	QString* error) {
	QString localError;
	if (!error) {
		error = &localError;
	}

	if (d->running) {
		stop();
	}

	CollabRoomHostConfig cfg = requested;
	cfg.dataDir = d->resolveDataDir(requested);
	d->config = cfg;
	if (!QDir().mkpath(cfg.dataDir)) {
		*error = QStringLiteral("Не удалось создать каталог данных сервера комнат: %1").arg(cfg.dataDir);
		return false;
	}

	QByteArray seed;
	if (!ensureServerSeed(cfg.dataDir, &seed, error)) {
		return false;
	}
	const auto derived = Identity::fromMasterSeed(seed, error);
	seed.fill('\0');
	if (!derived || !derived->isValid()) {
		d->keys.wipe();
		if (error->isEmpty()) {
			*error = QStringLiteral("Не удалось вывести ключи идентичности сервера из server.seed.");
		}
		return false;
	}
	d->keys = *derived;

	QString dbKeyHex;
	if (!resolveDbKeyHex(cfg.dataDir, &dbKeyHex, error)) {
		d->keys.wipe();
		return false;
	}

	TcpTlsOptions tls;
	QString certFile = cfg.tlsCertFile.trimmed();
	QString keyFile = cfg.tlsKeyFile.trimmed();
	d->pinHex.clear();
	if (cfg.insecurePlainTcp) {
		tls.mode = TcpTlsMode::PlainTcp;
		tls.allowInsecureDev = true;
		qWarning() << "CollabRoomHost: ВНИМАНИЕ — сервер комнат запущен в открытом TCP без TLS (только для dev-теста LAN)!";
	}
	else {
		if (certFile.isEmpty() && keyFile.isEmpty()) {
			if (!d->extractDefaultTlsFiles(&certFile, &keyFile, error)) {
				d->keys.wipe();
				return false;
			}
		}
		else if (certFile.isEmpty() || keyFile.isEmpty()) {
			*error = QStringLiteral("Укажите оба файла TLS (сертификат и ключ) или оставьте оба поля пустыми для встроенного dev-сертификата.");
			d->keys.wipe();
			return false;
		}
		const auto certs = QSslCertificate::fromPath(certFile, QSsl::Pem);
		if (certs.isEmpty() || certs.first().isNull()) {
			*error = QStringLiteral("Не удалось прочитать сертификат PEM сервера: %1").arg(certFile);
			d->keys.wipe();
			return false;
		}
		tls.mode = TcpTlsMode::TlsRequired;
		tls.serverCertificateFile = certFile;
		tls.serverPrivateKeyFile = keyFile;
		d->pinHex = QString::fromLatin1(
			TcpTlsOptions::certificateSha256Fingerprint(certs.first()).toHex());
	}

	auto store = std::make_unique<SqlCipherRoomStore>();
	if (!store->open(QDir(cfg.dataDir).filePath(QStringLiteral("room.db")), dbKeyHex, error)) {
		d->keys.wipe();
		return false;
	}
	dbKeyHex.fill('0');

	auto transport = std::make_unique<TcpPeerTransport>(true);
	const QHostAddress bindAddr(cfg.bindAddress.trimmed().isEmpty()
		? QStringLiteral("0.0.0.0") : cfg.bindAddress.trimmed());
	if (bindAddr.isNull()) {
		*error = QStringLiteral("Некорректный адрес привязки сервера: %1").arg(cfg.bindAddress);
		store->close();
		d->keys.wipe();
		return false;
	}
	transport->setBindAddress(bindAddr);
	transport->setTlsOptions(tls);

	// Порядок объявления и разрушения в Private важен: transport живёт дольше e2eSession.
	d->store = std::move(store);
	d->transport = std::move(transport);

	d->e2eSession = std::make_unique<CollabE2ESession>(
		std::make_shared<IdentityCollabCrypto>(d->keys),
		[this](const PeerId& peer, ChannelId channel, const QByteArray& bytes,
			QString* sendError) -> bool {
			if (!d->transport) {
				return false;
			}
			auto* ch = d->transport->channel(peer, channel);
			if (!ch || ch->send(bytes) != SendStatus::Ok) {
				if (sendError) {
					*sendError = QStringLiteral("Ошибка отправки в TCP-транспорт.");
				}
				return false;
			}
			return true;
		});

	TransportConfig transportConfig;
	transportConfig.appId = QByteArrayLiteral("redcomplex.tools");
	transportConfig.displayName = QStringLiteral("CollabRoom (Launcher)");
	transportConfig.role = PeerRole::Host;
	transportConfig.listenPort = cfg.port;
	transportConfig.lanDiscovery = false;
	transportConfig.discoveryAnnounce = false;
	transportConfig.roomPassword = cfg.roomPassword.toUtf8();
	transportConfig.channels = CollabDefaults::defaultChannelSpecs();
	transportConfig.features = CollabDefaults::defaultCollabFeatures();
	transportConfig.capabilities.insert(QStringLiteral("collab.server"), true);
	transportConfig.identity = Identity::createCard(d->keys,
		QStringLiteral("CollabRoom (Launcher)"));
	auto sharedKeys = std::make_shared<IdentityKeys>(d->keys);
	transportConfig.signTranscript = [sharedKeys](const QByteArray& transcript) {
		return Identity::sign(*sharedKeys, transcript);
	};
	transportConfig.maxPeers = 64;

	d->lastTransportError.clear();
	d->transport->setListener(d.get());
	if (!d->transport->start(transportConfig)) {
		*error = QStringLiteral("Сервер комнат TCP не стартовал на %1:%2. %3")
			.arg(cfg.bindAddress).arg(cfg.port).arg(d->lastTransportError);
		stop();
		return false;
	}
	d->serverPeerId = d->transport->localPeerId();
	d->e2eSession->setGroupAuthority(true);

	CollabRoomCoreConfig coreConfig;
	coreConfig.serverPeerIdHex = QString::fromLatin1(d->serverPeerId);
	coreConfig.serverName = QStringLiteral("Launcher Room");
	coreConfig.maxPeers = 64;
	coreConfig.maxParticipants = 128;
	coreConfig.lobbyRequired = cfg.lobbyApprovalRequired;
	if (!cfg.guestRoomId.trimmed().isEmpty()) {
		coreConfig.guestRoomId = cfg.guestRoomId.trimmed();
	}

	CollabRoomCallbacks callbacks;
	callbacks.sendToPeer = [this](const PeerId& peer, ChannelId channel,
		const QByteArray& payload) {
		if (!d->e2eSession) {
			return;
		}
		d->emitDebugEvent(peer, QStringLiteral("out"), d->subjectForPeer(peer), payload);
		d->inspectOutgoingForAudit(peer, payload);
		d->e2eSession->send(peer, channel, payload, nullptr);
	};
	callbacks.isPeerConnected = [this](const PeerId& peer) {
		return d->connectedPeers.contains(peer);
	};
	callbacks.userHashForPeer = [this](const PeerId& peer) {
		return d->sessionCards.value(peer).userHash;
	};
	callbacks.subjectForPeer = [this](const PeerId& peer) {
		return d->subjectForPeer(peer);
	};
	callbacks.onLocalChat = [this](const PeerId& peer, const ChatMessage& message) {
		if (d->bridge) {
			d->bridge->onLocalChat(peer, message);
		}
	};

	d->core = std::make_unique<CollabRoomCore>(coreConfig, d->store.get(), callbacks);
	if (!d->core->initialize(error)) {
		stop();
		return false;
	}

	d->loadLobbyAccess();
	d->core->setLobbyApprovedSubjects(d->lobbyApprovedSubjects);
	d->running = true;
	d->tickTimer->start();

	if (coreConfig.lobbyRequired) {
		QString guestRoomError;
		if (!addOrUpdateChatRoom(coreConfig.guestRoomId,
			QStringLiteral("Гостевая комната"), true, &guestRoomError)) {
			qWarning() << "CollabRoomHost: гостевая комната не создана:" << guestRoomError;
			*error = guestRoomError;
			stop();
			return false;
		}
	}

	if (!cfg.defaultRoomId.trimmed().isEmpty()
		&& !d->core->catalog().service(cfg.defaultRoomId.trimmed()).has_value()) {
		QString roomError;
		const QString roomName = cfg.defaultRoomName.trimmed().isEmpty()
			? cfg.defaultRoomId.trimmed() : cfg.defaultRoomName.trimmed();
		if (!addOrUpdateChatRoom(cfg.defaultRoomId.trimmed(), roomName, true, &roomError)) {
			qWarning() << "CollabRoomHost: комната по умолчанию не создана:" << roomError;
			d->emitLog(QStringLiteral("Комната по умолчанию не создана: %1").arg(roomError));
		}
	}
	syncHostChatServices();

	if (d->auditHost) {
		CollabRoomChatBridgeDeps bridgeDeps;
		bridgeDeps.host = d->auditHost;
		bridgeDeps.core = d->core.get();
		bridgeDeps.sendTcpControl = [this](const PeerId& peer, const QByteArray& payload) {
			if (d->e2eSession) {
				d->e2eSession->send(peer, kControlChannel, payload, nullptr);
			}
		};
		bridgeDeps.subjectForTcpPeer = [this](const PeerId& peer) {
			return d->subjectForPeer(peer);
		};
		bridgeDeps.syncRooms = [this]() {
			if (d->running) {
				syncHostChatServices();
			}
		};
		d->bridge = std::make_unique<CollabRoomChatBridge>(bridgeDeps);
		d->applyUnifiedLobbyAccess();
		syncHostChatServices();
		d->bridge->start();
	}
	else {
		d->applyUnifiedLobbyAccess();
	}

	d->appendAudit(QStringLiteral("roomhost.start"), QString::fromLatin1(d->serverPeerId),
		QStringLiteral("Сервер комнат запущен на %1:%2; защита: %3")
			.arg(d->config.bindAddress)
			.arg(d->transport->localPort())
			.arg(cfg.insecurePlainTcp
				? QStringLiteral("plain TCP (dev, без TLS)")
				: QStringLiteral("TLS")),
		d->serverSubject());
	d->emitLog(QStringLiteral("Сервер комнат слушает %1 (peerId %2, отпечаток сертификата %3)")
		.arg(serverEndpointHint(), QString::fromLatin1(d->serverPeerId), d->pinHex));

	emit statusChanged();
	emit roomsChanged();
	emit clientsChanged();
	return true;
}

void CollabRoomHostService::stop() {
	const bool wasRunning = d->running;
	d->running = false;
	d->tickTimer->stop();
	d->bridge.reset();
	if (d->core) {
		d->core->flushAll(nullptr);
	}
	d->core.reset();
	if (d->transport) {
		d->transport->setListener(nullptr);
		d->transport->stop();
		d->transport.reset();
	}
	d->e2eSession.reset();
	if (d->store) {
		d->store->close();
	}
	d->store.reset();
	d->connectedPeers.clear();
	d->sessionCards.clear();
	d->roomRoles.clear();
	d->lobbyApprovedSubjects.clear();
	d->combinedLobbySubjects.clear();
	d->knownLobbyApprovedPeers.clear();
	d->seenLobbyPeers.clear();
	d->syncedHostServiceIds.clear();
	d->keys.wipe();

	if (wasRunning) {
		d->appendAudit(QStringLiteral("roomhost.stop"),
			QString::fromLatin1(d->serverPeerId),
			QStringLiteral("Встроенный сервер комнат остановлен"), d->serverSubject());
		d->emitLog(QStringLiteral("Сервер комнат остановлен."));
	}
	d->serverPeerId.clear();
	d->pinHex.clear();

	emit statusChanged();
	emit clientsChanged();
	emit roomsChanged();
}

bool CollabRoomHostService::isRunning() const {
	return d->running;
}

quint16 CollabRoomHostService::localPort() const {
	return d->running && d->transport ? d->transport->localPort() : 0;
}

QByteArray CollabRoomHostService::localPeerIdHex() const {
	return d->serverPeerId;
}

QString CollabRoomHostService::certificatePinSha256Hex() const {
	return d->pinHex;
}

QString CollabRoomHostService::serverEndpointHint() const {
	const QStringList endpoints = serverEndpointHints();
	return endpoints.isEmpty() ? QString() : endpoints.first();
}

QStringList CollabRoomHostService::serverEndpointHints() const {
	QStringList result;
	if (!d->running || !d->transport) {
		return result;
	}
	const quint16 port = d->transport->localPort();
	auto formatEndpoint = [port](QString host) {
		if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('['))) {
			host = QLatin1Char('[') + host + QLatin1Char(']');
		}
		return QStringLiteral("%1:%2").arg(host).arg(port);
	};

	const QString bind = d->config.bindAddress.trimmed();
	if (!bind.isEmpty() && bind != QLatin1String("0.0.0.0") && bind != QLatin1String("::")) {
		result.append(formatEndpoint(bind));
		return result;
	}

	// Wildcard bind (0.0.0.0 / ::) слушает все интерфейсы: 0.0.0.0 клиенту ввести
	// нельзя, поэтому показываем реальные LAN IPv4 машины и loopback отдельно.
	for (const QHostAddress& address : QNetworkInterface::allAddresses()) {
		if (address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback()
			|| address.isInSubnet(QHostAddress(QStringLiteral("169.254.0.0")), 16)) {
			continue;
		}
		const QString endpoint = formatEndpoint(address.toString());
		if (!result.contains(endpoint)) {
			result.append(endpoint);
		}
	}
	result.append(formatEndpoint(QStringLiteral("127.0.0.1")));
	return result;
}

CollabRoomHostConfig CollabRoomHostService::config() const {
	return d->config;
}

int CollabRoomHostService::connectedClientCount() const {
	return d->running ? d->connectedPeers.size() : 0;
}

bool CollabRoomHostService::addOrUpdateChatRoom(const QString& serviceId,
	const QString& title, bool openAccess, QString* error) {
	QString localError;
	if (!error) {
		error = &localError;
	}
	if (!d->running || !d->core) {
		*error = QStringLiteral("Сервер комнат не запущен.");
		return false;
	}
	const QString id = serviceId.trimmed();
	for (const QChar ch : id) {
		if (ch.isSpace() || (ch.unicode() < 32 || ch.unicode() == 127)) {
			*error = QStringLiteral("Идентификатор комнаты не должен содержать пробелов и управляющих символов.");
			return false;
		}
	}
	if (id.isEmpty()) {
		*error = QStringLiteral("Укажите идентификатор комнаты (serviceId).");
		return false;
	}

	const QString name = title.trimmed().isEmpty() ? id : title.trimmed();
	ServiceDescriptor descriptor;
	if (const auto existing = d->core->catalog().service(id)) {
		descriptor = *existing;
	}
	descriptor.id = id;
	descriptor.kind = QStringLiteral("document-room");
	descriptor.name = name;
	descriptor.enabled = true;
	if (descriptor.owner.isEmpty()) {
		descriptor.owner = d->serverSubject();
	}
	descriptor.trustMode = openAccess ? ServiceTrustMode::Open : ServiceTrustMode::GuestRoom;
	descriptor.maxParticipants = qMax(descriptor.maxParticipants, static_cast<quint32>(16));
	descriptor.document.id = id + QStringLiteral("-chat");
	descriptor.document.documentClass = QStringLiteral("collab-chat");
	descriptor.document.title = name;
	descriptor.document.storageKind = QStringLiteral("buffer");
	descriptor.document.storageRef = QStringLiteral("room:") + id;

	const bool existed = d->core->catalog().service(id).has_value();
	AccessPolicy policy = existed && !openAccess
		? d->core->policyForService(id) : AccessPolicy();
	const auto declarations = DocumentRights::declarationsFor(QStringLiteral("collab-chat"));
	if (openAccess) {
		for (const QString& key : { QStringLiteral("chat.read"), QStringLiteral("chat.send") }) {
			AccessRule rule;
			rule.subject = QStringLiteral("all");
			rule.scope = QStringLiteral("service");
			rule.key = key;
			rule.value = QJsonValue(QStringLiteral("allow"));
			if (!policy.setRule(rule, declarations, error)) {
				return false;
			}
		}
	}

	const QHash<QString, QString> roles = existed
		? d->core->rolesForService(id) : QHash<QString, QString>();
	if (!d->applyRoomConfig(descriptor, policy, roles, error)) {
		return false;
	}
	d->core->broadcastCatalog();
	d->core->flushDirty(nullptr);
	d->appendAudit(QStringLiteral("roomhost.room.save"), id,
		QStringLiteral("Комната «%1»; openAccess=%2")
			.arg(name, openAccess ? QStringLiteral("true") : QStringLiteral("false")),
		d->serverSubject());
	emit roomsChanged();
	return true;
}

bool CollabRoomHostService::removeChatRoom(const QString& serviceId,
	QString* error) {
	QString localError;
	if (!error) {
		error = &localError;
	}
	if (!d->running || !d->core) {
		*error = QStringLiteral("Сервер комнат не запущен.");
		return false;
	}
	const QString id = serviceId.trimmed();
	if (id.isEmpty() || (d->config.lobbyApprovalRequired && id == d->config.guestRoomId)) {
		*error = QStringLiteral("Эту комнату нельзя удалить.");
		return false;
	}
	if (!d->core->removeService(id, error)) {
		return false;
	}
	d->roomRoles.remove(id);
	d->core->broadcastCatalog();
	d->appendAudit(QStringLiteral("roomhost.room.remove"), id,
		QStringLiteral("Комната удалена с сервера комнат"), d->serverSubject());
	emit roomsChanged();
	return true;
}

void CollabRoomHostService::syncHostChatServices() {
	if (!d->running || !d->core || !d->auditHost) {
		return;
	}
	QSet<QString> currentIds;
	QSet<QString> remoteBridgeIds;
	for (const ServiceDescriptor& source : d->auditHost->services()) {
		if (source.id.trimmed().isEmpty() || source.id == d->config.guestRoomId) {
			continue;
		}
		if (!isChatServiceClass(source.document.documentClass)) {
			continue;
		}
		currentIds.insert(source.id);
		if (!source.enabled) {
			continue;
		}
		QHash<QString, QString> roles;
		const auto hostRoles = d->auditHost->serviceRoles(source.id);
		for (auto it = hostRoles.constBegin(); it != hostRoles.constEnd(); ++it) {
			QString subject = it.key();
			if (!subject.startsWith(QStringLiteral("user:"))
				&& !subject.startsWith(QStringLiteral("peer:"))) {
				subject = QStringLiteral("user:") + subject;
			}
			roles.insert(subject, serviceRoleName(it.value()));
		}
		QString err;
		if (!d->applyRoomConfig(source, d->auditHost->accessPolicy(source.id),
			roles, &err)) {
			qWarning() << "CollabRoomHost: не удалось синхронизировать чат-сервис"
				<< source.id << err;
		}
	}

	// Чаты из каталога узла (сети GNS, включая удалённые сервисы соседних ноутбуков):
	// мост допускает в них телефоны из лобби и обеспечивает общий чат между всеми.
	for (const LobbyService& entry : d->auditHost->lobby()) {
		if (entry.local || !entry.descriptor.enabled) {
			continue;
		}
		const ServiceDescriptor& source = entry.descriptor;
		if (source.id.trimmed().isEmpty() || currentIds.contains(source.id)
			|| source.id == d->config.guestRoomId
			|| !isChatServiceClass(source.document.documentClass)) {
			continue;
		}
		currentIds.insert(source.id);
		remoteBridgeIds.insert(source.id);
		QHash<QString, QString> roles;
		const auto hostRoles = d->auditHost->serviceRoles(source.id);
		for (auto it = hostRoles.constBegin(); it != hostRoles.constEnd(); ++it) {
			QString subject = it.key();
			if (!subject.startsWith(QStringLiteral("user:"))
				&& !subject.startsWith(QStringLiteral("peer:"))) {
				subject = QStringLiteral("user:") + subject;
			}
			roles.insert(subject, serviceRoleName(it.value()));
		}
		QString err;
		if (!d->applyRoomConfig(source, d->auditHost->accessPolicy(source.id),
			roles, &err)) {
			qWarning() << "CollabRoomHost: не удалось синхронизировать удалённый чат-сервис"
				<< source.id << err;
		}
	}
	d->core->setBridgeServiceIds(currentIds, remoteBridgeIds);

	// Раньше синхронизированные, но уже удалённые/выключенные на хосте сервисы скрываем.
	for (const QString& oldId : d->syncedHostServiceIds) {
		if (currentIds.contains(oldId)) {
			continue;
		}
		if (const auto existing = d->core->catalog().service(oldId)) {
			ServiceDescriptor desc = *existing;
			desc.enabled = false;
			d->applyRoomConfig(desc, d->core->policyForService(oldId),
				d->core->rolesForService(oldId), nullptr);
		}
	}
	d->syncedHostServiceIds = currentIds;
	d->core->broadcastCatalog();
	emit roomsChanged();
}

QVector<CollabRoomLobbyGuest> CollabRoomHostService::pendingLobbyGuests() const {
	QVector<CollabRoomLobbyGuest> result;
	if (!d->running || !d->core || !d->config.lobbyApprovalRequired) {
		return result;
	}
	QVector<PeerId> peers = d->connectedPeers.values();
	std::sort(peers.begin(), peers.end());
	for (const PeerId& peer : peers) {
		if (d->core->isPeerLobbyApproved(peer)) {
			continue;
		}
		CollabRoomLobbyGuest guest;
		guest.peerIdHex = QString::fromLatin1(peer);
		guest.subject = d->subjectForPeer(peer);
		const IdentityCard card = d->sessionCards.value(peer);
		guest.displayName = card.displayName.isEmpty()
			? guest.subject : card.displayName;
		result.append(guest);
	}
	return result;
}

bool CollabRoomHostService::isLobbyApprovedSubject(const QString& subject) const {
	if (d->core) {
		return d->combinedLobbySubjects.contains(subject.trimmed());
	}
	return d->lobbyApprovedSubjects.contains(subject.trimmed());
}

bool CollabRoomHostService::approveLobbyGuest(const QString& peerIdHex,
	const QString& approverSubject, QString* error) {
	QString localError;
	if (!error) {
		error = &localError;
	}
	if (!d->running || !d->core || !d->config.lobbyApprovalRequired) {
		*error = QStringLiteral("Лобби-режим сервера комнат не запущен.");
		return false;
	}
	if (!approverSubject.trimmed().isEmpty()
		&& !d->canModerateSubject(approverSubject.trimmed())) {
		*error = QStringLiteral("Одобрение в лобби разрешено только владельцу сервера или модератору/администратору сервиса.");
		return false;
	}
	const QString wantedHex = peerIdHex.trimmed().toLower();
	PeerId foundPeer;
	for (const PeerId& candidate : d->connectedPeers) {
		if (QString::fromLatin1(candidate).toLower() == wantedHex) {
			foundPeer = candidate;
			break;
		}
	}
	if (foundPeer.isEmpty()) {
		*error = QStringLiteral("Гость с таким подключением не найден (он мог отключиться).");
		return false;
	}

	const QString subject = d->subjectForPeer(foundPeer);
	d->lobbyApprovedSubjects.insert(subject);
	if (!d->saveLobbyAccess(error)) {
		d->lobbyApprovedSubjects.remove(subject);
		return false;
	}
	if (d->auditHost) {
		// Общий допуск по субъекту: одобренный на TCP-сервере пользователь
		// одобряется и для GNS-узла (и наоборот — через peerAccessChanged).
		d->auditHost->setPeerAccessDecision(subject, QStringLiteral("approved"), nullptr);
	}
	d->applyUnifiedLobbyAccess();
	d->appendAudit(QStringLiteral("roomhost.lobby.approve"), wantedHex,
		QStringLiteral("Гость %1 допущен в лобби сервера комнат").arg(subject),
		approverSubject.trimmed().isEmpty() ? d->serverSubject() : approverSubject.trimmed());
	d->emitLog(QStringLiteral("Гость %1 одобрен в лобби.").arg(subject));
	emit lobbyGuestsChanged();
	emit clientsChanged();
	return true;
}

bool CollabRoomHostService::denyLobbyGuest(const QString& peerIdHex,
	const QString& reason, const QString& approverSubject, QString* error) {
	QString localError;
	if (!error) {
		error = &localError;
	}
	if (!d->running || !d->core || !d->config.lobbyApprovalRequired) {
		*error = QStringLiteral("Лобби-режим сервера комнат не запущен.");
		return false;
	}
	if (!approverSubject.trimmed().isEmpty()
		&& !d->canModerateSubject(approverSubject.trimmed())) {
		*error = QStringLiteral("Отклонять гостей может только владелец сервера или модератор/администратор.");
		return false;
	}
	const QString wantedHex = peerIdHex.trimmed().toLower();
	PeerId foundPeer;
	for (const PeerId& candidate : d->connectedPeers) {
		if (QString::fromLatin1(candidate).toLower() == wantedHex) {
			foundPeer = candidate;
			break;
		}
	}
	if (foundPeer.isEmpty()) {
		*error = QStringLiteral("Гость с таким подключением не найден.");
		return false;
	}
	const QString text = reason.trimmed().isEmpty()
		? QStringLiteral("Модератор или администратор отклонил вход в лобби.") : reason.trimmed();
	d->core->notifyPeerLobbyDenied(foundPeer, text);
	d->appendAudit(QStringLiteral("roomhost.lobby.deny"), wantedHex,
		QStringLiteral("Гостю отказано во входе в лобби: %1").arg(text),
		approverSubject.trimmed().isEmpty() ? d->serverSubject() : approverSubject.trimmed());
	emit lobbyGuestsChanged();
	return true;
}

QVector<CollabRoomHostRoomSummary> CollabRoomHostService::roomsSummary() const {
	QVector<CollabRoomHostRoomSummary> result;
	if (!d->running || !d->core) {
		return result;
	}
	const auto array = d->core->statusSummary().value(QStringLiteral("rooms")).toArray();
	result.reserve(array.size());
	for (const auto& value : array) {
		const QJsonObject obj = value.toObject();
		CollabRoomHostRoomSummary summary;
		summary.id = obj.value(QStringLiteral("id")).toString();
		summary.name = obj.value(QStringLiteral("name")).toString();
		summary.peers = obj.value(QStringLiteral("peers")).toInt();
		summary.chatSubscribers = obj.value(QStringLiteral("chatSubscribers")).toInt();
		summary.chatMessages = static_cast<qint64>(
			obj.value(QStringLiteral("chatMessages")).toDouble());
		result.append(summary);
	}
	return result;
}
