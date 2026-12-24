#include <QtTest/QtTest>

#include "Content/CollabModule/chat/chat_theme.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_e2e.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Content/CollabModule/services/chat_journal.h"
#include "Content/CollabModule/services/board_crdt_state.h"
#include "Content/CollabModule/storage/collab_replica_storage.h"
#include "Content/CollabModule/storage/i_collab_storage.h"
#include "Content/CollabModule/storage/collab_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Collab/access/document_rights.h"
#include "Libs/Collab/authority/authority_election.h"
#include "Libs/Collab/authority/authority_messages.h"
#include "Libs/Collab/authority/authority_state.h"
#include "Libs/Collab/board/board_replica.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/invite/invite_token.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Collab/locks/lock_messages.h"
#include "Libs/Collab/locks/lock_registry.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Identity/identity.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Resources/resources.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>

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

QByteArray makeSeed(quint8 start) {
	QByteArray seed(64, '\0');
	for (int index = 0; index < seed.size(); index++) {
		seed[index] = static_cast<char>((start + index) & 0xff);
	}
	return seed;
}

class MemoryStorage : public ICollabStorage {
public:
	QHash<QString, ServiceDescriptor> services;
	QHash<QString, AccessPolicy> policies;
	QHash<QString, QHash<QString, ServiceRole>> roles;
	QVector<AuditEntry> auditLog;
	QHash<QString, InviteRecord> invites;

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
	QHash<QString, QString> aliases;
	QHash<QString, PeerAccessRecord> peerAccess;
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
			out->append({ it.key(), it.value(), 0 });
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
	QHash<QString, int> participantColors;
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
		if (auto it = roles.find(serviceId); it != roles.end()) {
			it.value().remove(subject);
		}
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
			out->resize(limit);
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
			if (invite.serviceId == serviceId) {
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
	bool consumeInvite(const QString& jti, qint64 nowMs, QString*) override {
		auto it = invites.find(jti);
		if (it == invites.end() || it.value().revoked
			|| nowMs > it.value().expiresAtMs
			|| it.value().uses >= it.value().maxUses) {
			return false;
		}
		it.value().uses++;
		return true;
	}
};

ServiceDescriptor makeServiceDescriptor(const QString& id, const QString& owner,
	bool enabled = true) {
	ServiceDescriptor descriptor;
	descriptor.id = id;
	descriptor.name = QStringLiteral("Доска проекта");
	descriptor.kind = QStringLiteral("document-room");
	descriptor.enabled = enabled;
	descriptor.owner = owner;
	descriptor.portMode = ServicePortMode::Inherit;
	descriptor.visibility = ServiceVisibility::Listed;
	descriptor.trustMode = ServiceTrustMode::Open;

	ServiceDocument document;
	document.id = QStringLiteral("board-1");
	document.documentClass = QStringLiteral("collab-whiteboard");
	document.title = QStringLiteral("Доска");
	document.storageKind = QStringLiteral("file");
	document.storageRef = QStringLiteral("boards/project.db");
	descriptor.document = document;
	descriptor.authority.owner = owner;
	return descriptor;
}

AccessRule makeBoolRule(const QString& subject, const QString& scope,
	const QString& key, bool allow) {
	AccessRule rule;
	rule.subject = subject;
	rule.scope = scope;
	rule.key = key;
	rule.value = allow ? QStringLiteral("allow") : QStringLiteral("deny");
	return rule;
}

std::optional<CollabPresence> findPresence(const QVector<CollabPresence>& list,
	const QByteArray& peerId) {
	const QString id = QString::fromLatin1(peerId.toHex());
	for (const auto& presence : list) {
		if (presence.peerId == id) {
			return presence;
		}
	}
	return std::nullopt;
}

std::unique_ptr<CollabNetworkService> makeService(TestController& controller,
	LoopbackNetwork& network, quint8 seedStart, const QString& name,
	bool e2e = false) {
	// В loopback-тестах порт узла берём случайным, чтобы два узла не
	// занимали один и тот же номер.
	controller.globalContext()->setVariable(QStringLiteral("collab.listenPort"), 0);

	const auto keys = Identity::fromMasterSeed(makeSeed(seedStart));
	if (!keys) {
		return nullptr;
	}

	auto configFactory = [keys = *keys, name, e2e](TransportConfig& config,
		QString* error) {
		Q_UNUSED(error);
		config = TransportConfig{};
		config.appId = QByteArrayLiteral("redcomplex.tools");
		config.displayName = name;
		config.appVersion = QStringLiteral("test");
		config.features = { QStringLiteral("doc.text"), QStringLiteral("doc.whiteboard") };
		if (e2e) {
			config.features.append(QStringLiteral("collab.e2e.v1"));
		}
		config.identity = Identity::createCard(keys, name);
		config.signTranscript = [keys](const QByteArray& transcript) {
			return Identity::sign(keys, transcript);
		};
		config.channels = {
			{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
			{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
			{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
		};
		return true;
	};

	std::shared_ptr<ICollabCrypto> crypto;
	if (e2e) {
		crypto = std::make_shared<IdentityCollabCrypto>(*keys);
	}

	return std::make_unique<CollabNetworkService>(
		controller.globalContext(),
		[&network]() -> std::unique_ptr<IPeerTransport> {
			return std::make_unique<LoopbackTransport>(&network);
		},
		configFactory, std::move(crypto));
}

} // namespace

class TestCollabNetwork : public QObject {
	Q_OBJECT

private slots:
	void testNetwork_DisabledByDefault();
	void testNetwork_SavedEnabledDoesNotStart();
	void testNetwork_DiscoversAndConnects();
	void testHost_ServerGuestApproval();
	void testHost_PersistsAndManagesServices();
	void testHost_CatalogExchange();
	void testHost_ServiceDocumentReplication();
	void testHost_AccessRules();
	void testPresence_JsonRoundTrip();
	void testPresence_LatestWinsAoiAndNames();
	void testNames_AliasRecordsAndCanonical();
	void testLocks_RegistryAndMessages();
	void testLocks_HostGrantDenyStealRelease();
	void testAuthority_HeartbeatFailureFencing();
	void testAuthority_ElectionQuorumAndRetries();
	void testAuthority_HostStatusAndSuccessors();
	void testAuthority_MessagesRoundTrip();
	void testAuthorityHost_HeartbeatAndChanged();
	void testAuthorityHost_StandbyPromotion();
	void testBoardReplica_Lww();
	void testBoard_ServiceSync();
	void testBoardRights_AdministratorsAndCards();
	void testRoles_CapabilitiesAndPersistence();
	void testService_MaxParticipants();
	void testInvite_TokenSignAndVerify();
	void testInvite_RedeemOnce();
	void testInvite_NetworkRedeem();
	void testTofu_GuestRoomApprove();
	void testChat_RelayAndHistory();
	void testBoardReplica_OperationTransport();
	void testLifecycle_NetworkDestroyedBeforeService();
	void testE2E_CodecReplayAndTamper();
	void testE2E_NetworkEncryptsAndDropsPlaintext();
	void testGroup_CodecAndRotation();
	void testStorage_RoundTrip();
	void testStorage_PlaintextMigration();
	void testChatStorage_ReloadsAllMessages();
	void testBoardCrdt_AppliesOperations();
	void testBoardCrdt_ConnectionAddIsIdempotent();
	void testBoardCrdt_OrderChangesZOrder();
	void testChatTheme_CardLinesAndFill();
};

void TestCollabNetwork::testNetwork_DisabledByDefault() {
	LoopbackNetwork network;
	TestController controller;
	auto service = makeService(controller, network, 51, QStringLiteral("Alice"));
	QVERIFY(service);
	QVERIFY(!service->isNetworkEnabled());
	QVERIFY(!service->isRunning());
	QCOMPARE(service->localPort(), quint16(0));
	QVERIFY(service->discoveredPeers().isEmpty());

	QString error;
	QVERIFY2(service->setEnabled(true, &error), qPrintable(error));
	QVERIFY(service->isNetworkEnabled());
	QVERIFY(service->isRunning());
	QVERIFY(service->localPort() != 0);
	QVERIFY(!service->localPeerId().isEmpty());

	QVERIFY2(service->setEnabled(false, &error), qPrintable(error));
	QVERIFY(!service->isRunning());
	QCOMPARE(service->localPort(), quint16(0));
	QVERIFY(service->peers().isEmpty());

	// Повторное включение создаёт транспорт заново и не оставляет старый.
	QVERIFY2(service->setEnabled(true, &error), qPrintable(error));
	QVERIFY(service->isRunning());
	QVERIFY(service->localPort() != 0);
}

void TestCollabNetwork::testNetwork_SavedEnabledDoesNotStart() {
	LoopbackNetwork network;
	TestController controller;
	controller.globalContext()->setVariable(QStringLiteral("collab.enabled"), true);

	auto service = makeService(controller, network, 52, QStringLiteral("Bob"));
	QVERIFY(service);
	QVERIFY(!service->isRunning());
	QVERIFY(!service->isNetworkEnabled());
	QCOMPARE(controller.globalContext()->variable(QStringLiteral("collab.enabled")).toBool(),
		false);
}

void TestCollabNetwork::testNetwork_DiscoversAndConnects() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto alice = makeService(aliceController, network, 61, QStringLiteral("Alice"));
	auto bob = makeService(bobController, network, 62, QStringLiteral("Bob"));
	QVERIFY(alice && bob);

	QString error;
	QVERIFY2(alice->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bob->setEnabled(true, &error), qPrintable(error));

	QTRY_VERIFY_WITH_TIMEOUT(!bob->discoveredPeers().isEmpty(), 3000);
	bool foundAlice = false;
	for (const auto& peer : bob->discoveredPeers()) {
		if (peer.port == alice->localPort() && peer.id == alice->localPeerId()) {
			foundAlice = true;
		}
	}
	QVERIFY(foundAlice);

	QSignalSpy connectedSpy(bob.get(), &CollabNetworkService::peerConnected);
	QVERIFY(bob->connectTo(QHostAddress::LocalHost, alice->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(bob->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(alice->peers().size(), 1, 3000);
	QVERIFY(connectedSpy.count() >= 1);

	// Выключение узла закрывает соединения с обеих сторон.
	QVERIFY2(bob->setEnabled(false, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bob->peers().isEmpty(), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(alice->peers().isEmpty(), 3000);
}

void TestCollabNetwork::testHost_ServerGuestApproval() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 63,
		QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 64,
		QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	QSignalSpy aliceGuestChat(aliceHost.get(),
		&CollabHostService::guestChatMessageReceived);
	QSignalSpy bobGuestChat(bobHost.get(),
		&CollabHostService::guestChatMessageReceived);
	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(
		QStringLiteral("svc-guest"), QStringLiteral("alice"), true), &error),
		qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY2(bobNetwork->connectTo(QHostAddress::LocalHost,
		aliceNetwork->localPort(), QString(), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(aliceHost->serverGuests().size(), 1, 3000);
	bool hasConnectionAudit = false;
	for (const auto& entry : aliceHost->auditServer(50)) {
		if (entry.action == QStringLiteral("connection.open")
			&& entry.target == QString::fromLatin1(bobNetwork->localPeerId())) {
			hasConnectionAudit = true;
		}
	}
	QVERIFY(hasConnectionAudit);
	QTRY_COMPARE_WITH_TIMEOUT(bobHost->isLobbyApproved(
		aliceNetwork->localPeerId()) == false, true, 1000);
	QVERIFY2(aliceHost->sendGuestChat(bobNetwork->localPeerId(),
		QStringLiteral("кто вы?"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(bobGuestChat.size(), 1, 3000);
	QVERIFY2(bobHost->sendGuestChat(aliceNetwork->localPeerId(),
		QStringLiteral("я гость"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceGuestChat.size(), 1, 3000);
	const auto guest = aliceHost->serverGuests().first();
	QVERIFY2(aliceHost->approveServerGuest(guest.peer, &error), qPrintable(error));
	QVERIFY(aliceHost->serverGuests().isEmpty());
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->isLobbyApproved(aliceNetwork->localPeerId()), 3000);
}

void TestCollabNetwork::testHost_PersistsAndManagesServices() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 71, QStringLiteral("Alice"));
	QVERIFY(networkService);

	auto storage = std::make_unique<MemoryStorage>();
	MemoryStorage* storagePtr = storage.get();
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::move(storage));
	QVERIFY(host);

	QString error;
	const ServiceDescriptor descriptor = makeServiceDescriptor(
		QStringLiteral("svc-1"), QStringLiteral("alice"), true);
	QVERIFY2(host->createService(descriptor, &error), qPrintable(error));
	QVERIFY(storagePtr->services.contains(QStringLiteral("svc-1")));
	QCOMPARE(host->services().size(), 1);
	QVERIFY(host->advertisedCatalog().service(QStringLiteral("svc-1")).has_value());

	QVERIFY2(host->setEnabled(QStringLiteral("svc-1"), false, &error), qPrintable(error));
	QVERIFY(host->service(QStringLiteral("svc-1")));
	QVERIFY(!host->service(QStringLiteral("svc-1"))->enabled);
	QVERIFY(host->advertisedCatalog().service(QStringLiteral("svc-1")).has_value());
	QVERIFY(!host->advertisedCatalog().service(QStringLiteral("svc-1"))->enabled);
	QVERIFY(!storagePtr->services.value(QStringLiteral("svc-1")).enabled);

	// Новая служба с тем же хранилищем поднимает сервис из сохранённого.
	const MemoryStorage snapshot = *storagePtr;
	auto restored = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::make_unique<MemoryStorage>(snapshot));
	QVERIFY(restored->service(QStringLiteral("svc-1")));
	QVERIFY(restored->advertisedCatalog().service(QStringLiteral("svc-1")).has_value());
	QVERIFY(!restored->advertisedCatalog().service(QStringLiteral("svc-1"))->enabled);

	QVERIFY2(host->removeService(QStringLiteral("svc-1"), &error), qPrintable(error));
	QVERIFY(host->services().isEmpty());
	QVERIFY(!storagePtr->services.contains(QStringLiteral("svc-1")));
}

void TestCollabNetwork::testHost_CatalogExchange() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 81, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 82, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);

	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);

	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-2"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-2")).has_value(),
		3000);

	QVERIFY2(aliceHost->setEnabled(QStringLiteral("svc-1"), false, &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value()
		&& !bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1"))->enabled,
		3000);

	QVERIFY2(aliceHost->removeService(QStringLiteral("svc-2"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-2")).has_value() == false,
		3000);
}

void TestCollabNetwork::testHost_ServiceDocumentReplication() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 91, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 92, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	// Старый общий сервис текста/доски не должен принимать сервисные сообщения.
	CollabService aliceLegacy(nullptr, aliceNetwork.get());
	CollabService bobLegacy(nullptr, bobNetwork.get());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	QVERIFY2(aliceHost->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		0, QStringLiteral("Алиса"), &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);

	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->hasStandbyCopy(QStringLiteral("svc-1")), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->standbyPolicy(QStringLiteral("svc-1")).revision() > 0, 3000);
	QVERIFY(bobHost->isServiceJoined(QStringLiteral("svc-1")));
	auto* bobText = bobHost->textReplica(QStringLiteral("svc-1"),
		QStringLiteral("board-1"));
	QVERIFY(bobText);
	QTRY_COMPARE_WITH_TIMEOUT(bobText->text(), QStringLiteral("Алиса"), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.card.content.edit")),
		3000);

	// Правка гостя доходит до хозяина и других гостей через хозяина.
	QVERIFY2(bobHost->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		bobText->length(), QStringLiteral("!"), &error), qPrintable(error));
	auto* aliceText = aliceHost->textReplica(QStringLiteral("svc-1"),
		QStringLiteral("board-1"));
	QVERIFY(aliceText);
	QTRY_COMPARE_WITH_TIMEOUT(aliceText->text(), QStringLiteral("Алиса!"), 3000);

	// Правка хозяина доходит до подключённого гостя.
	QVERIFY2(aliceHost->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		aliceText->length(), QStringLiteral("?"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(bobText->text(), QStringLiteral("Алиса!?"), 3000);

	// Фигура доски также проходит через реплики сервиса.
	QVERIFY2(bobHost->addBoardShape(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("stroke"), { QPointF(0.0, 0.0), QPointF(10.0, 10.0) },
		QStringLiteral("#ffffff")), qPrintable(error));
	auto* aliceBoard = aliceHost->boardReplica(QStringLiteral("svc-1"),
		QStringLiteral("board-1"));
	QVERIFY(aliceBoard);
	QTRY_COMPARE_WITH_TIMEOUT(aliceBoard->shapes().size(), 1, 3000);
	QVERIFY(aliceLegacy.text()->text().isEmpty());
	QVERIFY(bobLegacy.text()->text().isEmpty());

	// Отзыв права приходит без перезапуска и сразу блокирует правку у гостя.
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("doc:board-1"),
			QStringLiteral("board.card.content.edit"), false), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		!bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.card.content.edit")),
		3000);
	const QString beforeDenied = aliceText->text();
	QVERIFY(!bobHost->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		bobText->length(), QStringLiteral("x"), &error));
	QVERIFY(!error.isEmpty());
	QCOMPARE(aliceText->text(), beforeDenied);
}

