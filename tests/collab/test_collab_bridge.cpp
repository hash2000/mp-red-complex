#include <QtTest/QtTest>

#include "Content/ChatClientModule/session/chat_client_session.h"
#include "Content/ChatClientModule/session/chat_client_types.h"
#include "Content/ChatClientModule/store/i_chat_client_store.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
#include "Content/CollabModule/storage/i_collab_storage.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"

#include <QCryptographicHash>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <functional>
#include <memory>

namespace {

class TestController : public CommandController {
public:
	TestController() : CommandController(nullptr, nullptr) {
	}
	~TestController() override = default;

	CommandProcessor* commandProcessor() const override {
		return nullptr;
	}
	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}
};

QByteArray masterSeed(quint32 tag) {
	QByteArray seed(32, Qt::Uninitialized);
	for (int i = 0; i < seed.size(); ++i) {
		seed[i] = static_cast<char>((tag * 31 + i * 17 + 7) & 0xff);
	}
	return seed;
}

QString subjectOfPhone(quint32 tag) {
	return QStringLiteral("user:") + Identity::userHash(masterSeed(tag));
}

class MemoryStorage : public ICollabStorage {
public:
	QHash<QString, ServiceDescriptor> services;
	QHash<QString, AccessPolicy> policies;
	QHash<QString, QHash<QString, ServiceRole>> roles;
	QHash<QString, QString> aliases;
	QHash<QString, int> participantColors;
	QHash<QString, PeerAccessRecord> peerAccess;
	QVector<AuditEntry> auditLog;
	QHash<QString, InviteRecord> invites;
	QVector<InviteUse> usesLog;

	bool loadServices(QVector<ServiceDescriptor>* out, QString*) const override {
		if (out) {
			out->clear();
			for (const auto& descriptor : services) {
				out->append(descriptor);
			}
		}
		return true;
	}
	bool saveService(const ServiceDescriptor& descriptor, QString*) override {
		services.insert(descriptor.id, descriptor);
		return true;
	}
	bool removeService(const QString& id, QString*) override {
		services.remove(id);
		return true;
	}
	bool loadAccessPolicy(const QString& serviceId, AccessPolicy* policy,
		QString*) const override {
		if (policy) {
			*policy = policies.value(serviceId);
		}
		return true;
	}
	bool saveAccessPolicy(const QString& serviceId, const AccessPolicy& policy,
		QString*) override {
		policies.insert(serviceId, policy);
		return true;
	}
	bool loadAliases(QHash<QString, QString>* out, QString*) const override {
		if (out) {
			*out = aliases;
		}
		return true;
	}
	bool loadAliasRecords(QVector<LocalAliasRecord>* out, QString*) const override {
		if (!out) {
			return false;
		}
		out->clear();
		for (auto it = aliases.constBegin(); it != aliases.constEnd(); ++it) {
			out->append(LocalAliasRecord{ it.key(), it.value(), 0 });
		}
		return true;
	}
	bool saveAlias(const QString& subject, const QString& alias, QString*) override {
		aliases.insert(subject, alias);
		return true;
	}
	bool removeAlias(const QString& subject, QString*) override {
		aliases.remove(subject);
		return true;
	}
	bool loadParticipantColors(QHash<QString, int>* out, QString*) const override {
		if (out) {
			*out = participantColors;
		}
		return true;
	}
	bool saveParticipantColor(const QString& subject, int color, QString*) override {
		participantColors.insert(subject, color);
		return true;
	}
	bool loadPeerAccess(QHash<QString, PeerAccessRecord>* out, QString*) const override {
		if (out) {
			*out = peerAccess;
		}
		return true;
	}
	bool savePeerAccess(const PeerAccessRecord& record, QString*) override {
		peerAccess.insert(record.subject, record);
		return true;
	}
	bool removePeerAccess(const QString& subject, QString*) override {
		peerAccess.remove(subject);
		return true;
	}
	bool loadRoles(const QString& serviceId,
		QHash<QString, ServiceRole>* out, QString*) const override {
		if (out) {
			*out = roles.value(serviceId);
		}
		return true;
	}
	bool saveRole(const QString& serviceId, const QString& subject,
		ServiceRole role, QString*) override {
		roles[serviceId].insert(subject, role);
		return true;
	}
	bool removeRole(const QString& serviceId, const QString& subject,
		QString*) override {
		roles[serviceId].remove(subject);
		return true;
	}
	bool appendAudit(const AuditEntry& entry, QString*) override {
		auditLog.append(entry);
		return true;
	}
	bool loadAudit(const QString& serviceId, int limit,
		QVector<AuditEntry>* out, QString*) const override {
		if (!out) {
			return false;
		}
		out->clear();
		for (const auto& entry : auditLog) {
			if (entry.serviceId == serviceId) {
				out->prepend(entry);
			}
		}
		if (out->size() > limit) {
			out->resize(qMax(0, limit));
		}
		return true;
	}
	bool saveInvite(const InviteRecord& invite, QString*) override {
		invites.insert(invite.jti, invite);
		return true;
	}
	bool loadInvites(const QString& serviceId, QVector<InviteRecord>* out,
		QString*) const override {
		if (!out) {
			return false;
		}
		out->clear();
		for (const auto& invite : invites) {
			if (serviceId.isEmpty() || invite.serviceId == serviceId) {
				out->append(invite);
			}
		}
		return true;
	}
	bool revokeInvite(const QString& jti, QString*) override {
		if (auto it = invites.find(jti); it != invites.end()) {
			it.value().revoked = true;
		}
		return true;
	}
	bool consumeInvite(const QString& jti, const QString& subject, qint64 nowMs,
		QString*) override {
		auto it = invites.find(jti);
		if (it == invites.end() || it.value().revoked
			|| nowMs > it.value().expiresAtMs
			|| it.value().uses >= it.value().maxUses) {
			return false;
		}
		it.value().uses++;
		usesLog.append(InviteUse{ it->jti, subject, nowMs });
		return true;
	}
	bool loadInviteUses(const QString& serviceId, QVector<InviteUse>* out,
		QString*) const override {
		if (!out) {
			return false;
		}
		out->clear();
		for (const auto& use : usesLog) {
			const auto invite = invites.constFind(use.jti);
			if (invite != invites.constEnd()
				&& (serviceId.isEmpty() || invite->serviceId == serviceId)) {
				out->append(use);
			}
		}
		return true;
	}
};