void TestCollabNetwork::testHost_AccessRules() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 95, QStringLiteral("Alice"));
	QVERIFY(networkService);
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::make_unique<MemoryStorage>());

	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("user:alice"));
	QString error;
	QVERIFY2(host->createService(descriptor, &error), qPrintable(error));
	QCOMPARE(host->accessDeclarations(QStringLiteral("svc-1")).size(), 13);
	QVERIFY(host->can(QStringLiteral("svc-1"), QStringLiteral("board.view")));
	QVERIFY(host->can(QStringLiteral("svc-1"),
		QStringLiteral("board.card.content.edit")));

	const auto bobDenied = host->effectiveRightsForSubject(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"));
	QVERIFY(bobDenied);
	QVERIFY(bobDenied->allowed(QStringLiteral("board.view")));
	QVERIFY(!bobDenied->allowed(QStringLiteral("board.card.content.edit")));

	QVERIFY2(host->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("user:bob"), QStringLiteral("doc:board-1"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	auto bobAllowed = host->effectiveRightsForSubject(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"));
	QVERIFY(bobAllowed);
	QVERIFY(bobAllowed->allowed(QStringLiteral("board.card.content.edit")));

	// Неизвестный ключ отвергается объявлением прав.
	QVERIFY(!host->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.unknown"), true), &error));
	QVERIFY(!error.isEmpty());

	// Владелец не может потерять права: запрет для него игнорируется.
	QVERIFY2(host->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("user:alice"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), false), &error), qPrintable(error));
	const auto aliceRights = host->effectiveRightsForSubject(QStringLiteral("svc-1"),
		QStringLiteral("user:alice"));
	QVERIFY(aliceRights);
	QVERIFY(aliceRights->allowed(QStringLiteral("board.card.content.edit")));

	QVERIFY2(host->removeAccessRule(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"), QStringLiteral("doc:board-1"),
		QStringLiteral("board.card.content.edit"), &error), qPrintable(error));
	bobAllowed = host->effectiveRightsForSubject(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"));
	QVERIFY(bobAllowed);
	QVERIFY(!bobAllowed->allowed(QStringLiteral("board.card.content.edit")));
	QVERIFY(host->accessPolicy(QStringLiteral("svc-1")).revision() > 0);
}

void TestCollabNetwork::testPresence_JsonRoundTrip() {
	CollabPresence source;
	source.peerId = QStringLiteral("abcd");
	source.name = QStringLiteral("Алиса");
	source.cursor = 12;
	source.color = QStringLiteral("#ffffff");
	source.doc = QStringLiteral("board-1");
	source.seq = 7;
	source.boardCursor = QPointF(12.5, 34.25);
	source.selection = { QStringLiteral("card-1"), QStringLiteral("link-2") };
	source.selectionFrame = QRectF(1.0, 2.0, 30.0, 40.0);
	source.view = QRectF(0.0, 0.0, 800.0, 600.0);
	source.tool = QStringLiteral("pen");
	source.visible = false;

	const CollabPresence decoded = CollabPresence::fromJson(source.toJson());
	QCOMPARE(decoded.peerId, source.peerId);
	QCOMPARE(decoded.name, source.name);
	QCOMPARE(decoded.cursor, source.cursor);
	QCOMPARE(decoded.color, source.color);
	QCOMPARE(decoded.doc, source.doc);
	QCOMPARE(decoded.seq, source.seq);
	QVERIFY(decoded.boardCursor == source.boardCursor);
	QVERIFY(decoded.selection == source.selection);
	QVERIFY(decoded.selectionFrame == source.selectionFrame);
	QVERIFY(decoded.view == source.view);
	QCOMPARE(decoded.tool, source.tool);
	QCOMPARE(decoded.visible, source.visible);
}

void TestCollabNetwork::testPresence_LatestWinsAoiAndNames() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 111, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 112, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	auto aliceNames = std::make_unique<CollabNamesService>(
		std::make_unique<MemoryStorage>());
	auto bobNames = std::make_unique<CollabNamesService>(
		std::make_unique<MemoryStorage>());
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>(), aliceNames.get());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>(), bobNames.get());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);

	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.view")), 3000);

	const QString aliceSubject = bobHost->subjectForPeer(alicePeer);
	QVERIFY(!aliceSubject.isEmpty());
	QVERIFY(!bobNames->displayName(aliceSubject).isEmpty());

	// Боб сообщает свою область видимости; Алиса (хозяин) получает его кадр.
	CollabPresence bobPresence;
	bobPresence.boardCursor = QPointF(10.0, 10.0);
	bobPresence.view = QRectF(0.0, 0.0, 100.0, 100.0);
	bobPresence.tool = QStringLiteral("select");
	QVERIFY2(bobHost->sendPresence(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		bobPresence, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(findPresence(aliceHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), bobPeer).has_value(), 3000);
	const auto bobAtAlice = findPresence(aliceHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), bobPeer);
	QVERIFY(bobAtAlice);
	QVERIFY(bobAtAlice->name.isEmpty());
	QVERIFY(bobAtAlice->seq > 0);

	// Курсор внутри области видимости Боба доходит до него.
	CollabPresence inside;
	inside.boardCursor = QPointF(50.0, 50.0);
	inside.tool = QStringLiteral("pen");
	QVERIFY2(aliceHost->sendPresence(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		inside, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer).has_value(), 3000);
	const auto firstAtBob = findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer);
	QVERIFY(firstAtBob);
	QVERIFY(firstAtBob->name.isEmpty());
	const quint64 firstSeq = firstAtBob->seq;

	// Курсор вне области видимости Боба не пересылается (AOI включён).
	CollabPresence outside;
	outside.boardCursor = QPointF(500.0, 500.0);
	QVERIFY2(aliceHost->sendPresence(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		outside, &error), qPrintable(error));
	QTest::qWait(150);
	const auto afterOutside = findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer);
	QVERIFY(afterOutside);
	QCOMPARE(afterOutside->seq, firstSeq);

	// Внутри области снова — новый кадр доходит.
	CollabPresence second;
	second.boardCursor = QPointF(60.0, 60.0);
	QVERIFY2(aliceHost->sendPresence(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		second, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		findPresence(bobHost->presence(QStringLiteral("svc-1"),
			QStringLiteral("board-1")), alicePeer)
			&& findPresence(bobHost->presence(QStringLiteral("svc-1"),
				QStringLiteral("board-1")), alicePeer)->seq > firstSeq, 3000);

	// Кадр с устаревшим seq игнорируется (latest-wins).
	CollabPresence stale;
	stale.seq = 1;
	stale.boardCursor = QPointF(99.0, 99.0);
	auto* channel = bobNetwork->channel(alicePeer, kCollabPresenceChannel);
	QVERIFY(channel);
	QCOMPARE(channel->send(CollabMessages::encodePresence(stale,
		QStringLiteral("svc-1"), QStringLiteral("board-1"))), SendStatus::Ok);
	QTest::qWait(150);
	const auto afterStale = findPresence(aliceHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), bobPeer);
	QVERIFY(afterStale);
	QCOMPARE(afterStale->seq, bobAtAlice->seq);
	QVERIFY(afterStale->boardCursor == QPointF(10.0, 10.0));

	// Локальный псевдоним меняет подпись только у Боба и не уходит Алисе.
	QVERIFY2(bobNames->setAlias(aliceSubject, QStringLiteral("Шеф"), &error),
		qPrintable(error));
	QCOMPARE(bobNames->displayNameForPeer(alicePeer), QStringLiteral("Шеф"));
	QVERIFY(aliceNames->alias(aliceSubject).isEmpty());

	// Локальный alias не должен попадать в каталог или чат для других.
	const QString bobSubject = aliceHost->subjectForPeer(bobPeer);
	QVERIFY2(aliceNames->setAlias(bobSubject, QStringLiteral("Босс"), &error),
		qPrintable(error));
	bool foundRoom = false;
	for (const auto& room : aliceHost->lobby()) {
		if (room.descriptor.id == QStringLiteral("svc-1")) {
			foundRoom = true;
			QVERIFY(!room.descriptor.lobbyParticipants.contains(
				QStringLiteral("Босс")));
		}
	}
	QVERIFY(foundRoom);
	QVERIFY2(bobHost->sendChat(QStringLiteral("svc-1"),
		QStringLiteral("привет"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceHost->chatHistory(QStringLiteral("svc-1"), 10)
		.isEmpty(), 3000);
	for (const auto& message : aliceHost->chatHistory(QStringLiteral("svc-1"), 10)) {
		QVERIFY(message.authorName != QStringLiteral("Босс"));
	}
}

void TestCollabNetwork::testNames_AliasRecordsAndCanonical() {
	auto storage = std::make_unique<MemoryStorage>();
	CollabNamesService names(std::move(storage));
	QString error;
	const QString subject = QStringLiteral("user:abcdef");
	QVERIFY2(names.setAlias(subject, QStringLiteral("Локальное"), &error),
		qPrintable(error));
	QCOMPARE(names.displayName(subject), QStringLiteral("Локальное"));
	QCOMPARE(names.canonicalName(subject, QStringLiteral("Сеть")),
		QStringLiteral("Сеть"));
	const auto records = names.aliasRecords();
	QCOMPARE(records.size(), 1);
	QCOMPARE(records.first().alias, QStringLiteral("Локальное"));
	QCOMPARE(records.first().kind, QStringLiteral("user"));
	QVERIFY2(names.clearAliases(&error), qPrintable(error));
	QVERIFY(names.aliasRecords().isEmpty());
}

void TestCollabNetwork::testLocks_RegistryAndMessages() {
	LockRegistry registry(10000);
	auto granted = registry.acquire(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), QStringLiteral("alice"), 1, 1000);
	QVERIFY(granted.status == LockStatus::Granted);
	QCOMPARE(granted.remainingMs, qint64(10000));

	auto denied = registry.acquire(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), QStringLiteral("bob"), 1, 2000);
	QVERIFY(denied.status == LockStatus::Denied);
	QCOMPARE(denied.lease.holder, QStringLiteral("alice"));
	QCOMPARE(denied.remainingMs, qint64(9000));

	auto renewed = registry.renew(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), QStringLiteral("alice"), 2, 3000);
	QVERIFY(renewed.status == LockStatus::Granted);
	QCOMPARE(renewed.lease.seq, quint64(2));
	auto stale = registry.renew(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), QStringLiteral("alice"), 1, 4000);
	QVERIFY(stale.status == LockStatus::Stale);

	auto stolen = registry.steal(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), QStringLiteral("bob"), 3, 5000);
	QVERIFY(stolen.status == LockStatus::Granted);
	QCOMPARE(stolen.previousHolder, QStringLiteral("alice"));
	auto lease = registry.lease(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), 14999);
	QVERIFY(lease);
	QCOMPARE(lease->holder, QStringLiteral("bob"));
	QVERIFY(!registry.lease(QStringLiteral("svc-1"),
		QStringLiteral("board-1/card-1"), 15000).has_value());
	const auto expired = registry.takeExpired(15000);
	QCOMPARE(expired.size(), 1);
	QCOMPARE(expired.first().holder, QStringLiteral("bob"));
	QVERIFY(registry.leases(16000).isEmpty());

	QString error;
	const auto request = LockMessages::decode(LockMessages::encodeRequest(
		QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1"), 7), &error);
	QVERIFY2(request, qPrintable(error));
	QCOMPARE(request->type, QStringLiteral("lock-request"));
	QCOMPARE(request->seq, quint64(7));
	const auto grantedMessage = LockMessages::decode(LockMessages::encodeGranted(
		QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1"), QStringLiteral("peer-a"), 8, 9000), &error);
	QVERIFY2(grantedMessage, qPrintable(error));
	QCOMPARE(grantedMessage->holder, QStringLiteral("peer-a"));
	QCOMPARE(grantedMessage->remainingMs, qint64(9000));
}

void TestCollabNetwork::testLocks_HostGrantDenyStealRelease() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 121, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 122, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.lock.steal"), true), &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.card.content.edit"))
		&& bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.lock.steal")),
		3000);

	const QString aliceHolder = QString::fromLatin1(alicePeer.toHex());
	const QString bobHolder = QString::fromLatin1(bobPeer.toHex());
	QVERIFY2(aliceHost->acquireLock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1"), &error), qPrintable(error));
	QVERIFY(aliceHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1")));
	QCOMPARE(aliceHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1"))->holder, aliceHolder);
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->lock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1")).has_value(), 3000);
	QVERIFY(bobHost->isLockHeldByOther(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1")));

	// Второй участник получает отказ с держателем и остатком аренды.
	QSignalSpy deniedSpy(bobHost.get(), &CollabHostService::lockDenied);
	// Отказ хоста обязан сопровождаться уведомлением locksChanged: по нему гость
	// сверяет флаги remote-лока с реестром аренды и не оставляет «залипших» элементов.
	QSignalSpy bobLocksSpy(bobHost.get(), &CollabHostService::locksChanged);
	QVERIFY2(bobHost->acquireLock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(deniedSpy.count() >= 1, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(bobLocksSpy.count() >= 1, 3000);
	QVERIFY(bobHost->isLockHeldByOther(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1")));
	QCOMPARE(bobHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1"))->holder, aliceHolder);

	// Отбор блокировки с правом board.lock.steal переводит аренду Бобу.
	QVERIFY2(bobHost->stealLock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
			QStringLiteral("card-1"))
			&& bobHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
				QStringLiteral("card-1"))->holder == bobHolder, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		aliceHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
			QStringLiteral("card-1"))
			&& aliceHost->lock(QStringLiteral("svc-1"), QStringLiteral("board-1"),
				QStringLiteral("card-1"))->holder == bobHolder, 3000);

	QVERIFY2(bobHost->releaseLock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!aliceHost->lock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1")).has_value(), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(!bobHost->lock(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), QStringLiteral("card-1")).has_value(), 3000);
}

void TestCollabNetwork::testAuthority_HeartbeatFailureFencing() {
	AuthorityTimings timings;
	AuthorityState state(timings);
	state.setService(QStringLiteral("svc-1"));
	state.setOwner(QStringLiteral("user:alice"));
	state.setSuccessors({ QStringLiteral("user:bob"), QStringLiteral("user:carol") });
	state.setLeader(QStringLiteral("peer-a"), 3);
	QCOMPARE(state.epoch(), quint64(3));
	QVERIFY(state.acceptEpoch(3));
	QVERIFY(!state.acceptEpoch(2));

	const QStringList members = { QStringLiteral("peer-a"), QStringLiteral("peer-b"),
		QStringLiteral("peer-c"), QStringLiteral("peer-d") };
	QVERIFY(!state.applyHeartbeat(QStringLiteral("peer-a"), 2, 10, members, 1000));
	QVERIFY(state.applyHeartbeat(QStringLiteral("peer-a"), 3, 12, members, 1000));
	QCOMPARE(state.quorumSize(), 3);
	QCOMPARE(state.revision(), quint64(12));
	QVERIFY(!state.suspected(6999));
	QVERIFY(state.suspected(7000));
	QVERIFY(!state.failed(10999));
	QVERIFY(state.failed(11000));

	// При равной эпохе выигрывает меньший peerId; большая эпоха важнее.
	QVERIFY(!state.applyHeartbeat(QStringLiteral("peer-b"), 3, 13, members, 12000));
	QVERIFY(state.applyHeartbeat(QStringLiteral("peer-a"), 4, 14, members, 12000));
	QCOMPARE(state.epoch(), quint64(4));

	QVERIFY(state.prepareTransfer(QStringLiteral("user:bob")));
	QCOMPARE(state.pendingTransfer(), QStringLiteral("user:bob"));
	QVERIFY(state.commitTransfer(13000));
	QCOMPARE(state.epoch(), quint64(5));
	QCOMPARE(state.leader(), QStringLiteral("user:bob"));
	QVERIFY(state.handback(14000));
	QCOMPARE(state.epoch(), quint64(6));
	QCOMPARE(state.leader(), QStringLiteral("user:alice"));

	QVERIFY(!state.applyChanged(QStringLiteral("user:alice"),
		QStringLiteral("user:bob"), 5, QStringLiteral("timeout"), 15000));
	QVERIFY(state.applyChanged(QStringLiteral("user:alice"),
		QStringLiteral("user:bob"), 6, QStringLiteral("transfer"), 15000));
	QCOMPARE(state.leader(), QStringLiteral("user:bob"));
	QCOMPARE(state.epoch(), quint64(6));
	QVERIFY(!state.toJson().value(QStringLiteral("service")).toString().isEmpty());
}

void TestCollabNetwork::testAuthority_ElectionQuorumAndRetries() {
	AuthorityTimings timings;
	timings.electionTimeoutMs = 3000;
	timings.maxAttempts = 3;
	AuthoritySuccessor hot;
	hot.id = QStringLiteral("user:bob");
	hot.hot = true;
	hot.connected = true;
	AuthoritySuccessor cold;
	cold.id = QStringLiteral("user:carol");
	cold.hot = false;
	cold.connected = true;
	AuthoritySuccessor offline;
	offline.id = QStringLiteral("user:dave");
	offline.hot = true;
	offline.connected = false;
	const QVector<AuthoritySuccessor> candidates = { offline, hot, cold };
	const QStringList members = { QStringLiteral("user:alice"),
		QStringLiteral("user:bob"), QStringLiteral("user:carol"),
		QStringLiteral("user:dave") };

	AuthorityElection election(timings);
	QVERIFY(election.start(QStringLiteral("svc-1"), candidates, members, 4, 0));
	QCOMPARE(election.candidate(), QStringLiteral("user:bob"));
	QCOMPARE(election.successors().size(), 2);
	QCOMPARE(election.epoch(), quint64(5));
	QCOMPARE(election.attempt(), 1);
	QCOMPARE(election.quorumSize(), 3);
	QVERIFY(!election.vote(QStringLiteral("user:carol"), 100));
	QVERIFY(election.vote(QStringLiteral("user:dave"), 200));
	QVERIFY(election.isElected());
	QCOMPARE(election.leader(), QStringLiteral("user:bob"));

	AuthorityElection retry(timings);
	QVERIFY(retry.start(QStringLiteral("svc-2"), candidates, members, 10, 0));
	QCOMPARE(retry.epoch(), quint64(11));
	QCOMPARE(retry.attempt(), 1);
	retry.tick(2999);
	QCOMPARE(retry.attempt(), 1);
	QCOMPARE(retry.epoch(), quint64(11));
	retry.tick(3000);
	QCOMPARE(retry.attempt(), 2);
	QCOMPARE(retry.epoch(), quint64(12));
	retry.tick(6000);
	QCOMPARE(retry.attempt(), 3);
	QCOMPARE(retry.epoch(), quint64(13));
	retry.tick(9000);
	QCOMPARE(retry.candidate(), QStringLiteral("user:carol"));
	QCOMPARE(retry.attempt(), 1);
	QCOMPARE(retry.epoch(), quint64(14));
	retry.tick(12000);
	QCOMPARE(retry.attempt(), 2);
	QCOMPARE(retry.epoch(), quint64(15));
	retry.tick(15000);
	QCOMPARE(retry.attempt(), 3);
	QCOMPARE(retry.epoch(), quint64(16));
	retry.tick(18000);
	QVERIFY(retry.isNoQuorum());
	QVERIFY(!retry.isRunning());
	QVERIFY(!retry.isElected());

	AuthorityElection none(timings);
	QVERIFY(!none.start(QStringLiteral("svc-3"), {}, members, 0, 0));
	QVERIFY(none.isNoQuorum());

	AuthorityClaim first;
	first.epoch = 5;
	first.candidate = QStringLiteral("peer-a");
	AuthorityClaim second;
	second.epoch = 5;
	second.candidate = QStringLiteral("peer-b");
	QVERIFY(AuthorityElection::claimBeats(first, second));
	QVERIFY(!AuthorityElection::claimBeats(second, first));
	AuthorityClaim higher;
	higher.epoch = 6;
	higher.candidate = QStringLiteral("peer-z");
	QVERIFY(AuthorityElection::claimBeats(higher, first));
}

void TestCollabNetwork::testAuthority_HostStatusAndSuccessors() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 131, QStringLiteral("Alice"));
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	QVERIFY2(host->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(host->addSuccessor(QStringLiteral("svc-1"), QStringLiteral("user:bob"),
		0, &error), qPrintable(error));
	QVERIFY2(host->addSuccessor(QStringLiteral("svc-1"), QStringLiteral("user:carol"),
		0, &error), qPrintable(error));
	auto state = host->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->successors(), QStringList({ QStringLiteral("user:carol"),
		QStringLiteral("user:bob") }));
	QCOMPARE(state->status(), AuthorityStatus::Running);
	QVERIFY2(host->addSuccessor(QStringLiteral("svc-1"), QStringLiteral("user:bob"),
		5, &error), qPrintable(error));
	state = host->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->successors(), QStringList({ QStringLiteral("user:carol"),
		QStringLiteral("user:bob") }));
	QVERIFY2(host->setEnabled(QStringLiteral("svc-1"), false, &error), qPrintable(error));
	state = host->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->status(), AuthorityStatus::Standby);
}

void TestCollabNetwork::testAuthority_MessagesRoundTrip() {
	QString error;
	const auto heartbeat = AuthorityMessages::decode(
		AuthorityMessages::encodeHeartbeat(QStringLiteral("svc-1"),
			QStringLiteral("peer-a"), 4, 12,
			{ QStringLiteral("peer-a"), QStringLiteral("peer-b") }), &error);
	QVERIFY2(heartbeat, qPrintable(error));
	QCOMPARE(heartbeat->type, QStringLiteral("authority-heartbeat"));
	QCOMPARE(heartbeat->leader, QStringLiteral("peer-a"));
	QCOMPARE(heartbeat->epoch, quint64(4));
	QCOMPARE(heartbeat->revision, quint64(12));
	QCOMPARE(heartbeat->members.size(), 2);

	const auto claim = AuthorityMessages::decode(
		AuthorityMessages::encodeClaim(QStringLiteral("svc-1"),
			QStringLiteral("peer-b"), 5,
			{ QStringLiteral("peer-a"), QStringLiteral("peer-b") }), &error);
	QVERIFY2(claim, qPrintable(error));
	QCOMPARE(claim->candidate, QStringLiteral("peer-b"));
	QCOMPARE(claim->epoch, quint64(5));

	const auto ack = AuthorityMessages::decode(
		AuthorityMessages::encodeAck(QStringLiteral("svc-1"),
			QStringLiteral("peer-c"), QStringLiteral("peer-b"), 5, true), &error);
	QVERIFY2(ack, qPrintable(error));
	QCOMPARE(ack->voter, QStringLiteral("peer-c"));
	QVERIFY(ack->accepted);

	const auto changed = AuthorityMessages::decode(
		AuthorityMessages::encodeChanged(QStringLiteral("svc-1"),
			QStringLiteral("user:alice"), QStringLiteral("peer-b"), 5, 13,
			QStringLiteral("timeout")), &error);
	QVERIFY2(changed, qPrintable(error));
	QCOMPARE(changed->leader, QStringLiteral("peer-b"));
	QCOMPARE(changed->reason, QStringLiteral("timeout"));
}

void TestCollabNetwork::testAuthorityHost_HeartbeatAndChanged() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 141, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 142, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);

	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	const QString aliceLeader = QString::fromLatin1(alicePeer.toHex());
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->authority(QStringLiteral("svc-1")).has_value(), 3000);
	auto state = bobHost->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->leader(), aliceLeader);

	auto* channel = aliceNetwork->channel(bobPeer, 0);
	QVERIFY(channel);

	// При равной эпохе проигрывает больший peerId — лидер не меняется.
	const QString fakeLeader = QStringLiteral(
		"ffffffffffffffffffffffffffffffff");
	const QStringList members = { aliceLeader, QString::fromLatin1(bobPeer.toHex()) };
	QCOMPARE(channel->send(AuthorityMessages::encodeHeartbeat(
		QStringLiteral("svc-1"), fakeLeader, 0, 12, members)), SendStatus::Ok);
	QTest::qWait(100);
	state = bobHost->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->leader(), aliceLeader);

	// Новая эпоха принимается, устаревшая — нет.
	QCOMPARE(channel->send(AuthorityMessages::encodeChanged(
		QStringLiteral("svc-1"), QStringLiteral("user:alice"), fakeLeader, 2, 13,
		QStringLiteral("timeout"))), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->authority(QStringLiteral("svc-1")).has_value()
		&& bobHost->authority(QStringLiteral("svc-1"))->epoch() == 2, 3000);
	QCOMPARE(bobHost->authority(QStringLiteral("svc-1"))->leader(), fakeLeader);
	QCOMPARE(channel->send(AuthorityMessages::encodeChanged(
		QStringLiteral("svc-1"), QStringLiteral("user:alice"), aliceLeader, 1, 14,
		QStringLiteral("stale"))), SendStatus::Ok);
	QTest::qWait(100);
	state = bobHost->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->epoch(), quint64(2));
	QCOMPARE(state->leader(), fakeLeader);
}