ServiceDescriptor chatDescriptor(const QString& id, const QString& title,
	const QString& ownerSubject) {
	ServiceDescriptor desc;
	desc.id = id;
	desc.name = title;
	desc.kind = QStringLiteral("document-room");
	desc.enabled = true;
	desc.owner = ownerSubject;
	desc.authority.owner = ownerSubject;
	desc.trustMode = ServiceTrustMode::Open;
	desc.maxParticipants = 64;
	desc.document.id = id + QStringLiteral("-chat");
	desc.document.documentClass = QStringLiteral("Content.Collab.CollabChatDocument");
	desc.document.title = title;
	desc.document.storageKind = QStringLiteral("buffer");
	desc.document.storageRef = QStringLiteral("room:") + id;
	return desc;
}

struct DesktopFixture {
	std::unique_ptr<TestController> controller;
	std::unique_ptr<CollabNetworkService> network;
	std::unique_ptr<CollabHostService> host;
	MemoryStorage* storage = nullptr;
	std::unique_ptr<CollabRoomHostService> roomHost;
	std::unique_ptr<QTemporaryDir> roomDir;

	~DesktopFixture() {
		if (roomHost) {
			roomHost->stop();
		}
		roomHost.reset();
		host.reset();
		if (network) {
			network->setEnabled(false, nullptr);
		}
		network.reset();
		controller.reset();
	}
};

std::unique_ptr<DesktopFixture> makeDesktop(LoopbackNetwork& bus, quint32 tag,
	const QString& name, bool withRoomServer) {
	auto node = std::make_unique<DesktopFixture>();
	node->controller = std::make_unique<TestController>();
	node->controller->globalContext()->setVariable(QStringLiteral("collab.listenPort"), 0);
	node->controller->globalContext()->setVariable(QStringLiteral("collab.discovery"), false);

	const auto keys = Identity::fromMasterSeed(masterSeed(tag));
	if (!keys) {
		return nullptr;
	}
	const IdentityKeys identityKeys = *keys;
	auto configFactory = [identityKeys, name](TransportConfig& config, QString*) {
		config = TransportConfig{};
		config.appId = QByteArrayLiteral("redcomplex.tools");
		config.displayName = name;
		config.appVersion = QStringLiteral("bridge-test");
		config.lanDiscovery = false;
		config.discoveryAnnounce = false;
		config.maxPeers = 32;
		config.features = CollabDefaults::defaultCollabFeatures();
		config.channels = CollabDefaults::defaultChannelSpecs();
		config.identity = Identity::createCard(identityKeys, name);
		config.signTranscript = [identityKeys](const QByteArray& transcript) {
			return Identity::sign(identityKeys, transcript);
		};
		return true;
	};
	node->network = std::make_unique<CollabNetworkService>(
		node->controller->globalContext(),
		[&bus]() -> std::unique_ptr<IPeerTransport> {
			return std::make_unique<LoopbackTransport>(&bus);
		}, configFactory, std::make_shared<IdentityCollabCrypto>(identityKeys));

	auto storage = std::make_unique<MemoryStorage>();
	node->storage = storage.get();
	node->host = std::make_unique<CollabHostService>(node->network.get(), nullptr,
		std::move(storage));

	if (withRoomServer) {
		node->roomDir = std::make_unique<QTemporaryDir>();
		node->roomHost = std::make_unique<CollabRoomHostService>(nullptr,
			node->host.get(), nullptr);
	}
	return node;
}