void TestCollabNetwork::testAuthorityHost_StandbyPromotion() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 151, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 152, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->hasStandbyCopy(QStringLiteral("svc-1")), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->standbyPolicy(QStringLiteral("svc-1")).revision() > 0, 3000);

	// Боб — первый заместитель; Алиса передаёт это в каталоге.
	const QString bobSubject = bobHost->subjectForPeer(bobPeer);
	QVERIFY2(aliceHost->addSuccessor(QStringLiteral("svc-1"), bobSubject, 0, &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->authority(QStringLiteral("svc-1")).has_value()
		&& bobHost->authority(QStringLiteral("svc-1"))->successors().contains(bobSubject),
		3000);

	// Ведущий исчезает; резерв поднимает сервис с новой эпохой.
	QVERIFY2(aliceNetwork->setEnabled(false, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->authority(QStringLiteral("svc-1")).has_value()
		&& bobHost->authority(QStringLiteral("svc-1"))->leader()
			== QString::fromLatin1(bobPeer.toHex()), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->service(QStringLiteral("svc-1")).has_value(), 3000);
	const auto promoted = bobHost->authority(QStringLiteral("svc-1"));
	QVERIFY(promoted);
	QCOMPARE(promoted->status(), AuthorityStatus::Running);
	QVERIFY(promoted->epoch() >= 1);
	QVERIFY(bobHost->accessPolicy(QStringLiteral("svc-1")).revision() > 0);
}

void TestCollabNetwork::testBoardReplica_Lww() {
	BoardReplica replica;
	QJsonObject first;
	first.insert(QStringLiteral("version"), 1);
	first.insert(QStringLiteral("title"), QStringLiteral("one"));
	QVERIFY(replica.applyLocal(first, 1, QStringLiteral("peer-a")));
	QCOMPARE(replica.revision(), quint64(1));

	QJsonObject other = first;
	other.insert(QStringLiteral("title"), QStringLiteral("other"));
	QVERIFY(!replica.applyRemote(other, 1, QStringLiteral("peer-b")));
	QCOMPARE(replica.state().value(QStringLiteral("title")).toString(),
		QStringLiteral("one"));

	other.insert(QStringLiteral("title"), QStringLiteral("two"));
	QVERIFY(replica.applyRemote(other, 2, QStringLiteral("peer-b")));
	QCOMPARE(replica.revision(), quint64(2));
	QCOMPARE(replica.author(), QStringLiteral("peer-b"));
	QCOMPARE(replica.state().value(QStringLiteral("title")).toString(),
		QStringLiteral("two"));
}

void TestCollabNetwork::testBoard_ServiceSync() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 161, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 162, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	QJsonObject firstBoard;
	firstBoard.insert(QStringLiteral("version"), 1);
	firstBoard.insert(QStringLiteral("title"), QStringLiteral("Алиса"));
	QVERIFY2(aliceHost->setBoardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), firstBoard, &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		!bobHost->boardState(QStringLiteral("svc-1"),
			QStringLiteral("board-1")).isEmpty(), 3000);
	QCOMPARE(bobHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1")).value(QStringLiteral("title")).toString(),
		QStringLiteral("Алиса"));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.card.content.edit")),
		3000);

	QJsonObject secondBoard = firstBoard;
	secondBoard.insert(QStringLiteral("title"), QStringLiteral("Боб"));
	QVERIFY2(bobHost->setBoardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1"), secondBoard, &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(
		aliceHost->boardState(QStringLiteral("svc-1"),
			QStringLiteral("board-1")).value(QStringLiteral("title")).toString(),
		QStringLiteral("Боб"), 3000);
	QVERIFY(aliceHost->boardRevision(QStringLiteral("svc-1"),
		QStringLiteral("board-1")) >= 2);
}