bool startRoomServer(DesktopFixture& node, const QString& password, QString* error) {
	CollabRoomHostConfig cfg;
	cfg.dataDir = node.roomDir->path();
	cfg.bindAddress = QStringLiteral("127.0.0.1");
	cfg.port = 0;
	cfg.insecurePlainTcp = false;
	cfg.roomPassword = password;
	cfg.lobbyApprovalRequired = true;
	return node.roomHost->start(cfg, error);
}

bool connectLoopback(DesktopFixture& from, DesktopFixture& to, QString* error) {
	return from.network->connectTo(QHostAddress::LocalHost, to.network->localPort(),
		QString(), error);
}

bool hasRemoteLobbyService(const CollabHostService* host, const QString& serviceId) {
	for (const LobbyService& entry : host->lobby()) {
		if (!entry.local && entry.descriptor.id == serviceId) {
			return true;
		}
	}
	return false;
}

int countInHostHistory(CollabHostService* host, const QString& serviceId,
	const QString& text) {
	const QVector<ChatMessage> history = host->chatHistory(serviceId, 50000);
	int count = 0;
	for (const ChatMessage& m : history) {
		if (m.text == text && !m.deleted) {
			++count;
		}
	}
	return count;
}

QVector<ChatMessage> phoneStoreHistory(ChatClientSession& session,
	const QString& serviceId) {
	QVector<ChatMessage> out;
	if (session.store()) {
		session.store()->loadHistory(serviceId, 0, &out, nullptr);
	}
	return out;
}

int countInStore(ChatClientSession& session, const QString& serviceId,
	const QString& text) {
	const QVector<ChatMessage> history = phoneStoreHistory(session, serviceId);
	int count = 0;
	for (const ChatMessage& m : history) {
		if (m.text == text && !m.deleted) {
			++count;
		}
	}
	return count;
}

bool allTextsExactlyOnce(const std::function<int(const QString&)>& counter,
	const QStringList& texts) {
	for (const QString& text : texts) {
		if (counter(text) != 1) {
			return false;
		}
	}
	return true;
}

QString authorInStore(ChatClientSession& session, const QString& serviceId,
	const QString& text) {
	const QVector<ChatMessage> history = phoneStoreHistory(session, serviceId);
	for (const ChatMessage& m : history) {
		if (m.text == text) {
			return m.author;
		}
	}
	return {};
}

QString guestPeerHexForSubject(CollabRoomHostService* roomHost,
	const QString& subject) {
	for (const CollabRoomLobbyGuest& guest : roomHost->pendingLobbyGuests()) {
		if (guest.subject == subject) {
			return guest.peerIdHex;
		}
	}
	return {};
}

ChatClientIdentity makePhoneIdentity(quint32 tag, const QString& name) {
	ChatClientIdentity identity;
	identity.keys = Identity::fromMasterSeed(masterSeed(tag)).value();
	identity.displayName = name;
	identity.storeKeyHex = QCryptographicHash::hash(
		masterSeed(tag) + QByteArrayLiteral(":chat-store-key"),
		QCryptographicHash::Sha256).toHex();
	return identity;
}

void configurePhone(ChatClientSession& session, const DesktopFixture& server,
	const QString& password, const QString& storeDir,
	const ChatClientIdentity& identity) {
	ChatClientConfig cfg;
	cfg.serverHost = QStringLiteral("127.0.0.1");
	cfg.serverPort = server.roomHost->localPort();
	cfg.roomPassword = password;
	cfg.storeDir = storeDir;
	cfg.pageLimit = 200;
	cfg.tlsOptions.mode = TcpTlsMode::TlsRequired;
	cfg.tlsOptions.pinnedServerCertSha256 =
		server.roomHost->certificatePinSha256Hex().toLatin1();
	cfg.expectedServerPeerIdHex = QString::fromLatin1(
		server.roomHost->localPeerIdHex());
	cfg.reconnectJitterRatio = 0.0;
	cfg.reconnectBaseDelayMs = 500;
	cfg.reconnectMaxDelayMs = 1500;
	session.configure(cfg);
	session.setIdentity(identity);
}

bool isRoomReadyOnline(const ChatClientSession& session, const QString& serviceId) {
	return session.state() == ChatSessionState::Online
		&& session.activeServiceId() == serviceId;
}

bool catalogHasRoom(const ChatClientSession& session, const QString& serviceId) {
	for (const ChatRoomInfo& room : session.availableRooms()) {
		if (room.serviceId == serviceId) {
			return true;
		}
	}
	return false;
}

QString tcpGuestRoomId() {
	return QStringLiteral("guest-lobby");
}

AccessRule accessBoolRule(const QString& subject, const QString& key, bool allow) {
	AccessRule rule;
	rule.subject = subject;
	rule.scope = QStringLiteral("service");
	rule.key = key;
	rule.value = allow ? QStringLiteral("allow") : QStringLiteral("deny");
	return rule;
}

} // namespace

class TestCollabBridge : public QObject {
	Q_OBJECT

private slots:
	void initTestCase() {
		QStandardPaths::setTestModeEnabled(true);
	}

	void singleDesktopPhoneDesktopAndGnsLaptopShareRoom() {
		LoopbackNetwork bus;
		auto a = makeDesktop(bus, 11, QStringLiteral("LaptopA"), true);
		auto b = makeDesktop(bus, 12, QStringLiteral("LaptopB"), false);
		QVERIFY(a && b && a->roomHost);

		QString error;
		const QString serviceId = QStringLiteral("family-chat");
		QVERIFY2(a->host->createService(chatDescriptor(serviceId,
			QStringLiteral("Семейный чат"), QStringLiteral("user:owner-a")),
			&error), qPrintable(error));
		QVERIFY2(a->host->sendChat(serviceId, QStringLiteral("before-tcp-start"), &error),
			qPrintable(error));

		QVERIFY2(a->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(b->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(connectLoopback(*b, *a, &error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(b->network->peers().size(), 1, 5000);
		QTRY_COMPARE_WITH_TIMEOUT(a->network->peers().size(), 1, 5000);
		QTRY_VERIFY_WITH_TIMEOUT(hasRemoteLobbyService(b->host.get(), serviceId), 5000);

		QVERIFY2(startRoomServer(*a, QStringLiteral("lan-net-key"), &error),
			qPrintable(error));

		QTemporaryDir storeDir1;
		QVERIFY(storeDir1.isValid());
		const ChatClientIdentity id1 = makePhoneIdentity(101, QStringLiteral("PhoneOne"));
		ChatClientSession phone1;
		configurePhone(phone1, *a, QStringLiteral("lan-net-key"),
			storeDir1.path(), id1);
		QVERIFY2(phone1.connectToServer(&error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phone1.activeServiceId(), tcpGuestRoomId(), 15000);
		QTRY_COMPARE_WITH_TIMEOUT(phone1.state(), ChatSessionState::Online, 15000);
		QVERIFY(!phone1.isLobbyApproved());
		QCOMPARE(phone1.availableRooms().size(), 1);

		QSignalSpy failedSpy(&phone1, &ChatClientSession::roomOpenFailed);
		phone1.openRoom(serviceId);
		QTRY_VERIFY_WITH_TIMEOUT(failedSpy.count() > 0, 10000);
		QTRY_VERIFY_WITH_TIMEOUT(phone1.activeServiceId() != serviceId, 15000);
		QTRY_COMPARE_WITH_TIMEOUT(phone1.state(), ChatSessionState::Online, 15000);

		const QString phoneSubject = subjectOfPhone(101);
		const QString guestHex = guestPeerHexForSubject(a->roomHost.get(), phoneSubject);
		QVERIFY(!guestHex.isEmpty());
		QVERIFY2(a->roomHost->approveLobbyGuest(guestHex, QString(), &error),
			qPrintable(error));
		QVERIFY(a->roomHost->isLobbyApprovedSubject(phoneSubject));
		QTRY_COMPARE_WITH_TIMEOUT(phone1.isLobbyApproved(), true, 10000);

		QVERIFY(phone1.openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(phone1, serviceId), 20000);
		QVERIFY(phone1.canSendInActiveRoom());
		QTRY_COMPARE_WITH_TIMEOUT(countInStore(phone1, serviceId,
			QStringLiteral("before-tcp-start")), 1, 15000);

		QVERIFY2(phone1.sendText(QStringLiteral("from-phone-1"), &error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phone1.pendingOutboxCount(), 0, 10000);
		QTRY_COMPARE_WITH_TIMEOUT(countInHostHistory(a->host.get(), serviceId,
			QStringLiteral("from-phone-1")), 1, 15000);
		QCOMPARE(authorInStore(phone1, serviceId, QStringLiteral("from-phone-1")),
			phoneSubject);

		QVERIFY2(a->host->sendChat(serviceId, QStringLiteral("from-desktop-a"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(countInStore(phone1, serviceId,
			QStringLiteral("from-desktop-a")), 1, 15000);

		QVERIFY2(b->host->joinService(a->network->localPeerId(), serviceId, QString(),
			&error), qPrintable(error));
		QVERIFY2(a->host->sendChat(serviceId, QStringLiteral("from-desktop-after-b"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(countInHostHistory(b->host.get(), serviceId,
			QStringLiteral("from-desktop-after-b")), 1, 15000);

		QVERIFY2(b->host->sendChat(serviceId, QStringLiteral("from-laptop-b"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(countInStore(phone1, serviceId,
			QStringLiteral("from-laptop-b")), 1, 20000);
		QCOMPARE(countInHostHistory(a->host.get(), serviceId,
			QStringLiteral("from-laptop-b")), 1);

		QVERIFY2(phone1.sendText(QStringLiteral("from-phone-2"), &error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phone1.pendingOutboxCount(), 0, 10000);
		QTRY_COMPARE_WITH_TIMEOUT(countInHostHistory(b->host.get(), serviceId,
			QStringLiteral("from-phone-2")), 1, 20000);
		QCOMPARE(countInStore(phone1, serviceId, QStringLiteral("from-phone-1")), 1);
		QCOMPARE(countInStore(phone1, serviceId, QStringLiteral("from-laptop-b")), 1);
	}

	// Сценарий пользователя: два ноутбука (оба включили GNS и TCP/TLS), телефоны
	// в домашнем Wi-Fi каждого ноутбука и оба desktop-чата — в одном пространстве.
	void twoLaptopsPhonesOnBothWifisAndDesktopsShareSpace() {
		LoopbackNetwork bus;
		auto a = makeDesktop(bus, 21, QStringLiteral("HomeLaptop"), true);
		auto b = makeDesktop(bus, 22, QStringLiteral("RelativeLaptop"), true);
		QVERIFY(a && b);

		QString error;
		const QString serviceId = QStringLiteral("common-family-room");
		QVERIFY2(a->host->createService(chatDescriptor(serviceId,
			QStringLiteral("Общий семейный"), QStringLiteral("user:owner-a")),
			&error), qPrintable(error));

		QVERIFY2(a->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(b->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(connectLoopback(*b, *a, &error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(a->network->peers().size(), 1, 5000);
		QTRY_COMPARE_WITH_TIMEOUT(b->network->peers().size(), 1, 5000);
		QTRY_VERIFY_WITH_TIMEOUT(hasRemoteLobbyService(b->host.get(), serviceId), 10000);

		QVERIFY2(startRoomServer(*a, QStringLiteral("wifi-key-A"), &error),
			qPrintable(error));
		QVERIFY2(startRoomServer(*b, QStringLiteral("wifi-key-B"), &error),
			qPrintable(error));
		QVERIFY(a->roomHost->localPeerIdHex() != b->roomHost->localPeerIdHex());

		QTemporaryDir dirA, dirB;
		QVERIFY(dirA.isValid() && dirB.isValid());
		const ChatClientIdentity idA = makePhoneIdentity(201, QStringLiteral("KidPhoneA"));
		const ChatClientIdentity idB = makePhoneIdentity(202, QStringLiteral("CousinPhoneB"));
		ChatClientSession phoneA, phoneB;
		configurePhone(phoneA, *a, QStringLiteral("wifi-key-A"), dirA.path(), idA);
		configurePhone(phoneB, *b, QStringLiteral("wifi-key-B"), dirB.path(), idB);

		QVERIFY2(phoneA.connectToServer(&error), qPrintable(error));
		QVERIFY2(phoneB.connectToServer(&error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phoneA.state(), ChatSessionState::Online, 15000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneB.state(), ChatSessionState::Online, 15000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneA.activeServiceId(), tcpGuestRoomId(), 15000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneB.activeServiceId(), tcpGuestRoomId(), 15000);
		QVERIFY(!phoneA.isLobbyApproved() && !phoneB.isLobbyApproved());

		// Телефон A одобрен через UI TCP-комнаты A, телефон B — через peerAccess
		// узла B (одобрение лобби общее для GNS и TCP на одном desktop).
		const QString guestAHex = guestPeerHexForSubject(a->roomHost.get(),
			subjectOfPhone(201));
		QVERIFY(!guestAHex.isEmpty());
		QVERIFY2(a->roomHost->approveLobbyGuest(guestAHex, QString(), &error),
			qPrintable(error));
		QVERIFY2(b->host->setPeerAccessDecision(subjectOfPhone(202),
			QStringLiteral("approved"), &error), qPrintable(error));
		QVERIFY(b->roomHost->isLobbyApprovedSubject(subjectOfPhone(202)));
		QTRY_COMPARE_WITH_TIMEOUT(phoneA.isLobbyApproved(), true, 10000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneB.isLobbyApproved(), true, 10000);

		QVERIFY(phoneA.openRoom(serviceId));
		QVERIFY(phoneB.openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(phoneA, serviceId), 20000);
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(phoneB, serviceId), 25000);

		// Телефон в сети B отправляет в чат, который ведёт ноутбук A, через мост B.
		QVERIFY2(phoneB.sendText(QStringLiteral("m1-from-phone-wifi-B"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phoneB.pendingOutboxCount(), 0, 15000);
		QTRY_COMPARE_WITH_TIMEOUT(countInHostHistory(a->host.get(), serviceId,
			QStringLiteral("m1-from-phone-wifi-B")), 1, 20000);

		QVERIFY2(phoneA.sendText(QStringLiteral("m2-from-phone-wifi-A"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(phoneA.pendingOutboxCount(), 0, 15000);

		QVERIFY2(a->host->sendChat(serviceId, QStringLiteral("m3-from-desktop-A"), &error),
			qPrintable(error));
		// Bridge моста B уже подключил B к сервису A — пользователь B пишет из
		// своего обычного desktop-чата без телефона.
		QTRY_VERIFY_WITH_TIMEOUT(b->host->isServiceJoined(serviceId), 10000);
		QVERIFY2(b->host->sendChat(serviceId, QStringLiteral("m4-from-desktop-B"), &error),
			qPrintable(error));

		const QStringList allTexts = {
			QStringLiteral("m1-from-phone-wifi-B"),
			QStringLiteral("m2-from-phone-wifi-A"),
			QStringLiteral("m3-from-desktop-A"),
			QStringLiteral("m4-from-desktop-B"),
		};
		QTRY_VERIFY_WITH_TIMEOUT(allTextsExactlyOnce(
			[&](const QString& t) { return countInStore(phoneA, serviceId, t); },
			allTexts), 20000);
		QTRY_VERIFY_WITH_TIMEOUT(allTextsExactlyOnce(
			[&](const QString& t) { return countInStore(phoneB, serviceId, t); },
			allTexts), 20000);
		QTRY_VERIFY_WITH_TIMEOUT(allTextsExactlyOnce(
			[&](const QString& t) {
				return countInHostHistory(a->host.get(), serviceId, t);
			}, allTexts), 20000);
		QTRY_VERIFY_WITH_TIMEOUT(allTextsExactlyOnce(
			[&](const QString& t) {
				return countInHostHistory(b->host.get(), serviceId, t);
			}, allTexts), 20000);

		// Автор телефона B везде его личный субъект, а не узел-посредник B.
		QCOMPARE(authorInStore(phoneA, serviceId,
			QStringLiteral("m1-from-phone-wifi-B")), subjectOfPhone(202));
		QCOMPARE(authorInStore(phoneB, serviceId,
			QStringLiteral("m1-from-phone-wifi-B")), subjectOfPhone(202));
	}

	// Права чужого сервиса проверяются по AccessPolicy его владельца для субъекта
	// каждого телефона: нет права чтения — не войти, только чтение — не отправить.
	void ownerAccessPolicyAppliesToBridgedPhonesPerUser() {
		LoopbackNetwork bus;
		auto a = makeDesktop(bus, 31, QStringLiteral("OwnerNode"), true);
		auto b = makeDesktop(bus, 32, QStringLiteral("BridgeNode"), true);
		QVERIFY(a && b);

		QString error;
		const QString serviceId = QStringLiteral("restricted-family-chat");
		QVERIFY2(a->host->createService(chatDescriptor(serviceId,
			QStringLiteral("Закрытый семейный"), QStringLiteral("user:owner-a")),
			&error), qPrintable(error));

		const QString subjAllowed = subjectOfPhone(301);
		const QString subjReadOnly = subjectOfPhone(302);
		for (const QString& key : { QStringLiteral("chat.read"), QStringLiteral("chat.send") }) {
			QVERIFY2(a->host->setAccessRule(serviceId,
				accessBoolRule(QStringLiteral("all"), key, false), &error), qPrintable(error));
		}
		QVERIFY2(a->host->setAccessRule(serviceId,
			accessBoolRule(subjAllowed, QStringLiteral("chat.read"), true), &error), qPrintable(error));
		QVERIFY2(a->host->setAccessRule(serviceId,
			accessBoolRule(subjAllowed, QStringLiteral("chat.send"), true), &error), qPrintable(error));
		QVERIFY2(a->host->setAccessRule(serviceId,
			accessBoolRule(subjReadOnly, QStringLiteral("chat.read"), true), &error), qPrintable(error));

		QVERIFY2(a->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(b->network->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(connectLoopback(*b, *a, &error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(a->network->peers().size(), 1, 5000);
		QTRY_COMPARE_WITH_TIMEOUT(b->network->peers().size(), 1, 5000);
		QTRY_VERIFY_WITH_TIMEOUT(hasRemoteLobbyService(b->host.get(), serviceId), 10000);

		QVERIFY2(startRoomServer(*a, QStringLiteral("acl-key-a"), &error), qPrintable(error));
		QVERIFY2(startRoomServer(*b, QStringLiteral("acl-key-b"), &error), qPrintable(error));

		QTemporaryDir dir1, dir2, dir3;
		QVERIFY(dir1.isValid() && dir2.isValid() && dir3.isValid());
		ChatClientSession phoneAllowed, phoneReadOnly, phoneDenied;
		configurePhone(phoneAllowed, *b, QStringLiteral("acl-key-b"), dir1.path(),
			makePhoneIdentity(301, QStringLiteral("AllowedKid")));
		configurePhone(phoneReadOnly, *b, QStringLiteral("acl-key-b"), dir2.path(),
			makePhoneIdentity(302, QStringLiteral("ReadOnlyKid")));
		configurePhone(phoneDenied, *b, QStringLiteral("acl-key-b"), dir3.path(),
			makePhoneIdentity(303, QStringLiteral("NoAccessKid")));

		QVERIFY2(phoneAllowed.connectToServer(&error), qPrintable(error));
		QVERIFY2(phoneReadOnly.connectToServer(&error), qPrintable(error));
		QVERIFY2(phoneDenied.connectToServer(&error), qPrintable(error));

		// Все три телефона одобрены в лобби посредника B, но права владельца A свои.
		for (quint32 tag : { 301, 302, 303 }) {
			QTRY_VERIFY_WITH_TIMEOUT(b->roomHost->isLobbyApprovedSubject(subjectOfPhone(tag))
				|| !guestPeerHexForSubject(b->roomHost.get(), subjectOfPhone(tag)).isEmpty(), 10000);
			if (!b->roomHost->isLobbyApprovedSubject(subjectOfPhone(tag))) {
				const QString hex = guestPeerHexForSubject(b->roomHost.get(), subjectOfPhone(tag));
				QVERIFY2(b->roomHost->approveLobbyGuest(hex, QString(), &error), qPrintable(error));
			}
		}
		QTRY_COMPARE_WITH_TIMEOUT(phoneAllowed.isLobbyApproved(), true, 10000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneReadOnly.isLobbyApproved(), true, 10000);
		QTRY_COMPARE_WITH_TIMEOUT(phoneDenied.isLobbyApproved(), true, 10000);
		QTRY_VERIFY_WITH_TIMEOUT(phoneAllowed.availableRooms().size() >= 1, 10000);

		phoneAllowed.requestCatalogRefresh();
		phoneReadOnly.requestCatalogRefresh();
		QTRY_VERIFY_WITH_TIMEOUT(catalogHasRoom(phoneAllowed, serviceId), 10000);

		QVERIFY(phoneAllowed.openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(phoneAllowed, serviceId), 25000);
		QVERIFY(phoneAllowed.canSendInActiveRoom());
		QVERIFY2(phoneAllowed.sendText(QStringLiteral("acl-write-allowed"), &error),
			qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(countInHostHistory(a->host.get(), serviceId,
			QStringLiteral("acl-write-allowed")), 1, 20000);

		QVERIFY(phoneReadOnly.openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(phoneReadOnly, serviceId), 25000);
		QVERIFY(!phoneReadOnly.canSendInActiveRoom());
		QVERIFY(!phoneReadOnly.sendText(QStringLiteral("must-not-be-sent"), &error));

		QSignalSpy deniedSpy(&phoneDenied, &ChatClientSession::roomOpenFailed);
		phoneDenied.openRoom(serviceId);
		QTRY_VERIFY_WITH_TIMEOUT(deniedSpy.count() > 0, 20000);
		QTRY_VERIFY_WITH_TIMEOUT(phoneDenied.activeServiceId() != serviceId, 10000);
		QCOMPARE(countInHostHistory(a->host.get(), serviceId,
			QStringLiteral("must-not-be-sent")), 0);
	}

	// Более 1000 сообщений, пока клиент офлайн, догружаются из общего store
	// многостранично без потерь; перезапуск TCP-сервера не создаёт дублей.
	void offlineCatchUpOver1000AndTcpRestartWithoutDuplicates() {
		LoopbackNetwork bus;
		auto a = makeDesktop(bus, 41, QStringLiteral("PersistentHost"), true);
		QVERIFY(a && a->roomHost);

		QString error;
		const QString serviceId = QStringLiteral("long-history-chat");
		QVERIFY2(a->host->createService(chatDescriptor(serviceId,
			QStringLiteral("Долгий чат"), QStringLiteral("user:owner-a")), &error),
			qPrintable(error));
		QVERIFY2(startRoomServer(*a, QStringLiteral("persist-key"), &error),
			qPrintable(error));

		QTemporaryDir storeDir;
		QVERIFY(storeDir.isValid());
		const ChatClientIdentity identity = makePhoneIdentity(401, QStringLiteral("OfflinePhone"));

		{
			auto first = std::make_unique<ChatClientSession>();
			configurePhone(*first, *a, QStringLiteral("persist-key"), storeDir.path(), identity);
			QVERIFY2(first->connectToServer(&error), qPrintable(error));
			QTRY_COMPARE_WITH_TIMEOUT(first->state(), ChatSessionState::Online, 15000);
			// Первый вход — ещё гость, одобряем.
			if (!first->isLobbyApproved()) {
				QTRY_VERIFY_WITH_TIMEOUT(!guestPeerHexForSubject(a->roomHost.get(),
					subjectOfPhone(401)).isEmpty(), 10000);
				const QString hex = guestPeerHexForSubject(a->roomHost.get(),
					subjectOfPhone(401));
				QVERIFY2(a->roomHost->approveLobbyGuest(hex, QString(), &error), qPrintable(error));
			}
			QTRY_COMPARE_WITH_TIMEOUT(first->isLobbyApproved(), true, 10000);
			QVERIFY(first->openRoom(serviceId));
			QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(*first, serviceId), 20000);
			QVERIFY2(first->sendText(QStringLiteral("seed-online"), &error), qPrintable(error));
			QTRY_COMPARE_WITH_TIMEOUT(first->pendingOutboxCount(), 0, 10000);
			first->closeRoomToList();
		}

		// Клиент закрыт. Пока он офлайн, desktop-чат записывает 1200 сообщений.
		QCOMPARE(countInHostHistory(a->host.get(), serviceId, QStringLiteral("seed-online")), 1);
		for (int i = 0; i < 1200; ++i) {
			const QString text = QStringLiteral("bulk-%1").arg(i);
			if (!a->host->sendChat(serviceId, text, &error)) {
				QFAIL(qPrintable(error));
			}
		}
		QCOMPARE(countInHostHistory(a->host.get(), serviceId, QStringLiteral("bulk-0")), 1);
		QCOMPARE(countInHostHistory(a->host.get(), serviceId, QStringLiteral("bulk-1199")), 1);

		// Перезапуск процесса клиента: тот же ключ store, та же identity и dataDir
		// курсора — телефон догружает >1000 новых сообщений страницами из room.db.
		auto second = std::make_unique<ChatClientSession>();
		configurePhone(*second, *a, QStringLiteral("persist-key"), storeDir.path(), identity);
		QVERIFY2(second->connectToServer(&error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(second->state(), ChatSessionState::Online, 15000);
		QTRY_COMPARE_WITH_TIMEOUT(second->isLobbyApproved(), true, 10000);
		QVERIFY(second->openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(*second, serviceId), 30000);

		auto bulkStats = [&]() -> QPair<int, int> {
			const QVector<ChatMessage> all = phoneStoreHistory(*second, serviceId);
			QSet<QString> uniqueBulk;
			int totalBulk = 0;
			for (const ChatMessage& m : all) {
				if (m.text.startsWith(QStringLiteral("bulk-"))) {
					totalBulk++;
					uniqueBulk.insert(m.text);
				}
			}
			return { totalBulk, uniqueBulk.size() };
		};
		QTRY_COMPARE_WITH_TIMEOUT(bulkStats().first, 1200, 30000);
		QCOMPARE(bulkStats().second, 1200);
		QCOMPARE(countInStore(*second, serviceId, QStringLiteral("seed-online")), 1);

		// Перезапуск самого TCP-сервера комнат с сохранённой room.db: мост
		// переподключается заново, обратная заливка идемпотентна (0 дублей).
		const QByteArray oldServerPeer = a->roomHost->localPeerIdHex();
		a->roomHost->stop();
		QVERIFY(!a->roomHost->isRunning());
		QVERIFY2(startRoomServer(*a, QStringLiteral("persist-key"), &error), qPrintable(error));
		QCOMPARE(a->roomHost->localPeerIdHex(), oldServerPeer);

		ChatClientConfig updated = second->config();
		updated.serverPort = a->roomHost->localPort();
		second->configure(updated);
		QVERIFY2(second->reconnect(&error), qPrintable(error));
		QTRY_COMPARE_WITH_TIMEOUT(second->state(), ChatSessionState::Online, 20000);
		QTRY_COMPARE_WITH_TIMEOUT(second->isLobbyApproved(), true, 10000);
		second->closeRoomToList();
		QVERIFY(second->openRoom(serviceId));
		QTRY_VERIFY_WITH_TIMEOUT(isRoomReadyOnline(*second, serviceId), 30000);
		QCOMPARE(bulkStats().first, 1200);
		QCOMPARE(bulkStats().second, 1200);

		for (int i = 1; i <= 3; ++i) {
			QVERIFY2(a->host->sendChat(serviceId,
				QStringLiteral("after-restart-%1").arg(i), &error), qPrintable(error));
		}
		QTRY_COMPARE_WITH_TIMEOUT(countInStore(*second, serviceId,
			QStringLiteral("after-restart-1")), 1, 20000);
		QTRY_COMPARE_WITH_TIMEOUT(countInStore(*second, serviceId,
			QStringLiteral("after-restart-3")), 1, 20000);
		QCOMPARE(bulkStats().first, 1200);
	}
};

QTEST_MAIN(TestCollabBridge)

#include "test_collab_bridge.moc"