void TestCollabNetwork::testBoardRights_AdministratorsAndCards() {
	LoopbackNetwork network;
	TestController aliceController;
	auto aliceNetwork = makeService(aliceController, network, 171, QStringLiteral("Alice"));
	QVERIFY(aliceNetwork);
	auto host = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	QVERIFY2(host->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));

	// Разрешение на контент одной карточки не открывает остальные.
	QVERIFY2(host->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("user:bob"), QStringLiteral("item:card-1"),
			QStringLiteral("board.card.content.edit"), true), &error), qPrintable(error));
	QVERIFY(host->canBoardCard(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-1"), QStringLiteral("board.card.content.edit"),
		QStringLiteral("user:bob")));
	QVERIFY(!host->canBoardCard(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-2"), QStringLiteral("board.card.content.edit"),
		QStringLiteral("user:bob")));
	QVERIFY(host->canBoardCard(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QStringLiteral("card-2"), QStringLiteral("board.card.title.read"),
		QStringLiteral("user:bob")));

	QVERIFY2(host->setBoardAdministrator(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"), true, &error), qPrintable(error));
	QVERIFY(host->isBoardAdministrator(QStringLiteral("svc-1"),
		QStringLiteral("user:bob")));
	QVERIFY2(host->setBoardAdministrator(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"), false, &error), qPrintable(error));
	QVERIFY(!host->isBoardAdministrator(QStringLiteral("svc-1"),
		QStringLiteral("user:bob")));
}

void TestCollabNetwork::testRoles_CapabilitiesAndPersistence() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 171,
		QStringLiteral("Alice"));
	auto storage = std::make_unique<MemoryStorage>();
	auto* storageRaw = storage.get();
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::move(storage));

	QString error;
	QVERIFY2(host->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));

	QCOMPARE(host->serviceRole(QStringLiteral("svc-1"), QStringLiteral("alice")),
		ServiceRole::Owner);
	QVERIFY(host->canEditAllRules(QStringLiteral("svc-1"), QStringLiteral("alice")));

	QVERIFY2(host->setServiceRole(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"), ServiceRole::Admin, &error), qPrintable(error));
	QVERIFY2(host->setServiceRole(QStringLiteral("svc-1"),
		QStringLiteral("user:carol"), ServiceRole::Moderator, &error), qPrintable(error));
	QVERIFY2(host->setServiceRole(QStringLiteral("svc-1"),
		QStringLiteral("user:dave"), ServiceRole::Guest, &error), qPrintable(error));

	QCOMPARE(host->serviceRole(QStringLiteral("svc-1"), QStringLiteral("user:bob")),
		ServiceRole::Admin);
	QVERIFY(host->canEditAllRules(QStringLiteral("svc-1"), QStringLiteral("user:bob")));
	QVERIFY(!host->canEditAllRules(QStringLiteral("svc-1"),
		QStringLiteral("user:carol")));
	QVERIFY(host->canModerate(QStringLiteral("svc-1"), QStringLiteral("user:carol")));
	QVERIFY(!host->canModerate(QStringLiteral("svc-1"), QStringLiteral("user:dave")));
	QCOMPARE(storageRaw->roles.value(QStringLiteral("svc-1"))
		.value(QStringLiteral("user:bob")), ServiceRole::Admin);
	QVERIFY(!host->audit(QStringLiteral("svc-1")).isEmpty());

	QVERIFY2(host->setServiceRole(QStringLiteral("svc-1"),
		QStringLiteral("user:bob"), ServiceRole::Moderator, &error), qPrintable(error));
	QVERIFY(!host->canEditAllRules(QStringLiteral("svc-1"),
		QStringLiteral("user:bob")));
}

void TestCollabNetwork::testService_MaxParticipants() {
	auto descriptor = makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice"));
	descriptor.maxParticipants = 2;
	QString error;
	QVERIFY2(descriptor.validate(&error), qPrintable(error));

	descriptor.maxParticipants = 1;
	QVERIFY(!descriptor.validate(&error));
	descriptor.maxParticipants = 65;
	QVERIFY(!descriptor.validate(&error));

	descriptor.maxParticipants = 32;
	const auto decoded = ServiceDescriptor::fromJson(descriptor.toJson(), &error);
	QVERIFY2(decoded, qPrintable(error));
	QCOMPARE(decoded->maxParticipants, quint32(32));
}

void TestCollabNetwork::testInvite_TokenSignAndVerify() {
	const auto keys = Identity::fromMasterSeed(makeSeed(191));
	QVERIFY(keys);
	InvitePayload payload;
	payload.serviceId = QStringLiteral("svc-1");
	payload.role = QStringLiteral("guest");
	payload.jti = QStringLiteral("invite-1");
	payload.issuedAtMs = 1000;
	payload.expiresAtMs = 5000;
	payload.maxUses = 3;

	const QByteArray token = createInviteToken(payload, *keys,
		QStringLiteral("Alice"));
	QVERIFY(!token.isEmpty());
	QString error;
	const auto parsed = parseInviteToken(token, &error);
	QVERIFY2(parsed, qPrintable(error));
	QCOMPARE(parsed->payload.serviceId, QStringLiteral("svc-1"));
	QVERIFY2(verifyInviteToken(*parsed, 2000, &error), qPrintable(error));

	InviteToken tampered = *parsed;
	tampered.payload.role = QStringLiteral("admin");
	QVERIFY(!verifyInviteToken(tampered, 2000, &error));
	QVERIFY(!verifyInviteToken(*parsed, 6000, &error));
}

void TestCollabNetwork::testInvite_RedeemOnce() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 192,
		QStringLiteral("Alice"));
	auto storage = std::make_unique<MemoryStorage>();
	auto* storageRaw = storage.get();
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::move(storage));
	QString error;
	QVERIFY2(host->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));

	const auto keys = Identity::fromMasterSeed(makeSeed(193));
	QVERIFY(keys);
	InvitePayload payload;
	payload.serviceId = QStringLiteral("svc-1");
	payload.role = QStringLiteral("moderator");
	payload.jti = QStringLiteral("invite-redeem-1");
	payload.issuedAtMs = QDateTime::currentMSecsSinceEpoch();
	payload.expiresAtMs = payload.issuedAtMs + 60000;
	payload.maxUses = 1;
	const QByteArray token = createInviteToken(payload, *keys,
		QStringLiteral("Alice"));
	InviteRecord record;
	record.jti = payload.jti;
	record.serviceId = payload.serviceId;
	record.role = payload.role;
	record.issuer = keys->userHash;
	record.issuedAtMs = payload.issuedAtMs;
	record.expiresAtMs = payload.expiresAtMs;
	record.maxUses = 1;
	QVERIFY2(storageRaw->saveInvite(record, &error), qPrintable(error));

	const PeerId peer = QByteArrayLiteral("peer-1");
	QVERIFY2(host->redeemInvite(peer, QString::fromLatin1(token), &error),
		qPrintable(error));
	const QString subject = host->subjectForPeer(peer);
	QCOMPARE(host->serviceRole(QStringLiteral("svc-1"), subject),
		ServiceRole::Moderator);
	QVERIFY(!host->redeemInvite(peer, QString::fromLatin1(token), &error));
}

void TestCollabNetwork::testInvite_NetworkRedeem() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 201,
		QStringLiteral("Alice"), true);
	auto bobNetwork = makeService(bobController, network, 202,
		QStringLiteral("Bob"), true);
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceStorage = std::make_unique<MemoryStorage>();
	auto* storageRaw = aliceStorage.get();
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::move(aliceStorage));
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	const auto keys = Identity::fromMasterSeed(makeSeed(203));
	QVERIFY(keys);
	InvitePayload payload;
	payload.serviceId = QStringLiteral("svc-1");
	payload.role = QStringLiteral("moderator");
	payload.jti = QStringLiteral("network-invite");
	payload.issuedAtMs = QDateTime::currentMSecsSinceEpoch();
	payload.expiresAtMs = payload.issuedAtMs + 60000;
	payload.maxUses = 1;
	const QByteArray token = createInviteToken(payload, *keys,
		QStringLiteral("Alice"));
	InviteRecord record;
	record.jti = payload.jti;
	record.serviceId = payload.serviceId;
	record.role = payload.role;
	record.issuer = keys->userHash;
	record.issuedAtMs = payload.issuedAtMs;
	record.expiresAtMs = payload.expiresAtMs;
	record.maxUses = 1;
	QVERIFY2(storageRaw->saveInvite(record, &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QSignalSpy accepted(bobHost.get(), &CollabHostService::inviteRedeemed);
	QSignalSpy denied(bobHost.get(), &CollabHostService::inviteDenied);
	QVERIFY2(bobHost->sendInvite(alicePeer, QString::fromLatin1(token), &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(accepted.count() >= 1, 3000);
	if (accepted.count() == 0) {
		qWarning() << "invite denied count" << denied.count();
	}
	const QString subject = aliceHost->subjectForPeer(bobPeer);
	QCOMPARE(aliceHost->serviceRole(QStringLiteral("svc-1"), subject),
		ServiceRole::Moderator);
}

void TestCollabNetwork::testTofu_GuestRoomApprove() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 211,
		QStringLiteral("Alice"), true);
	auto bobNetwork = makeService(bobController, network, 212,
		QStringLiteral("Bob"), true);
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice"));
	descriptor.trustMode = ServiceTrustMode::GuestRoom;
	QVERIFY2(aliceHost->createService(descriptor, &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QSignalSpy requested(aliceHost.get(), &CollabHostService::guestRequested);
	QVERIFY(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(requested.count() >= 1, 3000);
	QVERIFY(aliceHost->pendingGuests(QStringLiteral("svc-1")).size() == 1);
	QVERIFY2(aliceHost->approveGuest(QStringLiteral("svc-1"), bobPeer,
		ServiceRole::Member, &error), qPrintable(error));
	QVERIFY(aliceHost->pendingGuests(QStringLiteral("svc-1")).isEmpty());
	QVERIFY(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->isServiceJoined(QStringLiteral("svc-1")), 3000);
}

void TestCollabNetwork::testChat_RelayAndHistory() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 231,
		QStringLiteral("Alice"), true);
	auto bobNetwork = makeService(bobController, network, 232,
		QStringLiteral("Bob"), true);
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(),
		3000);
	QVERIFY(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->isServiceJoined(QStringLiteral("svc-1")), 3000);

	QSignalSpy aliceChat(aliceHost.get(), &CollabHostService::chatMessageReceived);
	QVERIFY2(bobHost->sendChat(QStringLiteral("svc-1"),
		QStringLiteral("from bob"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(aliceChat.count() >= 1, 3000);
	const auto aliceHistory = aliceHost->chatHistory(QStringLiteral("svc-1"));
	QVERIFY(!aliceHistory.isEmpty());
	QCOMPARE(aliceHistory.first().text, QStringLiteral("from bob"));

	QVERIFY2(aliceHost->sendChat(QStringLiteral("svc-1"),
		QStringLiteral("from alice"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobHost->chatHistory(QStringLiteral("svc-1")).isEmpty(),
		3000);
	QCOMPARE(bobHost->chatHistory(QStringLiteral("svc-1")).first().text,
		QStringLiteral("from alice"));
}

void TestCollabNetwork::testBoardReplica_OperationTransport() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 91,
		QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 92,
		QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(
		QStringLiteral("svc-1"), QStringLiteral("alice")), &error),
		qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY2(bobNetwork->connectTo(QHostAddress::LocalHost,
		aliceNetwork->localPort(), QString(), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(
			QStringLiteral("svc-1")).has_value(), 3000);
	QVERIFY2(bobHost->joinService(alicePeer,
		QStringLiteral("svc-1"), QStringLiteral("board-1"), &error),
		qPrintable(error));
	QTest::qWait(300);
	const auto advertised = aliceHost->advertisedCatalog().service(
		QStringLiteral("svc-1"));
	QVERIFY(advertised.has_value());
	QVERIFY(advertised->lobbyParticipants.size() >= 2);

	ReplicaOp received;
	bool gotOperation = false;
	QObject::connect(bobHost.get(), &CollabHostService::replicaOperationReceived,
		[&](const PeerId&, const ReplicaOp& op) {
			received = op;
			gotOperation = true;
		});

	ReplicaOp operation;
	operation.id = QStringLiteral("op-1");
	operation.streamId = QStringLiteral("board:svc-1:board-1");
	operation.type = QStringLiteral("add");
	operation.payload = {
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("secret"), QStringLiteral("top-secret") },
		{ QStringLiteral("item"), QJsonObject{
			{ QStringLiteral("id"), QStringLiteral("card-1") } } },
	};
	int debugEvents = 0;
	QByteArray debugPayload;
	QObject::connect(aliceHost.get(), &CollabHostService::debugEvent,
		[&](const CollabDebugEvent& event) {
			if (event.direction == QStringLiteral("out")) {
				debugEvents++;
				debugPayload = event.payload;
			}
		});
	QVERIFY2(aliceHost->broadcastReplicaOperation(QStringLiteral("svc-1"),
		operation, {}, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(gotOperation, 3000);
	QVERIFY(debugEvents > 0);
	QVERIFY(debugPayload.contains("[secret]"));
	QCOMPARE(received.type, QStringLiteral("add"));
	QCOMPARE(received.streamId, QStringLiteral("board:svc-1:board-1"));
	QCOMPARE(received.payload.value(QStringLiteral("id")).toString(),
		QStringLiteral("card-1"));

	ReplicaOp guestReceived;
	bool gotGuestOperation = false;
	QObject::connect(aliceHost.get(),
		&CollabHostService::replicaOperationReceived,
		[&](const PeerId&, const ReplicaOp& op) {
			guestReceived = op;
			gotGuestOperation = true;
		});
	ReplicaOp guestOperation = operation;
	guestOperation.id = QStringLiteral("op-2");
	guestOperation.type = QStringLiteral("move");
	QVERIFY2(bobHost->broadcastReplicaOperation(QStringLiteral("svc-1"),
		guestOperation, {}, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(gotGuestOperation, 3000);
	QCOMPARE(guestReceived.type, QStringLiteral("move"));
	QCOMPARE(guestReceived.id, QStringLiteral("op-2"));
}

void TestCollabNetwork::testChatStorage_ReloadsAllMessages() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(directory.path()));
	TestController controller;
	const auto global = controller.globalContext();
	auto database = global->createScopedContext(QStringLiteral("database"));
	auto types = database->createScopedContext(QStringLiteral("types"));
	auto chatType = types->createScopedContext(QStringLiteral("collab_chat"));
	chatType->setVariable(QStringLiteral("description"), QStringLiteral("test"));
	chatType->setVariable(QStringLiteral("encrypted"), false);
	chatType->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	chatType->setVariable(QStringLiteral("wal.maxSizeMb"), 20);

	QFile migrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab_chat/"
			"20261220100000-up-Initialize-chat.sql"));
	QVERIFY2(migrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(migrationFile.fileName()));
	QVariantMap migration;
	migration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261220100000));
	migration.insert(QStringLiteral("description"), QStringLiteral("chat"));
	migration.insert(QStringLiteral("up"),
		QString::fromUtf8(migrationFile.readAll()));
	migration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS chat_messages;"));
	chatType->setVariable(QStringLiteral("migrations"), QVariantList{ migration });

	DatabasesService databases(&resources, global);
	const QString path = directory.filePath(QStringLiteral("chat.db"));
	ChatMessage first;
	first.id = QStringLiteral("chat-msg-1");
	first.serviceId = QStringLiteral("chat-1");
	first.author = QStringLiteral("user:alice");
	first.text = QStringLiteral("first");
	first.timestampMs = 1000;
	ChatMessage second = first;
	second.id = QStringLiteral("chat-msg-2");
	second.text = QStringLiteral("second");
	second.timestampMs = 2000;
	ChatMessage third = first;
	third.id = QStringLiteral("chat-msg-3");
	third.text = QStringLiteral("third");
	third.timestampMs = 3000;

	{
		ChatJournal journal(QStringLiteral("chat:chat-1"),
			QStringLiteral("user:alice"),
			std::make_unique<CollabReplicaStorage>(&databases,
				QStringLiteral("collab_chat"), path),
			std::make_unique<CollabReplicaStorage>(&databases,
				QStringLiteral("collab_chat"), path));
		QString error;
		QVERIFY2(journal.append(first, &error), qPrintable(error));
		QVERIFY2(journal.append(second, &error), qPrintable(error));
		QVERIFY2(journal.append(third, &error), qPrintable(error));
		QCOMPARE(journal.history(10).size(), 3);
	}

	ChatJournal restored(QStringLiteral("chat:chat-1"),
		QStringLiteral("user:alice"),
		std::make_unique<CollabReplicaStorage>(&databases,
			QStringLiteral("collab_chat"), path),
		std::make_unique<CollabReplicaStorage>(&databases,
			QStringLiteral("collab_chat"), path));
	QString error;
	QVERIFY2(restored.load(&error), qPrintable(error));
	const auto history = restored.history(10);
	QCOMPARE(history.size(), 3);
	QCOMPARE(history.first().text, QStringLiteral("third"));
	QCOMPARE(history.last().text, QStringLiteral("first"));
	auto* db = databases.connection(QStringLiteral("collab_chat"), path);
	QVERIFY(db);
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT COUNT(*) FROM chat_messages"));
	QVERIFY(reader && reader->next());
	QCOMPARE(reader->value(0).toInt(), 3);
}

void TestCollabNetwork::testBoardCrdt_AppliesOperations() {
	QJsonObject initial;
	initial.insert(QStringLiteral("items"), QJsonArray());
	initial.insert(QStringLiteral("connections"), QJsonArray());
	BoardCrdtState state(initial);

	ReplicaOp add;
	add.type = QStringLiteral("add");
	add.payload = {
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("item"), QJsonObject{
			{ QStringLiteral("id"), QStringLiteral("card-1") },
			{ QStringLiteral("rect"), QJsonObject{
				{ QStringLiteral("x"), 10 }, { QStringLiteral("y"), 20 },
				{ QStringLiteral("width"), 100 },
				{ QStringLiteral("height"), 50 } } },
		} },
	};
	QString error;
	QVERIFY2(state.validate(add, false, &error), qPrintable(error));
	QVERIFY2(state.apply(add, &error), qPrintable(error));
	QCOMPARE(state.snapshot().value(QStringLiteral("items")).toArray().size(), 1);

	ReplicaOp move;
	move.type = QStringLiteral("move");
	move.payload = {
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("rect"), QJsonObject{
			{ QStringLiteral("x"), 40 }, { QStringLiteral("y"), 60 },
			{ QStringLiteral("width"), 100 },
			{ QStringLiteral("height"), 50 } } },
	};
	QVERIFY2(state.apply(move, &error), qPrintable(error));
	QCOMPARE(state.snapshot().value(QStringLiteral("items")).toArray()
		.first().toObject().value(QStringLiteral("rect"))
		.toObject().value(QStringLiteral("x")).toDouble(), 40.0);

	ReplicaOp remove;
	remove.type = QStringLiteral("remove");
	remove.payload = { { QStringLiteral("id"), QStringLiteral("card-1") } };
	QVERIFY2(state.apply(remove, &error), qPrintable(error));
	QVERIFY(state.snapshot().value(QStringLiteral("items")).toArray().isEmpty());
}

void TestCollabNetwork::testBoardCrdt_ConnectionAddIsIdempotent() {
	QJsonObject initial;
	initial.insert(QStringLiteral("items"), QJsonArray());
	initial.insert(QStringLiteral("connections"), QJsonArray());
	BoardCrdtState state(initial);

	QJsonObject connection{
		{ QStringLiteral("id"), QStringLiteral("connection-1") },
		{ QStringLiteral("from"), QStringLiteral("card-1") },
		{ QStringLiteral("to"), QStringLiteral("card-2") },
		{ QStringLiteral("fromHandle"), QStringLiteral("right") },
		{ QStringLiteral("toHandle"), QStringLiteral("left") },
	};
	ReplicaOp add;
	add.type = QStringLiteral("connection-add");
	add.payload = { { QStringLiteral("id"), QStringLiteral("connection-1") },
		{ QStringLiteral("connection"), connection } };
	QString error;
	QVERIFY2(state.apply(add, &error), qPrintable(error));
	QVERIFY2(state.apply(add, &error), qPrintable(error));

	// Повторная операция не должна размножать связь: снимок с дублем id
	// отвергается Board::fromJson, и доска замирает на старом состоянии.
	const QJsonArray connections = state.snapshot()
		.value(QStringLiteral("connections")).toArray();
	QCOMPARE(connections.size(), 1);
	QCOMPARE(connections.first().toObject().value(QStringLiteral("id"))
		.toString(), QStringLiteral("connection-1"));
}

void TestCollabNetwork::testBoardCrdt_OrderChangesZOrder() {
	QJsonObject initial;
	initial.insert(QStringLiteral("items"), QJsonArray());
	initial.insert(QStringLiteral("connections"), QJsonArray());
	BoardCrdtState state(initial);

	QString error;
	for (const QString& id : { QStringLiteral("card-1"),
		QStringLiteral("card-2"), QStringLiteral("card-3") }) {
		ReplicaOp add;
		add.type = QStringLiteral("add");
		add.payload = { { QStringLiteral("id"), id },
			{ QStringLiteral("item"), QJsonObject{ { QStringLiteral("id"), id } } } };
		QVERIFY2(state.apply(add, &error), qPrintable(error));
	}

	const auto order = [&state]() {
		QStringList ids;
		for (const auto& value : state.snapshot()
			.value(QStringLiteral("items")).toArray()) {
			ids.append(value.toObject().value(QStringLiteral("id")).toString());
		}
		return ids;
	};
	const QStringList initialOrder{ QStringLiteral("card-1"),
		QStringLiteral("card-2"), QStringLiteral("card-3") };
	QCOMPARE(order(), initialOrder);

	// Перестановка по z не видна в сравнении элементов по id, поэтому
	// доходит отдельной операцией order, а не пересборкой add.
	ReplicaOp reorder;
	reorder.type = QStringLiteral("order");
	reorder.payload = { { QStringLiteral("ids"), QJsonArray{ QStringLiteral("card-3"),
		QStringLiteral("card-1") } } };
	QVERIFY2(state.validate(reorder, false, &error), qPrintable(error));
	QVERIFY2(state.apply(reorder, &error), qPrintable(error));
	const QStringList reorderedOrder{ QStringLiteral("card-3"),
		QStringLiteral("card-1"), QStringLiteral("card-2") };
	QCOMPARE(order(), reorderedOrder);

	// Пустой список не должен стереть доску.
	reorder.payload = { { QStringLiteral("ids"), QJsonArray{ QStringLiteral("unknown") } } };
	QVERIFY2(state.apply(reorder, &error), qPrintable(error));
	QCOMPARE(order(), reorderedOrder);

	// Операция без списка id не проходит валидацию.
	ReplicaOp broken;
	broken.type = QStringLiteral("order");
	QVERIFY(!state.validate(broken, false, &error));
}

void TestCollabNetwork::testLifecycle_NetworkDestroyedBeforeService() {
	// В ServicesRegistry порядок разрушения не определён: сеть может уйти
	// раньше CollabService. Деструктор не должен обращаться к network.
	auto network = std::make_unique<CollabNetworkService>(nullptr, nullptr);
	auto service = std::make_unique<CollabService>(nullptr, network.get());
	network.reset();
	service.reset();
	QVERIFY(true);
}

void TestCollabNetwork::testE2E_CodecReplayAndTamper() {
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(181));
	const auto bobKeys = Identity::fromMasterSeed(makeSeed(182));
	QVERIFY(aliceKeys && bobKeys);

	IdentityCollabCrypto alice(*aliceKeys);
	IdentityCollabCrypto bob(*bobKeys);
	const QByteArray envelope = CollabE2E::encode(7, QByteArrayLiteral("secret"));
	const QByteArray sealed = alice.seal(bobKeys->boxPublicKey, envelope);
	QVERIFY(!sealed.isEmpty());

	const auto opened = bob.open(aliceKeys->boxPublicKey, sealed);
	QVERIFY(opened);
	quint64 seq = 0;
	const auto body = CollabE2E::decode(*opened, &seq);
	QVERIFY(body);
	QCOMPARE(seq, quint64(7));
	QCOMPARE(*body, QByteArrayLiteral("secret"));

	QByteArray tampered = sealed;
	tampered[tampered.size() - 1] = static_cast<char>(
		tampered.at(tampered.size() - 1) ^ 0x01);
	QVERIFY(!bob.open(aliceKeys->boxPublicKey, tampered));
	const auto otherKeys = Identity::fromMasterSeed(makeSeed(185));
	QVERIFY(otherKeys);
	QVERIFY(!bob.open(otherKeys->boxPublicKey, sealed));

	CollabE2E::ReplayGuard guard;
	QVERIFY(guard.accept(QByteArrayLiteral("peer"), 0, 2));
	QVERIFY(!guard.accept(QByteArrayLiteral("peer"), 0, 2));
	QVERIFY(!guard.accept(QByteArrayLiteral("peer"), 0, 1));
	QVERIFY(guard.accept(QByteArrayLiteral("peer"), 0, 3));
	QVERIFY(guard.accept(QByteArrayLiteral("peer"), 1, 1));
}

void TestCollabNetwork::testE2E_NetworkEncryptsAndDropsPlaintext() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto alice = makeService(aliceController, network, 183, QStringLiteral("Alice"), true);
	auto bob = makeService(bobController, network, 184, QStringLiteral("Bob"), true);
	QVERIFY(alice && bob);
	QString error;
	QVERIFY2(alice->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bob->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bob->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bob->connectTo(QHostAddress::LocalHost, alice->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(alice->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bob->peers().size(), 1, 3000);

	QSignalSpy received(bob.get(), &CollabNetworkService::messageReceived);
	const PeerId bobPeer = bob->localPeerId();
	QVERIFY2(alice->send(bobPeer, 0, QByteArrayLiteral("secret"), &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(received.count() >= 1, 3000);
	const auto args = received.takeFirst();
	QCOMPARE(args.at(2).toByteArray(), QByteArrayLiteral("secret"));

	// Обход E2E через сырой канал не должен доходить до получателя.
	auto* raw = alice->channel(bobPeer, 0);
	QVERIFY(raw);
	QCOMPARE(raw->send(QByteArrayLiteral("plaintext")), SendStatus::Ok);
	QTest::qWait(100);
	QCOMPARE(received.count(), 0);
}

void TestCollabNetwork::testGroup_CodecAndRotation() {
	const QByteArray key = CollabE2E::generateRoomKey();
	QCOMPARE(key.size(), 32);
	const QByteArray sealed = CollabE2E::sealGroup(key, 7, 3, 42,
		QByteArrayLiteral("group-secret"));
	quint64 epoch = 0;
	quint16 channel = 0;
	quint64 seq = 0;
	const auto opened = CollabE2E::openGroup(key, sealed, &epoch, &channel, &seq);
	QVERIFY(opened);
	QCOMPARE(*opened, QByteArrayLiteral("group-secret"));
	QCOMPARE(epoch, quint64(7));
	QCOMPARE(channel, quint16(3));
	QCOMPARE(seq, quint64(42));

	QByteArray tampered = sealed;
	tampered[tampered.size() - 1] = static_cast<char>(
		tampered.at(tampered.size() - 1) ^ 0x01);
	QVERIFY(!CollabE2E::openGroup(key, tampered));
	QVERIFY(!CollabE2E::openGroup(CollabE2E::generateRoomKey(), sealed));

	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 221,
		QStringLiteral("Alice"), true);
	auto bobNetwork = makeService(bobController, network, 222,
		QStringLiteral("Bob"), true);
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(),
		QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(aliceNetwork->groupEpoch() >= 1, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(bobNetwork->groupEpoch() == aliceNetwork->groupEpoch(),
		3000);
	QVERIFY(aliceNetwork->isGroupKeyAuthority());

	QSignalSpy received(bobNetwork.get(), &CollabNetworkService::messageReceived);
	QVERIFY2(aliceNetwork->send(bobNetwork->localPeerId(), 0,
		QByteArrayLiteral("group-message"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(received.count() >= 1, 3000);
	QCOMPARE(received.takeFirst().at(2).toByteArray(),
		QByteArrayLiteral("group-message"));

	const quint64 epochBefore = aliceNetwork->groupEpoch();
	TestController carolController;
	auto carolNetwork = makeService(carolController, network, 223,
		QStringLiteral("Carol"), true);
	QVERIFY(carolNetwork);
	QVERIFY2(carolNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!carolNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(carolNetwork->connectTo(QHostAddress::LocalHost,
		aliceNetwork->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 2, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(aliceNetwork->groupEpoch() > epochBefore, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobNetwork->groupEpoch() == aliceNetwork->groupEpoch(), 3000);
}

void TestCollabNetwork::testStorage_RoundTrip() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(directory.path()));
	TestController controller;
	const auto global = controller.globalContext();
	auto database = global->createScopedContext(QStringLiteral("database"));
	auto types = database->createScopedContext(QStringLiteral("types"));
	auto collabType = types->createScopedContext(QStringLiteral("collab"));
	collabType->setVariable(QStringLiteral("description"), QStringLiteral("test"));
	collabType->setVariable(QStringLiteral("encrypted"), false);
	collabType->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	collabType->setVariable(QStringLiteral("wal.maxSizeMb"), 20);

	QFile migrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(migrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(migrationFile.fileName()));
	const QString upSql = QString::fromUtf8(migrationFile.readAll());
	QVariantMap migration;
	migration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261215100000));
	migration.insert(QStringLiteral("description"), QStringLiteral("test"));
	migration.insert(QStringLiteral("up"), upSql);
	migration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_services;"));
	QFile rolesMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(rolesMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(rolesMigrationFile.fileName()));
	QVariantMap roleMigration;
	roleMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216120000));
	roleMigration.insert(QStringLiteral("description"), QStringLiteral("roles"));
	roleMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(rolesMigrationFile.readAll()));
	roleMigration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_roles;"));
	QFile participantsMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(participantsMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(participantsMigrationFile.fileName()));
	QVariantMap participantsMigration;
	participantsMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216130000));
	participantsMigration.insert(QStringLiteral("description"),
		QStringLiteral("participants"));
	participantsMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(participantsMigrationFile.readAll()));
	participantsMigration.insert(QStringLiteral("down"),
		QStringLiteral("ALTER TABLE collab_services DROP COLUMN max_participants;"));
	QFile auditMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(auditMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(auditMigrationFile.fileName()));
	QVariantMap auditMigration;
	auditMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216140000));
	auditMigration.insert(QStringLiteral("description"), QStringLiteral("audit"));
	auditMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(auditMigrationFile.readAll()));
	auditMigration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_audit;"));
	QFile invitesMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(invitesMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(invitesMigrationFile.fileName()));
	QVariantMap invitesMigration;
	invitesMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216150000));
	invitesMigration.insert(QStringLiteral("description"), QStringLiteral("invites"));
	invitesMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(invitesMigrationFile.readAll()));
	invitesMigration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_invites;"));
	QFile trustMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(trustMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(trustMigrationFile.fileName()));
	QVariantMap trustMigration;
	trustMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216160000));
	trustMigration.insert(QStringLiteral("description"), QStringLiteral("trust"));
	trustMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(trustMigrationFile.readAll()));
	trustMigration.insert(QStringLiteral("down"),
		QStringLiteral("ALTER TABLE collab_services DROP COLUMN trust_mode;"));
	QFile chatMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(chatMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(chatMigrationFile.fileName()));
	QVariantMap chatMigration;
	chatMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216170000));
	chatMigration.insert(QStringLiteral("description"), QStringLiteral("chat"));
	chatMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(chatMigrationFile.readAll()));
	chatMigration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_chat;"));
	QFile lobbyMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261218200000-up-Initialize-collab.sql"));
	QVERIFY2(lobbyMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(lobbyMigrationFile.fileName()));
	QVariantMap lobbyMigration;
	lobbyMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261216180000));
	lobbyMigration.insert(QStringLiteral("description"), QStringLiteral("lobby"));
	lobbyMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(lobbyMigrationFile.readAll()));
	lobbyMigration.insert(QStringLiteral("down"),
		QStringLiteral("ALTER TABLE collab_services DROP COLUMN visible_in_lobby;"));
	collabType->setVariable(QStringLiteral("migrations"),
		QVariantList{ migration, roleMigration, participantsMigration, auditMigration,
			invitesMigration, trustMigration, chatMigration, lobbyMigration });

	DatabasesService databases(&resources, global);
	CollabStorage storage(&databases);
	QString error;
	QVector<ServiceDescriptor> loaded;
	QVERIFY2(storage.loadServices(&loaded, &error), qPrintable(error));
	QVERIFY(loaded.isEmpty());

	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice"));
	descriptor.authority.epoch = 3;
	descriptor.maxParticipants = 32;
	descriptor.trustMode = ServiceTrustMode::Approval;
	descriptor.visibleInLobby = false;
	descriptor.authority.successors = {
		QStringLiteral("bob"), QStringLiteral("carol") };
	QVERIFY2(storage.saveService(descriptor, &error), qPrintable(error));
	QVERIFY2(storage.loadServices(&loaded, &error), qPrintable(error));
	QCOMPARE(loaded.size(), 1);
	QCOMPARE(loaded.first().toJson(), descriptor.toJson());

	AccessPolicy policy;
	AccessRule rule;
	rule.subject = QStringLiteral("all");
	rule.scope = QStringLiteral("service");
	rule.key = QStringLiteral("board.card.content.edit");
	rule.value = QStringLiteral("allow");
	QVERIFY2(policy.setRule(rule,
		DocumentRights::declarationsFor(QStringLiteral("collab-whiteboard")), &error),
		qPrintable(error));
	policy.setRevision(5);
	QVERIFY2(storage.saveAccessPolicy(QStringLiteral("svc-1"), policy, &error),
		qPrintable(error));
	AccessPolicy loadedPolicy;
	QVERIFY2(storage.loadAccessPolicy(QStringLiteral("svc-1"), &loadedPolicy, &error),
		qPrintable(error));
	QCOMPARE(loadedPolicy.toJson(), policy.toJson());

	QVERIFY2(storage.saveAlias(QStringLiteral("peer:abcd"), QStringLiteral("Шеф"), &error),
		qPrintable(error));
	QHash<QString, QString> aliases;
	QVERIFY2(storage.loadAliases(&aliases, &error), qPrintable(error));
	QCOMPARE(aliases.value(QStringLiteral("peer:abcd")), QStringLiteral("Шеф"));
	QVERIFY2(storage.removeAlias(QStringLiteral("peer:abcd"), &error), qPrintable(error));
	QVERIFY2(storage.loadAliases(&aliases, &error), qPrintable(error));
	QVERIFY(aliases.isEmpty());

	QVERIFY2(storage.saveRole(QStringLiteral("svc-1"), QStringLiteral("user:bob"),
		ServiceRole::Moderator, &error), qPrintable(error));
	QHash<QString, ServiceRole> roles;
	QVERIFY2(storage.loadRoles(QStringLiteral("svc-1"), &roles, &error),
		qPrintable(error));
	QCOMPARE(roles.value(QStringLiteral("user:bob")), ServiceRole::Moderator);
	QVERIFY2(storage.removeRole(QStringLiteral("svc-1"), QStringLiteral("user:bob"),
		&error), qPrintable(error));
	QVERIFY2(storage.loadRoles(QStringLiteral("svc-1"), &roles, &error),
		qPrintable(error));
	QVERIFY(roles.isEmpty());

	AuditEntry auditEntry;
	auditEntry.serviceId = QStringLiteral("svc-1");
	auditEntry.actor = QStringLiteral("user:alice");
	auditEntry.action = QStringLiteral("role.set");
	auditEntry.target = QStringLiteral("user:bob");
	auditEntry.details = QStringLiteral("moderator");
	auditEntry.timestampMs = 123456;
	QVERIFY2(storage.appendAudit(auditEntry, &error), qPrintable(error));
	QVector<AuditEntry> audit;
	QVERIFY2(storage.loadAudit(QStringLiteral("svc-1"), 10, &audit, &error),
		qPrintable(error));
	QCOMPARE(audit.size(), 1);
	QCOMPARE(audit.first().action, QStringLiteral("role.set"));

	InviteRecord invite;
	invite.jti = QStringLiteral("invite-1");
	invite.serviceId = QStringLiteral("svc-1");
	invite.role = QStringLiteral("guest");
	invite.issuer = QStringLiteral("alice");
	invite.issuedAtMs = 1000;
	invite.expiresAtMs = 2000;
	invite.maxUses = 1;
	QVERIFY2(storage.saveInvite(invite, &error), qPrintable(error));
	QVector<InviteRecord> invites;
	QVERIFY2(storage.loadInvites(QStringLiteral("svc-1"), &invites, &error),
		qPrintable(error));
	QCOMPARE(invites.size(), 1);
	QVERIFY2(storage.revokeInvite(QStringLiteral("invite-1"), &error),
		qPrintable(error));
	QVERIFY2(storage.loadInvites(QStringLiteral("svc-1"), &invites, &error),
		qPrintable(error));
	QVERIFY(invites.first().revoked);

	QVERIFY2(storage.removeService(QStringLiteral("svc-1"), &error), qPrintable(error));
	QVERIFY2(storage.loadServices(&loaded, &error), qPrintable(error));
	QVERIFY(loaded.isEmpty());
}

void TestCollabNetwork::testStorage_PlaintextMigration() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QString path = directory.filePath(QStringLiteral("collab.db"));
	{
		SQLiteConnection legacy;
		QVERIFY(legacy.open(QStringLiteral("file=%1;").arg(path)));
		QVERIFY(legacy.execute(QStringLiteral(
			"CREATE TABLE legacy_data (id INTEGER PRIMARY KEY, value TEXT);"
			"INSERT INTO legacy_data(value) VALUES ('kept');")));
	}

	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(directory.path()));
	TestController controller;
	const auto global = controller.globalContext();
	auto database = global->createScopedContext(QStringLiteral("database"));
	auto types = database->createScopedContext(QStringLiteral("types"));
	auto collabType = types->createScopedContext(QStringLiteral("collab"));
	collabType->setVariable(QStringLiteral("description"), QStringLiteral("test"));
	collabType->setVariable(QStringLiteral("encrypted"), true);
	collabType->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	collabType->setVariable(QStringLiteral("wal.maxSizeMb"), 20);
	collabType->setVariable(QStringLiteral("migrations"), QVariantList{});

	DatabasesService databases(&resources, global);
	databases.setEncryptionKey(QByteArray(32, 0x42));
	CollabStorage storage(&databases);

	QFile encrypted(path);
	QVERIFY(encrypted.open(QIODevice::ReadOnly));
	QVERIFY(!encrypted.read(16).startsWith("SQLite format 3"));
	encrypted.close();
	QVERIFY(QFileInfo::exists(path + QStringLiteral(".plain.bak")));
}

void TestCollabNetwork::testChatTheme_CardLinesAndFill() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	const QString path = directory.filePath(QStringLiteral("chat.yaml"));

	// Тема задаёт карточки по сторонам: у тела только нижняя линия пунктиром,
	// у шапки своя заливка и своя толщина разделителя.
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
	file.write(R"(chat:
  cards:
    bubble:
      filled: true
      ownBackground: "#202830"
      otherBackground: "#181818"
      borders:
        top: false
        bottom: { enabled: true, color: "#445566", width: 2, style: dash }
        left: false
        right: { enabled: true, color: "accent", width: 3 }
    header:
      filled: true
      background: "#101010"
      borders:
        bottom: { enabled: true, color: "#556677", width: 1, style: dot }
)");
	file.close();

	const ChatTheme theme = ChatTheme::loadFromFile(path);

	// Заливка: собственный цвет своего сообщения важнее общего.
	const Feed::CardStyle own = theme.bubbleStyle(true);
	QCOMPARE(own.background, QColor(QStringLiteral("#202830")));
	QCOMPARE(theme.bubbleStyle(false).background,
		QColor(QStringLiteral("#181818")));

	// Выключенная сторона не рисуется, включённая берёт свой стиль линии.
	QVERIFY(!own.top.isVisible());
	QVERIFY(!own.left.isVisible());
	QVERIFY(own.bottom.isVisible());
	QCOMPARE(own.bottom.width, 2);
	QCOMPARE(own.bottom.pen, Qt::DashLine);
	QCOMPARE(own.bottom.color, QColor(QStringLiteral("#445566")));

	// Цвет `accent` у стороны — цвет участника, а не фиксированный цвет.
	const QColor accent(QStringLiteral("#00ff00"));
	QVERIFY(own.right.isVisible());
	QCOMPARE(own.right.width, 3);
	QCOMPARE(own.right.color, theme.accent);
	QCOMPARE(theme.headerStyle(accent).left.color, accent);

	// Шапка: своя заливка и точечный разделитель снизу.
	const Feed::CardStyle header = theme.headerStyle(accent);
	QCOMPARE(header.background, QColor(QStringLiteral("#101010")));
	QCOMPARE(header.bottom.pen, Qt::DotLine);
	QCOMPARE(header.bottom.color, QColor(QStringLiteral("#556677")));

	// Старые плоские ключи продолжают работать: незаданная сторона берёт
	// цвет и толщину рамки темы.
	ChatTheme legacy;
	legacy.bubbleBorder = QColor(QStringLiteral("#3c3c3c"));
	legacy.bubbleBorderWidth = 1;
	legacy.bubbleFilled = true;
	legacy.ownBubble = QColor(QStringLiteral("#2d3743"));
	const Feed::CardStyle plain = legacy.bubbleStyle(true);
	QCOMPARE(plain.background, legacy.ownBubble);
	QVERIFY(plain.top.isVisible());
	QCOMPARE(plain.top.pen, Qt::SolidLine);
	QCOMPARE(plain.top.color, legacy.bubbleBorder);

	// Поставляемая тема читается без ошибок: секция `cards` в ней есть, и
	// полоса участника берёт акцент, а не жёсткий цвет.
	const QString shipped = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/assets/themes/dark/chat.yaml");
	QVERIFY2(QFileInfo::exists(shipped), qPrintable(shipped));
	const ChatTheme dark = ChatTheme::loadFromFile(shipped);
	QVERIFY(dark.bubble.fillSet);
	QVERIFY(dark.header.fillSet);
	const Feed::CardStyle darkHeader = dark.headerStyle(accent);
	QCOMPARE(darkHeader.left.color, accent);
	QVERIFY(darkHeader.left.width > 0);
	QVERIFY(dark.bubbleStyle(true).bottom.isVisible());
}

QTEST_MAIN(TestCollabNetwork)
#include "test_collab_network.moc"
