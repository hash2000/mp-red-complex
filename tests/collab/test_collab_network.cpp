#include <QtTest/QtTest>

#include "Libs/ChatWidgets/chat_theme.h"
#include "Libs/ChatWidgets/chat_input.h"
#include "Libs/ChatWidgets/chat_widget.h"
#include "Content/CollabModule/widgets/collab_chat_widget.h"
#include "Libs/ChatWidgets/collab_chat_message.h"
#include "Libs/ChatWidgets/chat_feed_view.h"
#include "Libs/DocumentsUI/ui/doc_area.h"
#include "Libs/Feed/feed/feed_blocks/feed_attachment_group_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_file_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_image_block_widget.h"
#include "Libs/Feed/model/feed_model.h"
#include "Libs/Feed/feed/feed_blocks/feed_sticker_block_widget.h"
#include "Content/CollabModule/storage/collab_media_store.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Libs/CollabNet/collab_options.h"
#include "Content/CollabModule/documents/sticker_pack_document.h"
#include "Content/CollabModule/documents/sticker_pack_document/new_sticker_pack_dialog.h"
#include "Content/CollabModule/documents/sticker_pack_document/rename_sticker_dialog.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"
#include "Libs/Engine/scripting/system_options/system_options_store.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/EngineAbstractions/scripting/parser/markdown/markdown.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/Collab/collab_channels.h"
#include "Content/CollabModule/commands/collab_network_command.h"
#include "Content/CollabModule/commands/collab_authority_command.h"
#include "Content/CollabModule/commands/collab_service_command.h"
#include "Content/CollabModule/documents/collab_network_document.h"
#include "Content/CollabModule/documents/collab_lobby_document.h"
#include "Content/CollabModule/documents/collab_chat_document.h"
#include "Content/CollabModule/documents/collab_whiteboard_document.h"
#include "Content/CollabModule/documents/collab_invites_document.h"
#include "Content/CollabModule/widgets/collab_invites_widget.h"
#include "Content/CollabModule/documents/collab_invites_document.h"
#include "Content/CollabModule/widgets/collab_invites_widget.h"
#include "Content/CollabModule/widgets/collab_network_widget.h"
#include "Content/CollabModule/widgets/collab_presence_overlay.h"
#include "Libs/Collab/board/board_messages.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/view/board_view.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/commands/widget_zone_command.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
#include "Content/CollabModule/widgets/collab_audit_widget.h"
#include "Content/CollabModule/widgets/collab_devtools_widget.h"
#include "Content/ChatClientModule/session/chat_client_session.h"
#include <QSpinBox>
#include <QCryptographicHash>
#include <QStandardPaths>
#include <QNetworkInterface>
#include "Libs/Collab/e2e/collab_e2e.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Collab/chat/chat_journal.h"
#include "Libs/Collab/board/board_crdt_state.h"
#include "Content/CollabModule/storage/collab_replica_storage.h"
#include "Content/CollabModule/storage/i_collab_storage.h"
#include "Content/CollabModule/storage/collab_storage.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Collab/access/document_rights.h"
#include "Content/CollabModule/commands/collab_diagnostics_command.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Collab/authority/authority_election.h"
#include "Libs/Collab/authority/authority_voter.h"
#include "Libs/Collab/authority/authority_util.h"
#include "Libs/Collab/authority/authority_messages.h"
#include "Libs/Collab/authority/authority_state.h"
#include "Libs/Collab/board/board_replica.h"
#include "Libs/Collab/collab_messages.h"
#include "Libs/Collab/fanout/fanout_messages.h"
#include "Libs/Collab/fanout/fanout_router.h"
#include "Libs/Collab/room/collab_room_core.h"
#include "Libs/Collab/room/i_collab_room_store.h"
#include "Libs/Collab/catalog/catalog_messages.h"
#include "Libs/Collab/access/access_messages.h"
#include "Libs/Collab/board/board_messages.h"
#include "Libs/CollabRoomStore/sqlcipher_room_store.h"
#include <QProcess>
#include "Libs/Collab/collab_presence.h"
#include "Libs/Collab/invite/invite_token.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Collab/locks/lock_messages.h"
#include "Libs/Collab/locks/lock_registry.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Identity/identity.h"
#include "Libs/Collab/text_replica.h"
#include "Libs/Collab/whiteboard_replica.h"
#include "Libs/Net/loopback/loopback_network.h"
#include "Libs/Net/loopback/loopback_transport.h"
#include "Libs/Net/gns/gns_peer_transport.h"
#include "Libs/Net/i_peer_channel.h"
#include "Libs/Resources/resources.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QShortcut>
#include <QMenu>
#include <QMimeData>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QGroupBox>
#include <QTreeWidget>
#include <QTableWidget>
#include <QUrl>
#include <QUdpSocket>
#include <QNetworkDatagram>
#include <QtEndian>

#include <cstring>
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

class NetworkCommandRegistry : public ServicesRegistry {
public:
	template<typename T>
	void put(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

class NetworkCommandController final : public TestController {
public:
	explicit NetworkCommandController(ServicesRegistry* services)
		: servicesRegistry(services) {
	}

	ServicesRegistry* services() const override {
		return servicesRegistry;
	}

private:
	ServicesRegistry* servicesRegistry = nullptr;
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
		InviteUse use;
		use.jti = jti;
		use.subject = subject;
		use.usedAtMs = nowMs;
		usesLog.append(use);
		return true;
	}
	QHash<QString, AuthorityVoteRecord> votes;
	QHash<QString, StandbySnapshotRecord> standbySnapshots;

	bool saveAuthorityVote(const AuthorityVoteRecord& vote, QString*) override {
		votes.insert(vote.serviceId, vote);
		return true;
	}
	bool loadAuthorityVote(const QString& serviceId,
		AuthorityVoteRecord* vote, QString*) const override {
		if (!votes.contains(serviceId) || !vote) {
			return false;
		}
		*vote = votes.value(serviceId);
		return true;
	}
	bool saveStandbySnapshot(const StandbySnapshotRecord& snapshot, QString*) override {
		standbySnapshots.insert(snapshot.serviceId, snapshot);
		return true;
	}
	bool loadStandbySnapshot(const QString& serviceId,
		StandbySnapshotRecord* snapshot, QString*) const override {
		if (!standbySnapshots.contains(serviceId) || !snapshot) {
			return false;
		}
		*snapshot = standbySnapshots.value(serviceId);
		return true;
	}
	bool removeStandbySnapshot(const QString& serviceId, QString*) override {
		standbySnapshots.remove(serviceId);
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
	QVector<InviteUse> usesLog;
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
	const QString id = QString::fromLatin1(normalizePeerId(peerId));
	for (const auto& presence : list) {
		if (presence.peerId == id) {
			return presence;
		}
	}
	return std::nullopt;
}

std::unique_ptr<CollabNetworkService> makeService(CommandController& controller,
	LoopbackNetwork& network, quint8 seedStart, const QString& name,
	bool e2e = false, bool lanDiscovery = true, quint32 maxPeers = 16) {
	// В loopback-тестах порт узла берём случайным, чтобы два узла не
	// занимали один и тот же номер; автообнаружение явно задано фикстурой.
	controller.globalContext()->setVariable(QStringLiteral("collab.listenPort"), 0);
	controller.globalContext()->setVariable(QStringLiteral("collab.discovery"),
		lanDiscovery);

	const auto keys = Identity::fromMasterSeed(makeSeed(seedStart));
	if (!keys) {
		return nullptr;
	}

	auto configFactory = [keys = *keys, name, e2e, maxPeers](TransportConfig& config,
		QString* error) {
		Q_UNUSED(error);
		config = TransportConfig{};
		config.appId = QByteArrayLiteral("redcomplex.tools");
		config.displayName = name;
		config.appVersion = QStringLiteral("test");
		config.maxPeers = maxPeers;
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
			{ 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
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

std::unique_ptr<CollabNetworkService> makeGnsService(
	TestController& controller, quint8 seedStart, const QString& name) {
	controller.globalContext()->setVariable(QStringLiteral("collab.listenPort"), 0);
	controller.globalContext()->setVariable(QStringLiteral("collab.discovery"), false);
	const auto keys = Identity::fromMasterSeed(makeSeed(seedStart));
	if (!keys) {
		return nullptr;
	}
	auto configFactory = [keys = *keys, name](TransportConfig& config,
		QString* error) {
		Q_UNUSED(error);
		config = TransportConfig{};
		config.appId = QByteArrayLiteral("redcomplex.tools");
		config.displayName = name;
		config.appVersion = QStringLiteral("test");
		config.lanDiscovery = false;
		config.discoveryAnnounce = false;
		config.features = { QStringLiteral("doc.text"), QStringLiteral("doc.chat"),
			QStringLiteral("media.assets"), QStringLiteral("collab.e2e.v1") };
		config.identity = Identity::createCard(keys, name);
		config.signTranscript = [keys](const QByteArray& transcript) {
			return Identity::sign(keys, transcript);
		};
		config.channels = {
			{ 0, QStringLiteral("control"), Reliability::ReliableOrdered, 64 * 1024 },
			{ 1, QStringLiteral("document"), Reliability::ReliableOrdered, 256 * 1024 },
			{ 2, QStringLiteral("assets"), Reliability::Reliable, 64 * 1024 },
			{ 7, QStringLiteral("presence"), Reliability::Unreliable, 16 * 1024 },
		};
		return true;
	};
	return std::make_unique<CollabNetworkService>(
		controller.globalContext(),
		[]() -> std::unique_ptr<IPeerTransport> {
			return std::make_unique<GnsPeerTransport>();
		}, configFactory, std::make_shared<IdentityCollabCrypto>(*keys));
}

std::shared_ptr<CommandContext> addDbTypeToScope(
	const std::shared_ptr<CommandContext>& types, const QString& typeName,
	const QString& upRel, const QString& downRel, bool encrypted) {
	if (!types) {
		return nullptr;
	}
	auto type = types->createScopedContext(typeName);
	type->setVariable(QStringLiteral("description"), QStringLiteral("test"));
	type->setVariable(QStringLiteral("encrypted"), encrypted);
	type->setVariable(QStringLiteral("wal.checkInterval"), 60000);
	type->setVariable(QStringLiteral("wal.maxSizeMb"), 20);

	Q_UNUSED(upRel);
	Q_UNUSED(downRel);
	const QString migDir = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/") + typeName;
	const QStringList upFiles = QDir(migDir).entryList(
		QStringList{ QStringLiteral("*-up-*.sql") }, QDir::Files, QDir::Name);
	QVariantList migrations;
	for (const QString& upName : upFiles) {
		const QString versionStr = upName.section(QLatin1Char('-'), 0, 0);
		bool ok = false;
		const qint64 version = versionStr.toLongLong(&ok);
		if (!ok) {
			continue;
		}
		QFile upFile(migDir + QLatin1Char('/') + upName);
		QFile downFile(migDir + QLatin1Char('/') + versionStr
			+ QStringLiteral("-down.sql"));
		if (!upFile.open(QIODevice::ReadOnly | QIODevice::Text)
			|| !downFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
			return nullptr;
		}
		QVariantMap migration;
		migration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(version));
		migration.insert(QStringLiteral("description"), upName);
		migration.insert(QStringLiteral("up"), QString::fromUtf8(upFile.readAll()));
		migration.insert(QStringLiteral("down"), QString::fromUtf8(downFile.readAll()));
		migrations.append(migration);
	}
	if (migrations.isEmpty()) {
		return nullptr;
	}
	type->setVariable(QStringLiteral("migrations"), migrations);
	return type;
}

std::shared_ptr<CommandContext> makeTypesScope(
	const std::shared_ptr<CommandContext>& global) {
	auto db = global->createScopedContext(QStringLiteral("database"));
	return db->createScopedContext(QStringLiteral("types"));
}

QByteArray makePngBytes(const QColor& color, int width = 40, int height = 32) {
	QImage image(width, height, QImage::Format_ARGB32);
	image.fill(color);
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return bytes;
}

class RoomUiController final : public DocumentsUiController {
public:
	RoomUiController() : DocumentsUiController(nullptr, nullptr), processor(nullptr) {
		processor.registerCommand(std::make_unique<WidgetZoneCommand>(
			QStringLiteral("documents"), MainWindow::WidgetKind::Document));
	}

	CommandProcessor* commandProcessor() const override {
		return const_cast<CommandProcessor*>(&processor);
	}
	ServicesRegistry* services() const override {
		return nullptr;
	}

private:
	void initContext() override {
	}

	CommandProcessor processor;
};

void registerRoomFactories(DocumentsUiController& controller,
	CollabHostService* host) {
	auto* registry = controller.widgets();
	registry->registerFactory({ QStringLiteral("Content.Collab.CollabChatDocument"),
		QStringLiteral("collab-chat"), false, QStringLiteral("Чат") },
		[host](const QString&, const WidgetBuildHandler& h) -> QWidget* {
			const QString serviceId = h.context
				? h.context->variable(QStringLiteral("collab.service")).toString()
				: QString();
			const QString chatId = h.context
				? h.context->variable(QStringLiteral("chat.id"), h.name).toString()
				: h.name;
			return new CollabChatDocument(host, chatId, serviceId, nullptr, h.parent);
		});
	registry->registerFactory({
		QStringLiteral("Content.Collab.CollabWhiteboardDocument"),
		QStringLiteral("collab-whiteboard"), false, QStringLiteral("Доска") },
		[host](const QString&, const WidgetBuildHandler& h) -> QWidget* {
			const QString serviceId = h.context
				? h.context->variable(QStringLiteral("collab.service")).toString()
				: QString();
			const QString documentId = h.context
				? h.context->variable(QStringLiteral("collab.document"), h.name).toString()
				: h.name;
			return new CollabWhiteboardDocument(nullptr, nullptr, nullptr, h.parent,
				host, serviceId, documentId);
		});
	registry->registerFactory({ QStringLiteral("Content.Collab.CollabInvitesDocument"),
		QStringLiteral("collab-invites"), true, QStringLiteral("Приглашения") },
		[host](const QString&, const WidgetBuildHandler& h) -> QWidget* {
			return new CollabInvitesDocument(host, h.parent);
		});
}

DocumentWidget* openLobbyOnWindow(MainWindow& window, CollabHostService* host,
	const QString& id) {
	return qobject_cast<DocumentWidget*>(window.createWidget(id,
		MainWindow::WidgetKind::Document, QStringLiteral("Лобби"), QString(),
		[host]() -> QWidget* { return new CollabLobbyDocument(host, nullptr); },
		QString(), QStringLiteral("collab-lobby")));
}

bool clickLobbyEnter(QWidget* lobbyDocument, const QString& serviceId) {
	auto* tree = lobbyDocument
		? lobbyDocument->findChild<QTreeWidget*>(QStringLiteral("CollabLobbyTree"))
		: nullptr;
	if (!tree) {
		return false;
	}
	for (int i = 0; i < tree->topLevelItemCount(); ++i) {
		auto* item = tree->topLevelItem(i);
		if (item && item->data(0, Qt::UserRole).toString() == serviceId) {
			auto* button = qobject_cast<QToolButton*>(tree->itemWidget(item, 1));
			if (!button || !button->isEnabled()) {
				return false;
			}
			button->click();
			return true;
		}
	}
	return false;
}

ServiceDescriptor makeRoomDescriptor(const QString& id, const QString& name,
	const QString& documentId, const QString& documentClass,
	const QString& storageRef = QString()) {
	auto descriptor = makeServiceDescriptor(id, QStringLiteral("alice"));
	descriptor.name = name;
	descriptor.document.id = documentId;
	descriptor.document.documentClass = documentClass;
	descriptor.document.title = name;
	if (!storageRef.isEmpty()) {
		descriptor.document.storageKind = QStringLiteral("file");
		descriptor.document.storageRef = storageRef;
	}
	return descriptor;
}

} // namespace

class TestCollabNetwork : public QObject {
	Q_OBJECT

private slots:
	void testNetwork_DisabledByDefault();
	void testNetwork_SavedEnabledDoesNotStart();
	void testNetwork_DiscoversAndConnects();
	void testNetwork_DiscoveryDisabledByDefaultAndIndependent();
	void testNetwork_DiscoveryWidgetDocumentCommandAndStore();
	void testNetwork_NatOptionsEnvelopeAndCommand();
	void testPeerId_NormalizeCanonicalForm();
	void testDocuments_SharedTitleOwnerLobbyAndRename();
	void testDocuments_SharedTitleGuestRemoteCatalog();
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
	void testAuthority_VoterSingleVoteAndTranscripts();
	void testAuthority_ThreeNodeAutoFailoverAndRejoin();
	void testAuthority_NoQuorumAndForgedMessages();
	void testAuthority_HotColdStandbyConsentModes();
	void testAuthority_TransferAndHandbackTwoPhase();
	void testFanout_RouterTopologyConsentAndDedupe();
	void testFanout_ExtraAadAndFrameCodec();
	void testFanout_RelayTreeNetworkDeliveryRebindAndSecurity();
	void testRoomCore_SharedAclChatAndInMemoryStore();
	void testRoomStore_SqlCipherPersistenceAndWrongKey();
	void testRoomServer_ProcessEndToEndAndRestart();
	void testRoomServer_PasswordStatusAndHeadless();
	void testRoomHost_InProcessTcpTlsClientsSyncAuditAndRestart();
	void testRoomHost_LanIpPinIgnoresSanMismatchAndRejectsWrongPin();
	void testRoomHost_NetworkWidgetTabLayoutAndControls();
	void testRoomHost_LobbyGuestApproveAndPerServiceAcl();
	void testNetwork_GnsServiceDiscoveryAndNearbyList();
	void testServiceJoinCommandByAddressAndPeerHex();
	void testDiagnostics_CollabSummaryJsonAndMetrics();
	void testPresence_Load16NodesLiveLoopback();


	void testBoardReplica_Lww();
	void testBoard_ServiceSync();
	void testBoardRights_AdministratorsAndCards();
	void testBoardRights_ItemPathsProjectionAndRevocation();
	void testBoardRights_ReadOnlyBoardViewAndLivePresence();
	void testRoles_CapabilitiesAndPersistence();
	void testService_MaxParticipants();
	void testInvite_TokenSignAndVerify();
	void testInvite_RedeemOnce();
	void testInvite_NetworkRedeem();
	void testInvite_StatusPriorityAndStorageMigration();
	void testInvite_HostSignalsAndWidgetTable();
	void testInvite_SingletonDocumentAndThemeAndTags();
	void testInvite_AsyncAcceptTargetsAddressWithoutBlocking();
	void testTofu_GuestRoomApprove();
	void testChat_RelayAndHistory();
	void testChatJournal_EditDeleteAndAuthorConflict();
	void testChatJournal_LocalDbTamperHealedByAuthor();
	void testChat_EditDeleteNetworkSync();
	void testChatWidget_OwnMessageContextMenuAndEdit();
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
	void testMediaStore_QuotasDedupAndOptions();
	void testStickers_PackCrudZipAndDocument();
	void testStickers_PersistenceAcrossRestart();
	void testStickers_RibbonSelectionKeysAndOpenDatabase();
	void testStickers_UnencryptedMediaMigrationAndRename();
	void testChat_StickerImmediateSendAndHistoryBlock();
	void testStickers_SelfContainedAndDownloadsPack();
	void testStickers_NetworkDeliveryToDownloads();
	void testChatInput_MediaPasteDragDropAndPicker();
	void testChatInput_AttachmentAreaAndArbitraryFiles();
	void testChat_DropFilesEverywhereAndSendAllAsGroup();
	void testChatMedia_JoinReceivesJpgAndPngIntoGroup();
	void testPresence_GnsUnreliableChannelDelivery();
	void testChatMedia_NetworkChunksAndHashVerification();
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

void TestCollabNetwork::testNetwork_DiscoveryDisabledByDefaultAndIndependent() {
	SystemOptionsRegistry registry;
	registerCollabSystemOptions(registry);
	const auto option = registry.option(QStringLiteral("collab.discovery"));
	QVERIFY(option.has_value());
	QCOMPARE(option->defaultValue.toBool(), false);
	{
		TestController freshController;
		registry.applyDefaults(*freshController.globalContext());
		QVERIFY(!freshController.globalContext()
			->variable(QStringLiteral("collab.discovery")).toBool());
	}

	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto alice = makeService(aliceController, network, 53, QStringLiteral("Alice"),
		false, false);
	auto bob = makeService(bobController, network, 54, QStringLiteral("Bob"),
		false, false);
	QVERIFY(alice && bob);
	QVERIFY(!alice->isDiscoveryEnabled());
	QVERIFY(!bob->isDiscoveryEnabled());

	aliceController.globalContext()->setVariable(QStringLiteral("collab.server"), true);
	QString error;
	QVERIFY2(alice->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bob->setEnabled(true, &error), qPrintable(error));
	QVERIFY(!alice->isDiscoveryEnabled());
	QVERIFY(!bob->isDiscoveryEnabled());
	QVERIFY(alice->discoveredPeers().isEmpty());
	QVERIFY(bob->discoveredPeers().isEmpty());

	// Ручное подключение по адресу работает при выключенном автообнаружении.
	QVERIFY2(bob->connectTo(QHostAddress::LocalHost, alice->localPort(), QString(),
		&error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(bob->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(alice->peers().size(), 1, 3000);
	QVERIFY(!bob->isDiscoveryEnabled());
	QVERIFY(bob->discoveredPeers().isEmpty());

	// Живое включение не перезапускает транспорт и не рвёт существующую сессию.
	const quint16 bobPortBefore = bob->localPort();
	QVERIFY2(bob->setDiscoveryEnabled(true, &error), qPrintable(error));
	QVERIFY(bob->isDiscoveryEnabled());
	QVERIFY(!bob->discoveredPeers().isEmpty());
	QCOMPARE(bob->localPort(), bobPortBefore);
	QCOMPARE(bob->peers().size(), 1);

	// Прямая запись системного параметра в глобальный контекст тоже применяется.
	bobController.globalContext()->setVariable(QStringLiteral("collab.discovery"), false);
	QVERIFY(!bob->isDiscoveryEnabled());
	QVERIFY(bob->discoveredPeers().isEmpty());
	QCOMPARE(bob->peers().size(), 1);

	aliceController.globalContext()->setVariable(QStringLiteral("collab.discovery"), true);
	QVERIFY(alice->isDiscoveryEnabled());
	QVERIFY(!alice->discoveredPeers().isEmpty());
	aliceController.globalContext()->setVariable(QStringLiteral("collab.discovery"), false);
	QVERIFY(!alice->isDiscoveryEnabled());
	QVERIFY(alice->discoveredPeers().isEmpty());
	QCOMPARE(alice->peers().size(), 1);
}

void TestCollabNetwork::testNetwork_DiscoveryWidgetDocumentCommandAndStore() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.profiles.current"),
		QDir(dir.path()));

	SystemOptionsRegistry registry;
	registerCollabSystemOptions(registry);
	TestController storeController;
	registry.applyDefaults(*storeController.globalContext());
	QVERIFY(SystemOptionsStore::save(resources, registry,
		*storeController.globalContext()));
	storeController.globalContext()->setVariable(
		QStringLiteral("collab.discovery"), true);
	QVERIFY(SystemOptionsStore::load(resources, registry,
		*storeController.globalContext()));
	QVERIFY(!storeController.globalContext()
		->variable(QStringLiteral("collab.discovery")).toBool());

	LoopbackNetwork network;
	TestController controller;
	auto service = makeService(controller, network, 55, QStringLiteral("Widget"),
		false, false);
	QVERIFY(service);
	QString error;
	QVERIFY2(service->setEnabled(true, &error), qPrintable(error));

	CollabNetworkWidget widget(service.get(), nullptr);
	auto* check = widget.findChild<QCheckBox*>(
		QStringLiteral("CollabNetworkDiscoveryCheck"));
	QVERIFY(check != nullptr);
	QVERIFY(!check->isChecked());

	CollabNetworkDocument document(service.get(), nullptr);
	document.setContext(controller.globalContext()
		->createScopedContext(QStringLiteral("netdoc")));
	QVERIFY(!document.context()->variable(QStringLiteral("network.discovery")).toBool());

	check->click();
	QVERIFY(check->isChecked());
	QVERIFY(service->isDiscoveryEnabled());
	QCOMPARE(document.context()->variable(QStringLiteral("network.discovery")).toBool(),
		true);

	service->setDiscoveryEnabled(false, &error);
	QVERIFY(!check->isChecked());
	QVERIFY(!document.context()->variable(QStringLiteral("network.discovery")).toBool());

	LoopbackNetwork commandNetwork;
	NetworkCommandRegistry commandRegistry;
	NetworkCommandController commandController(&commandRegistry);
	auto commandNetworkService = makeService(commandController, commandNetwork, 56,
		QStringLiteral("Cmd"), false, false);
	QVERIFY(commandNetworkService);
	CollabNetworkService* rawService = commandNetworkService.get();
	commandRegistry.put(std::move(commandNetworkService));
	QVERIFY2(rawService->setEnabled(true, &error), qPrintable(error));

	CollabNetworkCommand command;
	auto commandContext = std::make_shared<CommandContext>(&commandController,
		commandController.globalContext(), QStringLiteral("cmd"));
	commandContext->setVariable(QStringLiteral("action"), QStringLiteral("discovery"));
	commandContext->setVariable(QStringLiteral("value"), QStringLiteral("true"));
	QVERIFY(command.execute(commandContext));
	QVERIFY(rawService->isDiscoveryEnabled());
	QVERIFY(rawService->isNetworkEnabled());

	commandContext->setVariable(QStringLiteral("value"), QStringLiteral("false"));
	QVERIFY(command.execute(commandContext));
	QVERIFY(!rawService->isDiscoveryEnabled());

	commandContext->setVariable(QStringLiteral("value"), QStringLiteral("bad"));
	QVERIFY(!command.execute(commandContext));
}

void TestCollabNetwork::testNetwork_NatOptionsEnvelopeAndCommand() {
	SystemOptionsRegistry registry;
	registerCollabSystemOptions(registry);
	const auto natOption = registry.option(QStringLiteral("collab.natMode"));
	QVERIFY(natOption.has_value());
	QCOMPARE(natOption->defaultValue.toString(), QStringLiteral("off"));
	const auto stunOption = registry.option(QStringLiteral("collab.stunServers"));
	QVERIFY(stunOption.has_value());
	QVERIFY(stunOption->defaultValue.toString().isEmpty());

	TestController optionController;
	registry.applyDefaults(*optionController.globalContext());
	QCOMPARE(optionController.globalContext()
		->variable(QStringLiteral("collab.natMode")).toString(), QStringLiteral("off"));
	QVERIFY(optionController.globalContext()
		->variable(QStringLiteral("collab.stunServers")).toString().isEmpty());
	const auto externalOption = registry.option(QStringLiteral("collab.externalAddress"));
	QVERIFY(externalOption.has_value());
	QVERIFY(externalOption->defaultValue.toString().isEmpty());

	P2PSignalMessage signal;
	signal.from = QByteArrayLiteral("00112233445566778899aabbccddeeff");
	signal.to = QByteArrayLiteral("ffeeddccbbaa99887766554433221100");
	signal.ttl = 3;
	signal.data = QByteArrayLiteral("ice-candidate-packet");
	QString error;
	const auto decoded = P2PSignalEnvelope::decode(
		P2PSignalEnvelope::encode(signal), &error);
	QVERIFY2(decoded.has_value(), qPrintable(error));
	QCOMPARE(decoded->from, signal.from);
	QCOMPARE(decoded->to, signal.to);
	QCOMPARE(decoded->ttl, signal.ttl);
	QCOMPARE(decoded->data, signal.data);
	QVERIFY(!P2PSignalEnvelope::decode(
		QByteArrayLiteral("{\"type\":\"other\",\"v\":1}"), &error).has_value());
	P2PSignalMessage bad = signal;
	bad.ttl = 17;
	QVERIFY(!P2PSignalEnvelope::decode(P2PSignalEnvelope::encode(bad), &error).has_value());
	bad = signal;
	bad.to = QByteArrayLiteral("zz");
	QVERIFY(!P2PSignalEnvelope::decode(P2PSignalEnvelope::encode(bad), &error).has_value());

	LoopbackNetwork network;
	LoopbackNetwork otherNetwork;
	NetworkCommandRegistry commandRegistry;
	NetworkCommandController commandController(&commandRegistry);
	auto service = makeService(commandController, network, 57, QStringLiteral("NatSvc"),
		false, false);
	auto peerService = makeService(commandController, otherNetwork, 58,
		QStringLiteral("NatPeer"), false, false);
	QVERIFY(service && peerService);
	CollabNetworkService* rawService = service.get();
	commandRegistry.put(std::move(service));

	QCOMPARE(rawService->natMode(), QStringLiteral("off"));
	QVERIFY(!rawService->natMapping().mapped);
	QVERIFY(rawService->externalEndpointText().isEmpty());
	QVERIFY(!rawService->setNatMode(QStringLiteral("bogus"), &error));
	QVERIFY(!error.isEmpty());

	// Режим auto при выключенной сети меняет параметр без запуска реального маппера.
	QVERIFY2(rawService->setNatMode(QStringLiteral("auto"), &error), qPrintable(error));
	QVERIFY(!rawService->natMapping().mapped);
	QVERIFY2(rawService->setNatMode(QStringLiteral("off"), &error), qPrintable(error));

	CollabNetworkWidget widget(rawService, nullptr);
	auto* natCombo = widget.findChild<QComboBox*>(
		QStringLiteral("CollabNetworkNatMode"));
	QVERIFY(natCombo != nullptr);
	QCOMPARE(natCombo->currentData().toString(), QStringLiteral("off"));
	auto* natStatus = widget.findChild<QLabel*>(
		QStringLiteral("CollabNetworkNatStatus"));
	QVERIFY(natStatus != nullptr);
	QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("CollabNetworkManualCode"))
		!= nullptr);

	CollabNetworkCommand command;
	auto commandContext = std::make_shared<CommandContext>(&commandController,
		commandController.globalContext(), QStringLiteral("natcmd"));
	commandContext->setVariable(QStringLiteral("action"), QStringLiteral("nat"));
	QVERIFY(command.execute(commandContext));

	commandContext->setVariable(QStringLiteral("mode"), QStringLiteral("invalid"));
	QVERIFY(!command.execute(commandContext));

	commandContext->setVariable(QStringLiteral("mode"), QStringLiteral("off"));
	QVERIFY(command.execute(commandContext));
	QCOMPARE(rawService->natMode(), QStringLiteral("off"));

	QVERIFY2(rawService->setManualExternalAddress(QStringLiteral("203.0.113.10:45000"), &error),
		qPrintable(error));
	QCOMPARE(rawService->manualExternalAddress(), QStringLiteral("203.0.113.10:45000"));
	QCOMPARE(rawService->externalEndpointText(), QStringLiteral("203.0.113.10:45000"));
	QVERIFY(rawService->natStatusText().contains(QStringLiteral("вручную")));
	QVERIFY(!rawService->setManualExternalAddress(QStringLiteral("no-port"), &error));
	QCOMPARE(rawService->manualExternalAddress(), QStringLiteral("203.0.113.10:45000"));

	widget.refresh();
	auto* manualEdit = widget.findChild<QLineEdit*>(
		QStringLiteral("CollabManualExternalAddress"));
	auto* applyManualButton = widget.findChild<QPushButton*>(
		QStringLiteral("CollabManualExternalApply"));
	auto* copyEndpointButton = widget.findChild<QPushButton*>(
		QStringLiteral("CollabNetworkNatCopyEndpoint"));
	QVERIFY(manualEdit && applyManualButton && copyEndpointButton);
	QCOMPARE(manualEdit->text(), QStringLiteral("203.0.113.10:45000"));
	QVERIFY(copyEndpointButton->isEnabled());

	manualEdit->setText(QStringLiteral("[2001:db8::1]:45001"));
	applyManualButton->click();
	QCOMPARE(rawService->manualExternalAddress(), QStringLiteral("[2001:db8::1]:45001"));

	commandContext->setVariable(QStringLiteral("external"), QStringLiteral("198.51.100.20:32100"));
	QVERIFY(command.execute(commandContext));
	QCOMPARE(rawService->externalEndpointText(), QStringLiteral("198.51.100.20:32100"));
	commandContext->setVariable(QStringLiteral("external"), QString());
	QVERIFY(command.execute(commandContext));
	QVERIFY(rawService->manualExternalAddress().isEmpty());

	// Ручной сброс + живой STUN из collab.stunServers (через фейковый локальный STUN).
	QVERIFY2(rawService->setManualExternalAddress(QString(), &error), qPrintable(error));
	QVERIFY(!widget.findChild<QPushButton*>(QStringLiteral("CollabNetworkNatCopyEndpoint"))->isEnabled());

	QUdpSocket fakeStun;
	QVERIFY(fakeStun.bind(QHostAddress::LocalHost, 0));
	connect(&fakeStun, &QUdpSocket::readyRead, &fakeStun, [&] {
		while (fakeStun.hasPendingDatagrams()) {
			const QNetworkDatagram datagram = fakeStun.receiveDatagram();
			const QByteArray req = datagram.data();
			if (req.size() < 20) {
				continue;
			}
			QByteArray packet(32, '\0');
			uchar* ptr = reinterpret_cast<uchar*>(packet.data());
			qToBigEndian<quint16>(0x0101, ptr);
			qToBigEndian<quint16>(12, ptr + 2);
			qToBigEndian<quint32>(0x2112a442u, ptr + 4);
			std::memcpy(ptr + 8, req.mid(8, 12).constData(), 12);
			qToBigEndian<quint16>(0x0020, ptr + 20);
			qToBigEndian<quint16>(8, ptr + 22);
			ptr[25] = 1;
			qToBigEndian<quint16>(static_cast<quint16>(33445 ^ 0x2112), ptr + 26);
			const quint32 ipHost = QHostAddress(QStringLiteral("203.0.113.150")).toIPv4Address();
			qToBigEndian<quint32>(ipHost ^ 0x2112a442u, ptr + 28);
			fakeStun.writeDatagram(packet, datagram.senderAddress(), datagram.senderPort());
		}
	});
	commandController.globalContext()->setVariable(QStringLiteral("collab.stunServers"),
		QStringLiteral("127.0.0.1:%1").arg(fakeStun.localPort()));
	QTRY_VERIFY_WITH_TIMEOUT(rawService->stunObservation().valid, 3000);
	QCOMPARE(rawService->externalEndpointText(), QStringLiteral("203.0.113.150:33445"));
	widget.refresh();
	QVERIFY(widget.findChild<QPushButton*>(QStringLiteral("CollabNetworkNatCopyEndpoint"))->isEnabled());
	commandController.globalContext()->setVariable(QStringLiteral("collab.stunServers"), QString());
	QVERIFY(!rawService->stunObservation().valid);

	QVERIFY(!rawService->connectP2P(QStringLiteral("short"), &error));
	QVERIFY(!rawService->connectP2P(QStringLiteral("00112233445566778899aabbccddeeff"),
		&error));

	LoopbackNetwork directNetwork;
	auto alice = makeService(optionController, directNetwork, 59,
		QStringLiteral("DirectA"), false, false);
	TestController peerController;
	auto bob = makeService(peerController, directNetwork, 60,
		QStringLiteral("DirectB"), false, false);
	QVERIFY(alice && bob);
	QVERIFY2(alice->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bob->connectTo(QStringLiteral("127.0.0.1:%1").arg(alice->localPort()),
		QString(), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(bob->peers().size(), 1, 3000);
}

void TestCollabNetwork::testPeerId_NormalizeCanonicalForm() {
	const QByteArray canonical("0123456789abcdef0123456789abcdef");
	QCOMPARE(normalizePeerId(canonical), canonical);
	QCOMPARE(normalizePeerId(canonical.toUpper()), canonical);
	QCOMPARE(normalizePeerId(canonical.toHex()), canonical);
	QVERIFY(normalizePeerId(QByteArray("short")).isEmpty());
	QVERIFY(normalizePeerId(QByteArray(32, 'z')).isEmpty());
	QCOMPARE(peerIdFromHexString(QString::fromLatin1(canonical)), canonical);
}

void TestCollabNetwork::testDocuments_SharedTitleOwnerLobbyAndRename() {
	QTemporaryDir chatDir;
	QVERIFY(chatDir.isValid());

	RoomUiController controller;
	LoopbackNetwork network;
	auto networkService = makeService(controller, network, 101, QStringLiteral("Owner"));
	QVERIFY(networkService);
	CollabHostService host(networkService.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(host.createService(makeRoomDescriptor(QStringLiteral("svc-board"),
		QStringLiteral("Доска релиза Альфа"), QStringLiteral("board-1"),
		QStringLiteral("Content.Collab.CollabWhiteboardDocument")), &error),
		qPrintable(error));
	QVERIFY2(host.createService(makeRoomDescriptor(QStringLiteral("svc-chat"),
		QStringLiteral("Чат команды Альфа"), QStringLiteral("chat-1"),
		QStringLiteral("Content.Collab.CollabChatDocument"),
		chatDir.filePath(QStringLiteral("chat-1.db"))), &error), qPrintable(error));

	MainWindow window(controller.globalContext(), nullptr, false);
	controller.setMainWindow(&window);
	window.resize(1000, 700);
	registerRoomFactories(controller, &host);

	auto* lobbyDoc = openLobbyOnWindow(window, &host, QStringLiteral("owner-lobby"));
	QVERIFY(lobbyDoc);
	QVERIFY(clickLobbyEnter(lobbyDoc, QStringLiteral("svc-chat")));
	QVERIFY(clickLobbyEnter(lobbyDoc, QStringLiteral("svc-board")));

	auto* chatDoc = qobject_cast<CollabChatDocument*>(
		window.document(QStringLiteral("svc-chat-doc-chat-1")));
	auto* boardDoc = qobject_cast<CollabWhiteboardDocument*>(
		window.document(QStringLiteral("svc-board-doc-board-1")));
	QVERIFY(chatDoc != nullptr);
	QVERIFY(boardDoc != nullptr);

	QTRY_COMPARE_WITH_TIMEOUT(chatDoc->title(),
		QStringLiteral("Чат команды Альфа"), 2000);
	QCOMPARE(chatDoc->tabTitle(), QStringLiteral("Чат команды Альфа"));
	QCOMPARE(window.widgetTitle(QStringLiteral("svc-chat-doc-chat-1")),
		QStringLiteral("Чат команды Альфа"));
	QCOMPARE(chatDoc->context()->variable(QStringLiteral("title")).toString(),
		QStringLiteral("Чат команды Альфа"));
	auto* channelLabel = chatDoc->findChild<QLabel*>(QStringLiteral("CollabChatChannel"));
	QVERIFY(channelLabel != nullptr);
	QTRY_COMPARE(channelLabel->text(), QStringLiteral("Чат команды Альфа"));

	QTRY_COMPARE_WITH_TIMEOUT(boardDoc->title(),
		QStringLiteral("Доска релиза Альфа"), 2000);
	QCOMPARE(boardDoc->context()->variable(QStringLiteral("location")).toString(),
		QStringLiteral("Доска релиза Альфа"));
	QVERIFY(!boardDoc->isModified());

	// Путь открытия из карточки сервиса (target по полному имени класса).
	QVERIFY(controller.execute(QStringLiteral(
		"documents action=create, target=Content.Collab.CollabChatDocument,"
		" id=via-service-card, collab.service=svc-chat, chat.id=chat-1")));
	auto* cardChatDoc = qobject_cast<CollabChatDocument*>(
		window.document(QStringLiteral("via-service-card")));
	QVERIFY(cardChatDoc != nullptr);
	QTRY_COMPARE_WITH_TIMEOUT(cardChatDoc->title(),
		QStringLiteral("Чат команды Альфа"), 2000);

	// Переименование сервиса меняет вкладку и шапку чата, но не другие сервисы.
	auto renamed = host.service(QStringLiteral("svc-chat")).value();
	renamed.name = QStringLiteral("Чат команды Бета");
	QVERIFY2(host.updateService(renamed, &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(chatDoc->title(),
		QStringLiteral("Чат команды Бета"), 2000);
	QTRY_COMPARE(channelLabel->text(), QStringLiteral("Чат команды Бета"));
	QCOMPARE(boardDoc->title(), QStringLiteral("Доска релиза Альфа"));
	QCOMPARE(window.size(), QSize(1000, 700));

	controller.setMainWindow(nullptr);
}

void TestCollabNetwork::testDocuments_SharedTitleGuestRemoteCatalog() {
	QTemporaryDir chatDir;
	QVERIFY(chatDir.isValid());

	LoopbackNetwork network;
	TestController aliceController;
	auto aliceNet = makeService(aliceController, network, 103, QStringLiteral("Server"),
		false, false);
	QVERIFY(aliceNet);
	CollabHostService aliceHost(aliceNet.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost.createService(makeRoomDescriptor(
		QStringLiteral("svc-remote-chat"), QStringLiteral("Серверный чат планов"),
		QStringLiteral("chat-1"), QStringLiteral("Content.Collab.CollabChatDocument"),
		chatDir.filePath(QStringLiteral("server-chat.db"))), &error), qPrintable(error));
	QVERIFY2(aliceHost.createService(makeRoomDescriptor(
		QStringLiteral("svc-remote-board"), QStringLiteral("Серверная доска проектов"),
		QStringLiteral("board-1"),
		QStringLiteral("Content.Collab.CollabWhiteboardDocument")), &error),
		qPrintable(error));

	RoomUiController bobController;
	auto bobNet = makeService(bobController, network, 104, QStringLiteral("Guest"),
		false, false);
	QVERIFY(bobNet);
	CollabHostService bobHost(bobNet.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QVERIFY2(aliceNet->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNet->setEnabled(true, &error), qPrintable(error));
	QVERIFY(!aliceNet->isDiscoveryEnabled());
	QVERIFY(!bobNet->isDiscoveryEnabled());
	QVERIFY2(bobNet->connectTo(QHostAddress::LocalHost, aliceNet->localPort(),
		QString(), &error), qPrintable(error));

	const PeerId alicePeer = aliceNet->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost.remoteCatalog(alicePeer).has_value()
		&& bobHost.remoteCatalog(alicePeer)->service(QStringLiteral("svc-remote-chat")).has_value()
		&& bobHost.remoteCatalog(alicePeer)->service(QStringLiteral("svc-remote-board")).has_value(),
		3000);

	MainWindow window(bobController.globalContext(), nullptr, false);
	bobController.setMainWindow(&window);
	window.resize(1000, 700);
	registerRoomFactories(bobController, &bobHost);

	auto* lobbyDoc = openLobbyOnWindow(window, &bobHost, QStringLiteral("guest-lobby"));
	QVERIFY(lobbyDoc);
	QVERIFY(clickLobbyEnter(lobbyDoc, QStringLiteral("svc-remote-chat")));
	QVERIFY(clickLobbyEnter(lobbyDoc, QStringLiteral("svc-remote-board")));

	auto* chatDoc = qobject_cast<CollabChatDocument*>(
		window.document(QStringLiteral("svc-remote-chat-doc-chat-1")));
	auto* boardDoc = qobject_cast<CollabWhiteboardDocument*>(
		window.document(QStringLiteral("svc-remote-board-doc-board-1")));
	QVERIFY(chatDoc != nullptr);
	QVERIFY(boardDoc != nullptr);
	QVERIFY(bobHost.isServiceJoined(QStringLiteral("svc-remote-chat")));
	QVERIFY(bobHost.isServiceJoined(QStringLiteral("svc-remote-board")));

	QTRY_COMPARE_WITH_TIMEOUT(chatDoc->title(),
		QStringLiteral("Серверный чат планов"), 3000);
	QCOMPARE(window.widgetTitle(QStringLiteral("svc-remote-chat-doc-chat-1")),
		QStringLiteral("Серверный чат планов"));
	auto* channelLabel = chatDoc->findChild<QLabel*>(QStringLiteral("CollabChatChannel"));
	QVERIFY(channelLabel != nullptr);
	QTRY_COMPARE(channelLabel->text(), QStringLiteral("Серверный чат планов"));

	QTRY_COMPARE_WITH_TIMEOUT(boardDoc->title(),
		QStringLiteral("Серверная доска проектов"), 3000);
	QCOMPARE(boardDoc->context()->variable(QStringLiteral("location")).toString(),
		QStringLiteral("Серверная доска проектов"));

	// Переименование на сервере приходит через catalog-changed в открытые вкладки.
	auto renamedChat = aliceHost.service(QStringLiteral("svc-remote-chat")).value();
	renamedChat.name = QStringLiteral("Чат релиза обновлён");
	QVERIFY2(aliceHost.updateService(renamedChat, &error), qPrintable(error));
	auto renamedBoard = aliceHost.service(QStringLiteral("svc-remote-board")).value();
	renamedBoard.name = QStringLiteral("Доска релиза обновлённая");
	QVERIFY2(aliceHost.updateService(renamedBoard, &error), qPrintable(error));

	QTRY_COMPARE_WITH_TIMEOUT(chatDoc->title(),
		QStringLiteral("Чат релиза обновлён"), 3000);
	QTRY_COMPARE(channelLabel->text(), QStringLiteral("Чат релиза обновлён"));
	QTRY_COMPARE_WITH_TIMEOUT(boardDoc->title(),
		QStringLiteral("Доска релиза обновлённая"), 3000);
	QCOMPARE(boardDoc->context()->variable(QStringLiteral("location")).toString(),
		QStringLiteral("Доска релиза обновлённая"));
	QCOMPARE(window.size(), QSize(1000, 700));

	bobController.setMainWindow(nullptr);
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
	QTest::qWait(150);
	QVERIFY(!bobHost->hasStandbyCopy(QStringLiteral("svc-1")));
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
	QCOMPARE(host->accessDeclarations(QStringLiteral("svc-1")).size(), 14);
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
	AuthorityTimings defaultTimings;
	QCOMPARE(defaultTimings.failureMs, qint64(5000));
	QVERIFY(defaultTimings.failureMs + defaultTimings.electionTimeoutMs + 1000 <= 10000);
	QVERIFY(defaultTimings.suspicionMs < defaultTimings.failureMs);
	AuthorityTimings timings;
	timings.suspicionMs = 6000;
	timings.failureMs = 10000;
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
	timings.coldDelayMs = 5000;
	timings.campaignStaggerMs = 200;

	AuthoritySuccessor hotA;
	hotA.id = QStringLiteral("peer-a");
	hotA.subject = QStringLiteral("user:hash-a");
	hotA.hot = true;
	hotA.priority = 1;
	AuthoritySuccessor hotB = hotA;
	hotB.id = QStringLiteral("peer-b");
	hotB.subject = QStringLiteral("user:hash-b");
	hotB.priority = 0;
	AuthoritySuccessor cold;
	cold.id = QStringLiteral("peer-c");
	cold.subject = QStringLiteral("user:hash-c");
	cold.hot = false;
	cold.priority = 0;
	AuthoritySuccessor offline = hotA;
	offline.id = QStringLiteral("peer-d");
	offline.connected = false;

	const auto ordered = AuthorityElection::orderedCandidates(
		{ cold, offline, hotA, hotB });
	QCOMPARE(ordered.size(), 3);
	QCOMPARE(ordered.first().id, QStringLiteral("peer-b"));
	QVERIFY(ordered.at(1).hot && !ordered.last().hot);
	const qint64 hotDelayFirst = AuthorityElection::priorityBackoffMs(QStringLiteral("peer-b"),
		ordered, 0, timings.campaignStaggerMs, timings.coldDelayMs);
	const qint64 hotDelaySecond = AuthorityElection::priorityBackoffMs(QStringLiteral("peer-a"),
		ordered, 0, timings.campaignStaggerMs, timings.coldDelayMs);
	const qint64 coldDelay = AuthorityElection::priorityBackoffMs(QStringLiteral("peer-c"),
		ordered, 0, timings.campaignStaggerMs, timings.coldDelayMs);
	QCOMPARE(hotDelayFirst, qint64(0));
	QCOMPARE(hotDelaySecond, qint64(200));
	QVERIFY(coldDelay > hotDelaySecond + timings.coldDelayMs);
	QCOMPARE(AuthorityElection::priorityBackoffMs(QStringLiteral("peer-d"), ordered, 0, 200, 5000),
		qint64(-1));

	const QStringList members = { QStringLiteral("peer-a"), QStringLiteral("peer-b"),
		QStringLiteral("peer-c"), QStringLiteral("peer-d") };
	AuthorityElection election(timings);
	QVERIFY(election.startCampaign(QStringLiteral("svc-1"), QStringLiteral("peer-b"),
		members, 4, 0, 0));
	QCOMPARE(election.candidate(), QStringLiteral("peer-b"));
	QCOMPARE(election.epoch(), quint64(5));
	QCOMPARE(election.attempt(), 1);
	QCOMPARE(election.quorumSize(), 3);
	QVERIFY(election.votes().contains(QStringLiteral("peer-b")));
	QVERIFY(!election.onAck(QStringLiteral("peer-c"), 5, election.termNonce(), true, 100));
	QVERIFY(!election.onAck(QStringLiteral("peer-c"), 5, election.termNonce(), true, 101));
	QVERIFY(!election.onAck(QStringLiteral("peer-z"), 5, election.termNonce(), true, 102));
	QVERIFY(!election.onAck(QStringLiteral("peer-a"), 5, QStringLiteral("wrong-nonce"), true, 103));
	QVERIFY(election.onAck(QStringLiteral("peer-a"), 5, election.termNonce(), true, 200));
	QVERIFY(election.isElected());
	QCOMPARE(election.leader(), QStringLiteral("peer-b"));

	AuthorityElection retry(timings);
	QVERIFY(retry.startCampaign(QStringLiteral("svc-2"), QStringLiteral("peer-a"), members, 10, 0, 0));
	QCOMPARE(retry.epoch(), quint64(11));
	retry.tick(2999);
	QCOMPARE(retry.attempt(), 1);
	retry.tick(3000);
	QCOMPARE(retry.attempt(), 2);
	QCOMPARE(retry.epoch(), quint64(12));
	retry.tick(6000);
	QCOMPARE(retry.attempt(), 3);
	QCOMPARE(retry.epoch(), quint64(13));
	retry.tick(9000);
	QVERIFY(retry.isNoQuorum());
	QVERIFY(!retry.isRunning());

	AuthorityElection delayed(timings);
	QVERIFY(delayed.startCampaign(QStringLiteral("svc-3"), QStringLiteral("peer-b"), members, 20, 100, 500));
	QVERIFY(!delayed.isClaimIssued());
	delayed.tick(599);
	QVERIFY(!delayed.isClaimIssued());
	delayed.tick(600);
	QVERIFY(delayed.isClaimIssued());
	QVERIFY(delayed.noteHigherEpochClaim(50, 700));
	QVERIFY(!delayed.isRunning());

	AuthorityElection none(timings);
	QVERIFY(!none.startCampaign(QStringLiteral("svc-4"), QStringLiteral("peer-b"), {}, 0, 0, 0));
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

	const auto offer = AuthorityMessages::decode(
		AuthorityMessages::encodeStandbyOffer(QStringLiteral("svc-1"),
			QStringLiteral("cold"), 5), &error);
	QVERIFY2(offer.has_value(), qPrintable(error));
	QCOMPARE(offer->mode, QStringLiteral("cold"));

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
	const QString aliceLeader = QString::fromLatin1(normalizePeerId(alicePeer));
	const auto aliceKeys = Identity::fromMasterSeed(makeSeed(141));
	QVERIFY(aliceKeys.has_value());
	const auto signedPayload = [&aliceKeys](AuthorityMessage message) {
		const QByteArray sig = Identity::sign(*aliceKeys,
			AuthorityMessages::signatureTranscript(message));
		message.signature = QString::fromLatin1(sig.toHex());
		return AuthorityMessages::encode(message);
	};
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
	const QStringList members = { aliceLeader, QString::fromLatin1(normalizePeerId(bobPeer)) };

	// Поддельный leader в heartbeat не совпадает с отправителем сокета -> отбрасывается.
	const QString fakeLeader = QStringLiteral(
		"ffffffffffffffffffffffffffffffff");
	AuthorityMessage badHb;
	badHb.type = QStringLiteral("authority-heartbeat");
	badHb.service = QStringLiteral("svc-1");
	badHb.leader = fakeLeader;
	badHb.epoch = 10;
	badHb.members = members;
	QCOMPARE(channel->send(signedPayload(badHb)), SendStatus::Ok);
	QTest::qWait(150);
	state = bobHost->authority(QStringLiteral("svc-1"));
	QVERIFY(state);
	QCOMPARE(state->leader(), aliceLeader);

	// Неподписанный authority-changed отклоняется.
	QCOMPARE(channel->send(AuthorityMessages::encodeChanged(
		QStringLiteral("svc-1"), QStringLiteral("user:alice"), fakeLeader, 5, 13,
		QStringLiteral("timeout"))), SendStatus::Ok);
	QTest::qWait(150);
	QCOMPARE(bobHost->authority(QStringLiteral("svc-1"))->epoch(), quint64(0));

	// Валидный подписанный authority-changed от настоящего лидера принимается, устаревший — нет.
	AuthorityMessage changedMsg;
	changedMsg.type = QStringLiteral("authority-changed");
	changedMsg.service = QStringLiteral("svc-1");
	changedMsg.owner = QStringLiteral("user:alice");
	changedMsg.leader = aliceLeader;
	changedMsg.epoch = 2;
	changedMsg.revision = 13;
	changedMsg.reason = QStringLiteral("timeout");
	changedMsg.termNonce = QStringLiteral("term-2");
	QCOMPARE(channel->send(signedPayload(changedMsg)), SendStatus::Ok);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->authority(QStringLiteral("svc-1")).has_value()
		&& bobHost->authority(QStringLiteral("svc-1"))->epoch() == 2, 3000);

	changedMsg.epoch = 1;
	changedMsg.reason = QStringLiteral("stale");
	QCOMPARE(channel->send(signedPayload(changedMsg)), SendStatus::Ok);
	QTest::qWait(150);
	QCOMPARE(bobHost->authority(QStringLiteral("svc-1"))->epoch(), quint64(2));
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
	bobController.globalContext()->setVariable(QStringLiteral("collab.autoStandby"),
		QStringLiteral("always"));
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	// Сначала гость ещё не в successors: копии нет до назначения и предложения.
	QTest::qWait(120);
	QVERIFY(!bobHost->hasStandbyCopy(QStringLiteral("svc-1")));

	const QString bobSubject = bobNetwork->localIdentityCard().userHash.isEmpty()
		? bobHost->subjectForPeer(bobPeer)
		: QStringLiteral("user:") + bobNetwork->localIdentityCard().userHash;
	QVERIFY2(aliceHost->addSuccessor(QStringLiteral("svc-1"), bobSubject, 0, &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->hasStandbyCopy(QStringLiteral("svc-1")), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->standbyPolicy(QStringLiteral("svc-1")).revision() > 0, 3000);

	// В 2-узловом кластере строгий кворум (2) после смерти одного недостижим:
	// автоматические выборы не выбирают одного оставшегося, срабатывает ручной promote.
	QVERIFY2(aliceNetwork->setEnabled(false, &error), qPrintable(error));
	QTest::qWait(400);
	QVERIFY2(bobHost->promoteStandby(QStringLiteral("svc-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		bobHost->authority(QStringLiteral("svc-1")).has_value()
		&& bobHost->authority(QStringLiteral("svc-1"))->leader()
			== QString::fromLatin1(normalizePeerId(bobPeer)), 3000);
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

namespace {

QJsonObject testBoardItemById(const QJsonObject& state, const QString& id) {
	for (const auto& value : state.value(QStringLiteral("items")).toArray()) {
		const QJsonObject item = value.toObject();
		if (item.value(QStringLiteral("id")).toString() == id) {
			return item;
		}
	}
	return {};
}

bool testSendBoardReplicaOp(CollabHostService* host, const PeerId& target,
	const QString& type, const QJsonObject& payload, QString* error) {
	ReplicaOp op;
	op.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	op.streamId = QStringLiteral("board:svc-1");
	op.actor = QStringLiteral("board");
	op.clock = QDateTime::currentMSecsSinceEpoch();
	op.type = type;
	op.payload = payload;
	op.createdAtMs = QDateTime::currentMSecsSinceEpoch();
	return host->sendReplicaOperation(target, op, error);
}

} // namespace

void TestCollabNetwork::testBoardRights_ItemPathsProjectionAndRevocation() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 201, QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 202, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));

	const auto rule = [&](const QString& scope, const QString& key, bool allow) {
		return makeBoolRule(QStringLiteral("all"), scope, key, allow);
	};
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.view"), true), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.title.read"), true), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.content.read"), false), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("item:card-2"), QStringLiteral("board.card.content.read"), true), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.move"), true), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("item:card-1"), QStringLiteral("board.card.move"), false), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.title.edit"), true), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.content.edit"), false), &error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("service"), QStringLiteral("board.card.delete"), false), &error));
	AccessRule createRule = rule(QStringLiteral("service"), QStringLiteral("board.card.create"), true);
	createRule.value = QJsonArray{ QStringLiteral("text"), QStringLiteral("header") };
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"), createRule, &error));

	QJsonObject card1{
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("kind"), QStringLiteral("text") },
		{ QStringLiteral("caption"), QStringLiteral("Title1") },
		{ QStringLiteral("text"), QStringLiteral("SECRET_ALPHA") },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 0 }, { QStringLiteral("y"), 0 },
			{ QStringLiteral("width"), 100 }, { QStringLiteral("height"), 50 } } }
	};
	QJsonObject card2 = card1;
	card2.insert(QStringLiteral("id"), QStringLiteral("card-2"));
	card2.insert(QStringLiteral("caption"), QStringLiteral("Title2"));
	card2.insert(QStringLiteral("text"), QStringLiteral("SECRET_BETA"));
	card2.insert(QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 200 },
		{ QStringLiteral("y"), 0 }, { QStringLiteral("width"), 100 }, { QStringLiteral("height"), 50 } });
	QJsonObject initialState{
		{ QStringLiteral("items"), QJsonArray{ card1, card2 } },
		{ QStringLiteral("connections"), QJsonArray() }
	};
	QVERIFY2(aliceHost->setBoardState(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		initialState, &error), qPrintable(error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(), 3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));

	QTRY_VERIFY_WITH_TIMEOUT(!testBoardItemById(bobHost->boardState(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), QStringLiteral("card-1")).isEmpty(), 3000);
	const QJsonObject bobCard1 = testBoardItemById(bobHost->boardState(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), QStringLiteral("card-1"));
	const QJsonObject bobCard2 = testBoardItemById(bobHost->boardState(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), QStringLiteral("card-2"));
	QVERIFY(!bobCard1.contains(QStringLiteral("text")));
	QVERIFY(bobCard1.value(QStringLiteral("restricted")).toArray().contains(QStringLiteral("content")));
	QCOMPARE(bobCard1.value(QStringLiteral("caption")).toString(), QStringLiteral("Title1"));
	QCOMPARE(bobCard2.value(QStringLiteral("text")).toString(), QStringLiteral("SECRET_BETA"));

	// Проверяем сырой сетевой поток на клиенте: секрет карточки-1 нигде не уходит,
	// а разрешённый контент карточки-2 приходит.
	auto wireBytes = std::make_shared<QByteArray>();
	QObject::connect(bobNetwork.get(), &CollabNetworkService::messageReceived, bobNetwork.get(),
		[wireBytes](const PeerId&, ChannelId, const QByteArray& payload) {
			wireBytes->append(payload);
			wireBytes->append('\n');
		});
	wireBytes->clear();
	QVERIFY(aliceHost->refreshPeerBoardView(bobPeer, QStringLiteral("svc-1"), QStringLiteral("board-1")));
	QTest::qWait(250);
	QVERIFY(!wireBytes->contains("SECRET_ALPHA"));
	QVERIFY(wireBytes->contains("SECRET_BETA"));

	QSignalSpy deniedSpy(bobHost.get(), &CollabHostService::accessDenied);

	// CRDT-путь: move запрещён item-правилом для card-1, но разрешён для card-2.
	QVERIFY(testSendBoardReplicaOp(bobHost.get(), alicePeer, QStringLiteral("move"), {
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 50 }, { QStringLiteral("y"), 0 },
			{ QStringLiteral("width"), 100 }, { QStringLiteral("height"), 50 } } }
	}, &error));
	QTRY_VERIFY_WITH_TIMEOUT(!deniedSpy.isEmpty(), 3000);
	QCOMPARE(deniedSpy.takeFirst().value(1).toString(), QStringLiteral("board.card.move"));
	QCOMPARE(testBoardItemById(aliceHost->boardState(QStringLiteral("svc-1"), QStringLiteral("board-1")),
		QStringLiteral("card-1")).value(QStringLiteral("rect")).toObject()
		.value(QStringLiteral("x")).toInt(), 0);

	QVERIFY(testSendBoardReplicaOp(bobHost.get(), alicePeer, QStringLiteral("move"), {
		{ QStringLiteral("id"), QStringLiteral("card-2") },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 250 }, { QStringLiteral("y"), 0 },
			{ QStringLiteral("width"), 100 }, { QStringLiteral("height"), 50 } } }
	}, &error));
	QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(aliceHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1")), QStringLiteral("card-2")).value(QStringLiteral("rect"))
		.toObject().value(QStringLiteral("x")).toInt() == 250, 3000);

	// title.edit разрешён отдельно от content.edit.
	QJsonObject card2TitleEdit = testBoardItemById(aliceHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1")), QStringLiteral("card-2"));
	card2TitleEdit.insert(QStringLiteral("caption"), QStringLiteral("Новый заголовок"));
	QVERIFY(testSendBoardReplicaOp(bobHost.get(), alicePeer, QStringLiteral("add"), {
		{ QStringLiteral("id"), QStringLiteral("card-2") }, { QStringLiteral("item"), card2TitleEdit }
	}, &error));
	QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(aliceHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1")), QStringLiteral("card-2")).value(QStringLiteral("caption")).toString()
		== QStringLiteral("Новый заголовок"), 3000);

	QJsonObject card2ContentEdit = card2TitleEdit;
	card2ContentEdit.insert(QStringLiteral("text"), QStringLiteral("UNALLOWED_TEXT"));
	QVERIFY(testSendBoardReplicaOp(bobHost.get(), alicePeer, QStringLiteral("add"), {
		{ QStringLiteral("id"), QStringLiteral("card-2") }, { QStringLiteral("item"), card2ContentEdit }
	}, &error));
	QTRY_VERIFY_WITH_TIMEOUT(!deniedSpy.isEmpty(), 3000);
	QCOMPARE(deniedSpy.takeLast().value(1).toString(), QStringLiteral("board.card.content.edit"));
	QCOMPARE(testBoardItemById(aliceHost->boardState(QStringLiteral("svc-1"), QStringLiteral("board-1")),
		QStringLiteral("card-2")).value(QStringLiteral("text")).toString(), QStringLiteral("SECRET_BETA"));

	// Legacy-пути board-upsert и board-remove не обходят права.
	CollabShape shape;
	shape.id = QStringLiteral("legacy-line");
	shape.type = QStringLiteral("rect");
	QVERIFY(bobNetwork->send(alicePeer, kCollabDocumentChannel,
		CollabMessages::encodeBoardUpsert(shape, QStringLiteral("svc-1"), QStringLiteral("board-1"))));
	QTRY_VERIFY_WITH_TIMEOUT(!deniedSpy.isEmpty(), 3000);
	QCOMPARE(deniedSpy.takeLast().value(1).toString(), QStringLiteral("board.card.create"));

	QVERIFY(bobNetwork->send(alicePeer, kCollabDocumentChannel,
		CollabMessages::encodeBoardRemove(QStringLiteral("card-2"), QStringLiteral("svc-1"),
			QStringLiteral("board-1"))));
	QTRY_VERIFY_WITH_TIMEOUT(!deniedSpy.isEmpty(), 3000);
	QCOMPARE(deniedSpy.takeLast().value(1).toString(), QStringLiteral("board.card.delete"));

	// Поддельный board-state от гостя с чужой изменённой карточкой отклоняется.
	QJsonObject forgedState = aliceHost->boardState(QStringLiteral("svc-1"), QStringLiteral("board-1"));
	QJsonArray forgedItems = forgedState.value(QStringLiteral("items")).toArray();
	for (int i = 0; i < forgedItems.size(); ++i) {
		QJsonObject item = forgedItems.at(i).toObject();
		if (item.value(QStringLiteral("id")).toString() == QStringLiteral("card-1")) {
			item.insert(QStringLiteral("text"), QStringLiteral("HACKED_SECRET"));
			forgedItems.replace(i, item);
		}
	}
	forgedState.insert(QStringLiteral("items"), forgedItems);
	QVERIFY(bobNetwork->send(alicePeer, kCollabDocumentChannel, BoardMessages::encodeState(
		QStringLiteral("svc-1"), QStringLiteral("board-1"), 999999, QStringLiteral("forged"), forgedState)));
	QTest::qWait(300);
	const QJsonObject afterForged = aliceHost->boardState(QStringLiteral("svc-1"), QStringLiteral("board-1"));
	QCOMPARE(testBoardItemById(afterForged, QStringLiteral("card-1")).value(QStringLiteral("text")).toString(),
		QStringLiteral("SECRET_ALPHA"));
	QVERIFY(!QJsonDocument(bobHost->boardState(QStringLiteral("svc-1"), QStringLiteral("board-1")))
		.toJson().contains("HACKED_SECRET"));

	// Lock с ключом намерения move для card-1 отклоняется, хотя title.edit разрешён.
	QSignalSpy lockDeniedSpy(bobHost.get(), &CollabHostService::lockDenied);
	const QJsonDocument lockDoc = QJsonDocument::fromJson(LockMessages::encodeRequest(
		QStringLiteral("svc-1"), QStringLiteral("board-1"), QStringLiteral("card-1"), 77));
	QJsonObject lockBody = lockDoc.object();
	lockBody.insert(QStringLiteral("key"), QStringLiteral("board.card.move"));
	QVERIFY(bobNetwork->send(alicePeer, kCollabDocumentChannel,
		QJsonDocument(lockBody).toJson(QJsonDocument::Compact)));
	QTRY_VERIFY_WITH_TIMEOUT(!lockDeniedSpy.isEmpty(), 3000);

	// Отзыв content.read у card-2 очищает уже полученный контент новым снимком.
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("item:card-2"), QStringLiteral("board.card.content.read"), false), &error));
	QTRY_VERIFY_WITH_TIMEOUT(!QJsonDocument(bobHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1"))).toJson().contains("SECRET_BETA"), 3000);
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		rule(QStringLiteral("item:card-2"), QStringLiteral("board.card.content.read"), true), &error));
	QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(bobHost->boardState(QStringLiteral("svc-1"),
		QStringLiteral("board-1")), QStringLiteral("card-2")).value(QStringLiteral("text")).toString()
		== QStringLiteral("SECRET_BETA"), 3000);
}

void TestCollabNetwork::testBoardRights_ReadOnlyBoardViewAndLivePresence() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 211, QStringLiteral("AliceOwner"));
	auto bobNetwork = makeService(bobController, network, 212, QStringLiteral("BobObserver"));
	QVERIFY(aliceNetwork && bobNetwork);
	auto aliceNames = std::make_unique<CollabNamesService>(std::make_unique<MemoryStorage>());
	auto bobNames = std::make_unique<CollabNamesService>(std::make_unique<MemoryStorage>());
	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>(), aliceNames.get());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>(), bobNames.get());

	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.view"), true), &error));

	QJsonObject card1{
		{ QStringLiteral("id"), QStringLiteral("card-1") },
		{ QStringLiteral("kind"), QStringLiteral("text") },
		{ QStringLiteral("text"), QStringLiteral("Visible text") },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 20 }, { QStringLiteral("y"), 20 },
			{ QStringLiteral("width"), 140 }, { QStringLiteral("height"), 80 } } }
	};
	QVERIFY(aliceHost->storeBoardSnapshot(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		QJsonObject{ { QStringLiteral("items"), QJsonArray{ card1 } },
			{ QStringLiteral("connections"), QJsonArray() } }, &error));

	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost, aliceNetwork->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	const PeerId bobPeer = bobNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->remoteCatalog(alicePeer).has_value()
		&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-1")).has_value(), 3000);
	QVERIFY2(bobHost->joinService(alicePeer, QStringLiteral("svc-1"),
		QStringLiteral("board-1"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.view")), 3000);

	CollabWhiteboardDocument aliceDoc(nullptr, nullptr, nullptr, nullptr,
		aliceHost.get(), QStringLiteral("svc-1"), QStringLiteral("board-1"));
	CollabWhiteboardDocument bobDoc(nullptr, nullptr, nullptr, nullptr,
		bobHost.get(), QStringLiteral("svc-1"), QStringLiteral("board-1"));
	aliceDoc.setContext(aliceController.globalContext()->createScopedContext(QStringLiteral("boardA")));
	bobDoc.setContext(bobController.globalContext()->createScopedContext(QStringLiteral("boardB")));
	aliceDoc.show();
	bobDoc.show();

	QTRY_VERIFY_WITH_TIMEOUT(bobDoc.boardView()->isReadOnly(), 3000);
	QVERIFY(!bobDoc.boardView()->testAttribute(Qt::WA_TransparentForMouseEvents));
	QTRY_COMPARE_WITH_TIMEOUT(bobDoc.board()->items().size(), size_t(1), 3000);

	// Наблюдатель может двигать камеру и зумить.
	bobDoc.boardView()->setZoom(1.4);
	QCOMPARE(bobDoc.boardView()->zoom(), 1.4);
	bobDoc.boardView()->setViewState(1.4, QPointF(55.0, -30.0));
	QCOMPARE(bobDoc.boardView()->viewOrigin(), QPointF(55.0, -30.0));

	// Простое выделение наблюдателем не порождает lock-request и отказов блокировки.
	QSignalSpy lockDeniedSpy(bobHost.get(), &CollabHostService::lockDenied);
	auto* selectable = bobDoc.board()->itemById(QStringLiteral("card-1"));
	QVERIFY(selectable != nullptr);
	bobDoc.board()->selectOnly(QList<BoardItem*>{ selectable });
	QTest::qWait(200);
	QCOMPARE(lockDeniedSpy.count(), 0);

	// Оверлей смонтирован на сервисной доске.
	auto* overlay = bobDoc.findChild<CollabPresenceOverlay*>(
		QStringLiteral("CollabPresenceOverlay"));
	QVERIFY(overlay != nullptr);
	QCOMPARE(overlay->serviceId(), QStringLiteral("svc-1"));
	QCOMPARE(overlay->documentId(), QStringLiteral("board-1"));
	QVERIFY(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));

	// Отправка курсора Алисы мышью на её доске -> кадр приходит Бобу без имени в JSON,
	// с каноническим peerId длиной 32.
	auto presenceWire = std::make_shared<QByteArray>();
	QObject::connect(bobNetwork.get(), &CollabNetworkService::messageReceived, bobNetwork.get(),
		[presenceWire](const PeerId&, ChannelId channel, const QByteArray& payload) {
			if (channel == kCollabPresenceChannel) {
				presenceWire->append(payload);
			}
		});
	QMouseEvent moveEvent(QEvent::MouseMove, QPointF(70.0, 45.0), QPointF(70.0, 45.0),
		Qt::NoButton, Qt::NoButton, Qt::NoModifier);
	QApplication::sendEvent(aliceDoc.boardView(), &moveEvent);
	const QString aliceCanonical = QString::fromLatin1(normalizePeerId(alicePeer));
	QTRY_VERIFY_WITH_TIMEOUT(findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer).has_value(), 3000);
	QTest::qWait(200);
	const auto aliceOnBob = findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer);
	QVERIFY(aliceOnBob.has_value());
	QCOMPARE(aliceOnBob->peerId, aliceCanonical);
	QCOMPARE(aliceOnBob->peerId.size(), 32);
	QVERIFY(aliceOnBob->name.isEmpty());
	QVERIFY(presenceWire->contains("boardCursor"));
	QVERIFY(!presenceWire->contains("AliceOwner"));

	// Локальный псевдоним виден только локально, провод остаётся без имени.
	const QString aliceSubject = bobHost->subjectForPeer(normalizePeerId(alicePeer));
	QVERIFY2(bobNames->setAlias(aliceSubject, QStringLiteral("Локальное имя"), &error),
		qPrintable(error));
	QCOMPARE(bobNames->displayName(aliceSubject), QStringLiteral("Локальное имя"));
	QVERIFY(!presenceWire->contains("Локальное имя"));

	// Пир не может нарисовать чужой курсор: кадр от Carol напрямую с полем peer=Алиса
	// записывается под транспортный peer Carol и не затирает курсор Алисы.
	TestController carolController;
	auto carolNetwork = makeService(carolController, network, 213, QStringLiteral("Carol"), false, false);
	QVERIFY(carolNetwork);
	QVERIFY2(carolNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(carolNetwork->connectTo(QHostAddress::LocalHost, bobNetwork->localPort(), QString(), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(carolNetwork->channel(bobPeer, kCollabPresenceChannel) != nullptr, 3000);
	const PeerId carolPeer = carolNetwork->localPeerId();
	CollabPresence spoof;
	spoof.peerId = aliceCanonical;
	spoof.boardCursor = QPointF(777.0, 777.0);
	spoof.seq = 999999;
	auto* carolChannel = carolNetwork->channel(bobPeer, kCollabPresenceChannel);
	QVERIFY(carolChannel != nullptr);
	QCOMPARE(carolChannel->send(CollabMessages::encodePresence(spoof,
		QStringLiteral("svc-1"), QStringLiteral("board-1"))), SendStatus::Ok);
	const QString carolCanonical = QString::fromLatin1(normalizePeerId(carolPeer));
	const auto hasCarolCursor = [&]() {
		for (const auto& p : bobHost->presence(QStringLiteral("svc-1"), QStringLiteral("board-1"))) {
			if (p.peerId == carolCanonical && p.boardCursor == QPointF(777.0, 777.0)) {
				return true;
			}
		}
		return false;
	};
	QTRY_VERIFY_WITH_TIMEOUT(hasCarolCursor(), 3000);
	const auto aliceAfterSpoof = findPresence(bobHost->presence(
		QStringLiteral("svc-1"), QStringLiteral("board-1")), alicePeer);
	QVERIFY(aliceAfterSpoof.has_value());
	QVERIFY(!(aliceAfterSpoof->boardCursor == QPointF(777.0, 777.0)));

	// Отзыв board.view убирает доступ и очищает уже отображаемую доску.
	QVERIFY(aliceHost->setAccessRule(QStringLiteral("svc-1"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.view"), false), &error));
	QTRY_VERIFY_WITH_TIMEOUT(!bobHost->can(QStringLiteral("svc-1"), QStringLiteral("board.view")), 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobDoc.board()->items().size(), size_t(0), 3000);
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

void TestCollabNetwork::testInvite_StatusPriorityAndStorageMigration() {
	const qint64 now = 100000;
	InviteRecord record;
	record.maxUses = 2;
	record.expiresAtMs = now + 10000;
	QCOMPARE(inviteStatus(record, now), InviteStatus::Active);
	QCOMPARE(inviteStatus(record, record.expiresAtMs), InviteStatus::Active);
	record.uses = 2;
	QCOMPARE(inviteStatus(record, now), InviteStatus::Exhausted);
	QCOMPARE(inviteStatus(record, now + 20000), InviteStatus::Exhausted);
	record.revoked = true;
	QCOMPARE(inviteStatus(record, now), InviteStatus::Revoked);
	QCOMPARE(inviteStatus(record, now + 20000), InviteStatus::Revoked);
	record.revoked = false;
	record.uses = 0;
	QCOMPARE(inviteStatus(record, now + 20000), InviteStatus::Expired);
	QVERIFY(!inviteStatusTitle(InviteStatus::Active).isEmpty());
	QVERIFY(!inviteStatusTitle(InviteStatus::Exhausted).isEmpty());
	QVERIFY(!inviteStatusTitle(InviteStatus::Expired).isEmpty());
	QVERIFY(!inviteStatusTitle(InviteStatus::Revoked).isEmpty());
	QCOMPARE(inviteStatusName(InviteStatus::Active), QStringLiteral("active"));

	QTemporaryDir directory;
	QVERIFY(directory.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(directory.path()));
	TestController controller;
	const auto global = controller.globalContext();
	auto types = makeTypesScope(global);
	const auto collabType = addDbTypeToScope(types, QStringLiteral("collab"),
		{}, {}, false);
	QVERIFY(collabType != nullptr);

	DatabasesService databases(&resources, global);
	CollabStorage storage(&databases);
	QString error;

	const qint64 dbNow = QDateTime::currentMSecsSinceEpoch();
	InviteRecord first;
	first.jti = QStringLiteral("jti-first");
	first.serviceId = QStringLiteral("svc-1");
	first.role = QStringLiteral("member");
	first.issuer = QStringLiteral("alice");
	first.issuedAtMs = dbNow - 1000;
	first.expiresAtMs = dbNow + 60000;
	first.maxUses = 2;
	first.token = QStringLiteral("saved-token-1");
	QVERIFY2(storage.saveInvite(first, &error), qPrintable(error));

	InviteRecord second = first;
	second.jti = QStringLiteral("jti-second");
	second.serviceId = QStringLiteral("svc-2");
	second.token = QStringLiteral("saved-token-2");
	second.maxUses = 1;
	QVERIFY2(storage.saveInvite(second, &error), qPrintable(error));

	QVector<InviteRecord> loaded;
	QVERIFY2(storage.loadInvites(QStringLiteral("svc-1"), &loaded, &error), qPrintable(error));
	QCOMPARE(loaded.size(), 1);
	QCOMPARE(loaded.first().token, QStringLiteral("saved-token-1"));

	// Повторное сохранение без токена не стирает уже сохранённый.
	InviteRecord withoutToken = first;
	withoutToken.token.clear();
	QVERIFY2(storage.saveInvite(withoutToken, &error), qPrintable(error));
	QVERIFY2(storage.loadInvites(QStringLiteral("svc-1"), &loaded, &error), qPrintable(error));
	QCOMPARE(loaded.first().token, QStringLiteral("saved-token-1"));

	QVERIFY2(storage.loadInvites(QString(), &loaded, &error), qPrintable(error));
	QCOMPARE(loaded.size(), 2);

	// Два слота расходуются последовательно и фиксируют принявших, третий — отказ.
	QVERIFY2(storage.consumeInvite(first.jti, QStringLiteral("user:bob"),
		QDateTime::currentMSecsSinceEpoch(), &error), qPrintable(error));
	QVERIFY2(storage.consumeInvite(first.jti, QStringLiteral("user:carol"),
		QDateTime::currentMSecsSinceEpoch(), &error), qPrintable(error));
	QVERIFY(!storage.consumeInvite(first.jti, QStringLiteral("user:dave"),
		QDateTime::currentMSecsSinceEpoch(), &error));
	QVERIFY(!error.isEmpty());

	QVector<InviteUse> uses;
	QVERIFY2(storage.loadInviteUses(QStringLiteral("svc-1"), &uses, &error), qPrintable(error));
	QCOMPARE(uses.size(), 2);
	QCOMPARE(uses.first().subject, QStringLiteral("user:bob"));
	QCOMPARE(uses.at(1).subject, QStringLiteral("user:carol"));
	QVERIFY2(storage.loadInviteUses(QString(), &uses, &error), qPrintable(error));
	QCOMPARE(uses.size(), 2);
	QVERIFY2(storage.loadInviteUses(QStringLiteral("svc-2"), &uses, &error), qPrintable(error));
	QVERIFY(uses.isEmpty());
}

void TestCollabNetwork::testInvite_HostSignalsAndWidgetTable() {
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 231, QStringLiteral("Host"));
	auto storage = std::make_unique<MemoryStorage>();
	auto* storageRaw = storage.get();
	CollabHostService host(networkService.get(), nullptr, std::move(storage));

	QString error;
	auto serviceA = makeServiceDescriptor(QStringLiteral("svc-a"), QStringLiteral("alice"));
	serviceA.name = QStringLiteral("Сервис А");
	QVERIFY2(host.createService(serviceA, &error), qPrintable(error));
	auto serviceB = makeServiceDescriptor(QStringLiteral("svc-b"), QStringLiteral("alice"));
	serviceB.name = QStringLiteral("Сервис Б");
	QVERIFY2(host.createService(serviceB, &error), qPrintable(error));

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto addRecord = [&](const QString& jti, const QString& serviceId,
		int uses, int maxUses, qint64 expires, bool revoked) {
		InviteRecord record;
		record.jti = jti;
		record.serviceId = serviceId;
		record.role = QStringLiteral("member");
		record.issuedAtMs = now - 10000;
		record.expiresAtMs = expires;
		record.maxUses = maxUses;
		record.uses = uses;
		record.revoked = revoked;
		record.token = QStringLiteral("secret-token-") + jti;
		return storageRaw->saveInvite(record, nullptr);
	};
	QVERIFY(addRecord(QStringLiteral("inv-active"), QStringLiteral("svc-a"), 0, 2,
		now + 3600000, false));
	QVERIFY(addRecord(QStringLiteral("inv-exhausted"), QStringLiteral("svc-a"), 1, 1,
		now + 3600000, false));
	QVERIFY(addRecord(QStringLiteral("inv-revoked"), QStringLiteral("svc-a"), 0, 2,
		now - 5000, true));
	QVERIFY(addRecord(QStringLiteral("inv-expired-b"), QStringLiteral("svc-b"), 0, 1,
		now - 5000, false));

	QSignalSpy invitesSpy(&host, &CollabHostService::invitesChanged);
	InviteUse use;
	use.jti = QStringLiteral("inv-exhausted");
	use.subject = QStringLiteral("user:boris");
	use.usedAtMs = now - 1000;
	storageRaw->usesLog.append(use);

	CollabInvitesDocument document(&host);
	auto scope = controller.globalContext()->createScopedContext(QStringLiteral("invites"));
	scope->setVariable(QStringLiteral("collab.service"), QStringLiteral("svc-a"));
	document.setContext(scope);

	QCOMPARE(document.title(), QStringLiteral("Приглашения"));
	QCOMPARE(document.widget()->rowCount(), 3);
	QCOMPARE(document.context()->variable(QStringLiteral("invites.count")).toInt(), 3);
	QCOMPARE(document.context()->variable(QStringLiteral("invites.active")).toInt(), 1);
	QCOMPARE(document.context()->variable(QStringLiteral("location")).toString(),
		QStringLiteral("Приглашения · Сервис А"));

	auto* table = document.widget()->findChild<QTableWidget*>(
		QStringLiteral("CollabInvitesTable"));
	QVERIFY(table != nullptr);
	QCOMPARE(table->columnCount(), 7);

	const auto statusFor = [&](const QString& jti) -> QString {
		for (int row = 0; row < table->rowCount(); ++row) {
			const auto* item = table->item(row, 0);
			if (item && item->data(Qt::UserRole + 1).toString() == jti) {
				return table->item(row, 2)->data(Qt::UserRole).toString();
			}
		}
		return {};
	};
	const auto textContains = [&](const QString& needle) {
		for (int r = 0; r < table->rowCount(); ++r) {
			for (int c = 0; c < table->columnCount(); ++c) {
				if (table->item(r, c)->text().contains(needle)) {
					return true;
				}
			}
		}
		return false;
	};

	QCOMPARE(statusFor(QStringLiteral("inv-active")), QStringLiteral("active"));
	QCOMPARE(statusFor(QStringLiteral("inv-exhausted")), QStringLiteral("exhausted"));
	QCOMPARE(statusFor(QStringLiteral("inv-revoked")), QStringLiteral("revoked"));
	QVERIFY(!statusFor(QStringLiteral("inv-expired-b")).size());
	QVERIFY(!textContains(QStringLiteral("secret-token-")));

	// Кто принял показан по таблице использований.
	bool foundUserBoris = false;
	for (int row = 0; row < table->rowCount(); ++row) {
		if (table->item(row, 0)->data(Qt::UserRole + 1).toString()
			== QStringLiteral("inv-exhausted")) {
			foundUserBoris = table->item(row, 6)->text().contains(QStringLiteral("boris"))
				|| table->item(row, 6)->text().contains(QStringLiteral("Boris"));
		}
	}
	QVERIFY(foundUserBoris);

	// Отзыв через виджет без диалога обновляет таблицу и статистику через сигнал.
	document.widget()->revokeInviteId(QStringLiteral("inv-active"));
	QTRY_VERIFY_WITH_TIMEOUT(invitesSpy.count() >= 1, 1000);
	QTRY_COMPARE(statusFor(QStringLiteral("inv-active")), QStringLiteral("revoked"));
	QTRY_COMPARE(document.context()->variable(QStringLiteral("invites.active")).toInt(), 0);

	// Изменение переменной контекста меняет фильтр таблицы; пустой фильтр — все.
	scope->setVariable(QStringLiteral("collab.service"), QStringLiteral("svc-b"));
	QTRY_COMPARE(document.widget()->rowCount(), 1);
	QCOMPARE(statusFor(QStringLiteral("inv-expired-b")), QStringLiteral("expired"));
	QCOMPARE(document.context()->variable(QStringLiteral("location")).toString(),
		QStringLiteral("Приглашения · Сервис Б"));

	scope->setVariable(QStringLiteral("collab.service"), QString());
	QTRY_COMPARE(document.widget()->rowCount(), 4);

	// В debug-событиях DevTools поле token маскируется и в invite-конвертах.
	const QByteArray rawInvite = QJsonDocument(QJsonObject{
		{ QStringLiteral("v"), 1 },
		{ QStringLiteral("type"), QStringLiteral("invite-redeem") },
		{ QStringLiteral("token"), QStringLiteral("leak-me-not") }
	}).toJson(QJsonDocument::Compact);
	QVector<QByteArray> debugPayloads;
	QObject::connect(&host, &CollabHostService::debugEvent, &document,
		[&debugPayloads](const CollabDebugEvent& event) {
			debugPayloads.append(event.payload);
		});
	emit networkService->messageReceived(QByteArrayLiteral("peer-x"), 0, rawInvite);
	QVERIFY(!debugPayloads.isEmpty());
	for (const auto& payload : debugPayloads) {
		QVERIFY(!payload.contains("leak-me-not"));
	}
	QVERIFY(debugPayloads.first().contains("[secret]"));
}

void TestCollabNetwork::testInvite_SingletonDocumentAndThemeAndTags() {
	QTemporaryDir tagDir;
	QVERIFY(tagDir.isValid());

	LoopbackNetwork network;
	RoomUiController controller;
	auto networkService = makeService(controller, network, 241, QStringLiteral("Owner"));
	auto storage = std::make_unique<MemoryStorage>();
	auto* storageRaw = storage.get();
	CollabHostService host(networkService.get(), nullptr, std::move(storage));
	MainWindow window(controller.globalContext(), nullptr, false);
	controller.setMainWindow(&window);
	registerRoomFactories(controller, &host);

	QString error;
	auto serviceA = makeServiceDescriptor(QStringLiteral("svc-1"), QStringLiteral("alice"));
	serviceA.name = QStringLiteral("Сервис А");
	QVERIFY2(host.createService(serviceA, &error), qPrintable(error));
	auto serviceB = makeServiceDescriptor(QStringLiteral("svc-2"), QStringLiteral("alice"));
	serviceB.name = QStringLiteral("Сервис Б");
	QVERIFY2(host.createService(serviceB, &error), qPrintable(error));

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto seed = [&](const QString& jti, const QString& serviceId) {
		InviteRecord record;
		record.jti = jti;
		record.serviceId = serviceId;
		record.role = QStringLiteral("member");
		record.issuedAtMs = now - 1000;
		record.expiresAtMs = now + 60000;
		record.token = jti + QStringLiteral("-token");
		return storageRaw->saveInvite(record, &error);
	};
	QVERIFY(seed(QStringLiteral("jti-a1"), QStringLiteral("svc-1")));
	QVERIFY(seed(QStringLiteral("jti-a2"), QStringLiteral("svc-1")));
	QVERIFY(seed(QStringLiteral("jti-b1"), QStringLiteral("svc-2")));

	const QMap<QString, QString> openA{
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), QStringLiteral("collab-invites") },
		{ QStringLiteral("collab.service"), QStringLiteral("svc-1") }
	};
	QVERIFY(controller.executeCommand(QStringLiteral("documents"), openA));
	auto* firstDoc = qobject_cast<CollabInvitesDocument*>(
		window.document(QStringLiteral("collab-invites")));
	QVERIFY(firstDoc != nullptr);
	QCOMPARE(firstDoc->title(), QStringLiteral("Приглашения"));
	QCOMPARE(firstDoc->widget()->rowCount(), 2);

	QMap<QString, QString> openB = openA;
	openB.insert(QStringLiteral("collab.service"), QStringLiteral("svc-2"));
	QVERIFY(controller.executeCommand(QStringLiteral("documents"), openB));
	auto* secondDoc = qobject_cast<CollabInvitesDocument*>(
		window.document(QStringLiteral("collab-invites")));
	QCOMPARE(secondDoc, firstDoc);
	QCOMPARE(firstDoc->context()->variable(QStringLiteral("collab.service")).toString(),
		QStringLiteral("svc-2"));
	QTRY_COMPARE(firstDoc->widget()->rowCount(), 1);
	QCOMPARE(firstDoc->context()->variable(QStringLiteral("invites.count")).toInt(), 1);

	QFile themeFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/assets/themes/dark/documents.yaml"));
	QVERIFY(themeFile.open(QIODevice::ReadOnly | QIODevice::Text));
	const QString themeText = QString::fromUtf8(themeFile.readAll());
	QCOMPARE(themeText.count(QStringLiteral("Content.Collab.CollabInvitesDocument")), 2);
	const QRegularExpression xtypeColorLine(
		QStringLiteral("(?m)^\\s*collab-invites:\\s*\"#[0-9a-fA-F]{6}\"\\s*$"));
	const QRegularExpression xtypeGlyphLine(
		QStringLiteral("(?m)^\\s*collab-invites:\\s*\"[^\"]+\"\\s*$"));
	QVERIFY(xtypeColorLine.match(themeText).hasMatch());
	QVERIFY(xtypeGlyphLine.match(themeText).hasMatch());

	SQLiteConnection tagsDb;
	QVERIFY(tagsDb.open(QStringLiteral("file=%1;")
		.arg(tagDir.filePath(QStringLiteral("tags.db")))));
	QVERIFY(tagsDb.execute(QStringLiteral(
		"CREATE TABLE \"document_tags\" (\"class_name\" TEXT NOT NULL,"
		" \"tag\" TEXT NOT NULL, PRIMARY KEY (\"class_name\", \"tag\"));")));
	QFile tagUp(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/documents/"
			"20261229120000-up-Add-collab-invites-tags.sql"));
	QVERIFY(tagUp.open(QIODevice::ReadOnly | QIODevice::Text));
	QVERIFY(tagsDb.execute(QString::fromUtf8(tagUp.readAll())));
	auto tagsReader = tagsDb.prepare(QStringLiteral(
		"SELECT COUNT(*) AS n FROM document_tags"
		" WHERE class_name = 'Content.Collab.CollabInvitesDocument'"
		" AND tag IN ('collab', 'collab-settings')"));
	QVERIFY(tagsReader != nullptr);
	QVERIFY(tagsReader->execQuesry());
	QVERIFY(tagsReader->next());
	QCOMPARE(tagsReader->value(QStringLiteral("n")).toInt(), 2);
	auto sharedTagsReader = tagsDb.prepare(QStringLiteral(
		"SELECT COUNT(*) AS n FROM document_tags"
		" WHERE class_name = 'Content.Collab.CollabInvitesDocument'"
		" AND tag = 'collab-shared-doc'"));
	QVERIFY(sharedTagsReader != nullptr);
	QVERIFY(sharedTagsReader->execQuesry());
	QVERIFY(sharedTagsReader->next());
	QCOMPARE(sharedTagsReader->value(QStringLiteral("n")).toInt(), 0);

	controller.setMainWindow(nullptr);
}

void TestCollabNetwork::testInvite_AsyncAcceptTargetsAddressWithoutBlocking() {
	LoopbackNetwork network;
	TestController decoyController;
	TestController targetController;
	TestController guestController;
	auto decoyNet = makeService(decoyController, network, 251, QStringLiteral("Decoy"), true, false);
	auto targetNet = makeService(targetController, network, 252, QStringLiteral("Target"), true, false);
	auto guestNet = makeService(guestController, network, 253, QStringLiteral("Guest"), true, false);
	QVERIFY(decoyNet && targetNet && guestNet);

	auto decoyStorage = std::make_unique<MemoryStorage>();
	auto* decoyStorageRaw = decoyStorage.get();
	auto targetStorage = std::make_unique<MemoryStorage>();
	auto* targetStorageRaw = targetStorage.get();
	CollabHostService decoyHost(decoyNet.get(), nullptr, std::move(decoyStorage));
	CollabHostService targetHost(targetNet.get(), nullptr, std::move(targetStorage));
	CollabHostService guestHost(guestNet.get(), nullptr,
		std::make_unique<MemoryStorage>());

	QString error;
	QVERIFY2(decoyHost.createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("decoy")), &error), qPrintable(error));
	QVERIFY2(targetHost.createService(makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("target")), &error), qPrintable(error));

	const auto keys = Identity::fromMasterSeed(makeSeed(254));
	QVERIFY(keys.has_value());
	InvitePayload payload;
	payload.serviceId = QStringLiteral("svc-1");
	payload.role = QStringLiteral("member");
	payload.jti = QStringLiteral("jti-async-target");
	payload.issuedAtMs = QDateTime::currentMSecsSinceEpoch();
	payload.expiresAtMs = payload.issuedAtMs + 120000;
	payload.maxUses = 1;
	const QString token = QString::fromLatin1(createInviteToken(payload, *keys,
		QStringLiteral("TargetOwner")));

	InviteRecord record;
	record.jti = payload.jti;
	record.serviceId = payload.serviceId;
	record.role = payload.role;
	record.issuedAtMs = payload.issuedAtMs;
	record.expiresAtMs = payload.expiresAtMs;
	record.maxUses = 1;
	record.token = token;
	QVERIFY(decoyStorageRaw->saveInvite(record, &error));
	QVERIFY(targetStorageRaw->saveInvite(record, &error));

	QVERIFY(decoyNet->setEnabled(true, &error));
	QVERIFY(targetNet->setEnabled(true, &error));
	QVERIFY(guestNet->setEnabled(true, &error));
	// Гостевой узел сначала подключается к «не тому» серверу, потом к целевому.
	QVERIFY(guestNet->connectTo(QHostAddress::LocalHost, decoyNet->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(guestNet->peers().size(), 1, 3000);
	QVERIFY(guestNet->connectTo(QHostAddress::LocalHost, targetNet->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(guestNet->peers().size(), 2, 3000);

	const QString targetAddress = QStringLiteral("127.0.0.1:%1").arg(targetNet->localPort());
	bool callbackCalled = false;
	bool callbackOk = false;
	QString callbackMessage;
	guestHost.acceptInviteAsync(targetAddress, token,
		[&](bool ok, const QString& message) {
			callbackCalled = true;
			callbackOk = ok;
			callbackMessage = message;
		});
	// Метод не блокирует поток и не вызывает callback синхронно на сетевом пути.
	QVERIFY(!callbackCalled);
	QTRY_VERIFY_WITH_TIMEOUT(callbackCalled, 5000);
	QVERIFY2(callbackOk, qPrintable(callbackMessage));

	QVector<InviteRecord> targetInvites = targetHost.invites(QStringLiteral("svc-1"));
	QVector<InviteRecord> decoyInvites = decoyHost.invites(QStringLiteral("svc-1"));
	QCOMPARE(targetInvites.size(), 1);
	QCOMPARE(decoyInvites.size(), 1);
	QCOMPARE(targetInvites.first().uses, 1);
	QCOMPARE(decoyInvites.first().uses, 0);
	QCOMPARE(targetHost.inviteUses(QStringLiteral("svc-1")).size(), 1);
	QCOMPARE(targetHost.serviceRole(QStringLiteral("svc-1"),
		targetHost.subjectForPeer(guestNet->localPeerId())), ServiceRole::Member);

	// Повторное принятие исчерпанного токена завершается отказом и одним callback.
	callbackCalled = false;
	callbackOk = true;
	guestHost.acceptInviteAsync(targetAddress, token,
		[&](bool ok, const QString&) {
			callbackCalled = true;
			callbackOk = ok;
		});
	QTRY_VERIFY_WITH_TIMEOUT(callbackCalled, 5000);
	QVERIFY(!callbackOk);
	QCOMPARE(targetHost.invites(QStringLiteral("svc-1")).first().uses, 1);

	// Неверный формат адреса — честная ошибка без ожидания таймаута.
	bool badAddressCalled = false;
	bool badAddressOk = true;
	guestHost.acceptInviteAsync(QStringLiteral("not-an-address"), token,
		[&](bool ok, const QString&) {
			badAddressCalled = true;
			badAddressOk = ok;
		});
	QVERIFY(badAddressCalled);
	QVERIFY(!badAddressOk);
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

void TestCollabNetwork::testChatJournal_EditDeleteAndAuthorConflict() {
	ChatJournal author(QStringLiteral("chat:room-journal"),
		QStringLiteral("user:alice"), nullptr, nullptr);
	QString error;
	ChatMessage first;
	first.id = QStringLiteral("m-alice-1");
	first.serviceId = QStringLiteral("room-journal");
	first.author = QStringLiteral("user:alice");
	first.text = QStringLiteral("первое");
	first.timestampMs = 1000;
	ChatMessage second = first;
	second.id = QStringLiteral("m-alice-2");
	second.text = QStringLiteral("второе");
	second.timestampMs = 2000;
	QVERIFY2(author.append(first, &error), qPrintable(error));
	QVERIFY2(author.append(second, &error), qPrintable(error));

	// Порядок истории от новых к старым; правка не перемещает сообщение.
	ChatMessage edited = first;
	edited.text = QStringLiteral("первое исправлено");
	QVERIFY2(author.edit(edited, &error), qPrintable(error));
	const auto authorHistory = author.history(10);
	QCOMPARE(authorHistory.size(), 2);
	QCOMPARE(authorHistory.at(0).id, second.id);
	QCOMPARE(authorHistory.at(1).text, QStringLiteral("первое исправлено"));
	QCOMPARE(authorHistory.at(1).version, quint64(2));
	QCOMPARE(authorHistory.at(1).timestampMs, qint64(1000));

	// Копия на узле другого участника: править и удалять чужое нельзя.
	ChatJournal otherNode(QStringLiteral("chat:room-journal"),
		QStringLiteral("user:bob"), nullptr, nullptr);
	bool changed = false;
	QVERIFY2(otherNode.receiveState(first, true, false, &changed, &error),
		qPrintable(error));
	QVERIFY(changed);
	QVERIFY(!otherNode.edit(edited, &error));
	ChatMessage forgedEdit = edited;
	forgedEdit.text = QStringLiteral("чужая правка");
	QVERIFY(!otherNode.edit(forgedEdit, &error));
	QVERIFY(!otherNode.remove(first.id, &error));
	QCOMPARE(otherNode.history(10).first().text, QStringLiteral("первое"));

	// Состояние автора принимается сетью, а затем не перезаписывается
	// неавторитетной копией сети даже с завышенной версией.
	QVERIFY2(otherNode.receiveState(authorHistory.at(1), true, false,
		&changed, &error), qPrintable(error));
	QVERIFY(changed);
	ChatMessage fakeReplica = authorHistory.at(1);
	fakeReplica.text = QStringLiteral("подменено из сети");
	fakeReplica.version = 99;
	QVERIFY(otherNode.receiveState(fakeReplica, false, false, &changed, &error));
	QVERIFY(!changed);
	QCOMPARE(otherNode.message(first.id)->text,
		QStringLiteral("первое исправлено"));
	QCOMPARE(otherNode.message(first.id)->version, quint64(2));

	// Своё сообщение Bob удаляет: в истории его нет, а tombstone есть в снимке.
	ChatMessage bobMessage = first;
	bobMessage.id = QStringLiteral("m-bob-1");
	bobMessage.author = QStringLiteral("user:bob");
	bobMessage.text = QStringLiteral("сообщение bob");
	bobMessage.timestampMs = 3000;
	QVERIFY(otherNode.append(bobMessage, &error));
	QVERIFY(otherNode.remove(bobMessage.id, &error));
	QVERIFY(otherNode.message(bobMessage.id).has_value());
	QVERIFY(otherNode.message(bobMessage.id)->deleted);
	for (const auto& item : otherNode.history(10)) {
		QVERIFY(item.id != bobMessage.id);
	}
	bool foundTombstone = false;
	for (const auto& item : otherNode.syncHistory(10)) {
		if (item.id == bobMessage.id) {
			foundTombstone = item.deleted;
		}
	}
	QVERIFY(foundTombstone);

	// Автор удаляет своё первое сообщение — оно исчезает и у получателя.
	QVERIFY(author.remove(first.id, &error));
	QVERIFY(author.history(10).size() == 1);
	QVERIFY(otherNode.receiveState(*author.message(first.id), true, false,
		&changed, &error));
	QVERIFY(changed);
	QVERIFY(otherNode.message(first.id)->deleted);
	QVERIFY(otherNode.history(10).isEmpty());

	// Более старая версия от автора не откатывает уже подтверждённую версию.
	QVERIFY(otherNode.receiveState(first, true, false, &changed, &error));
	QVERIFY(!changed);
	QVERIFY(otherNode.message(first.id)->deleted);
}

void TestCollabNetwork::testChatJournal_LocalDbTamperHealedByAuthor() {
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
	QVERIFY(migrationFile.open(QIODevice::ReadOnly | QIODevice::Text));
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
	const QString path = directory.filePath(QStringLiteral("tamper.db"));
	const QString stream = QStringLiteral("chat:room-tamper");
	ChatMessage original;
	original.id = QStringLiteral("m1");
	original.serviceId = QStringLiteral("room-tamper");
	original.author = QStringLiteral("user:alice");
	original.text = QStringLiteral("версия автора");
	original.timestampMs = 5000;

	auto openJournal = [&](const QString& actor) {
		return std::make_unique<ChatJournal>(stream, actor,
			std::make_unique<CollabReplicaStorage>(&databases,
				QStringLiteral("collab_chat"), path),
			std::make_unique<CollabReplicaStorage>(&databases,
				QStringLiteral("collab_chat"), path));
	};

	{
		auto authorDb = openJournal(original.author);
		QString error;
		QVERIFY2(authorDb->load(&error), qPrintable(error));
		QVERIFY2(authorDb->append(original, &error), qPrintable(error));
	}

	auto* db = databases.connection(QStringLiteral("collab_chat"), path);
	QVERIFY(db);
	// Участник вручную правит чужое сообщение и в таблице проекции, и в журнале.
	QJsonObject tamperedPayload{
		{ QStringLiteral("messageId"), original.id },
		{ QStringLiteral("author"), original.author },
		{ QStringLiteral("authorName"), QString() },
		{ QStringLiteral("service"), original.serviceId },
		{ QStringLiteral("text"), QStringLiteral("подделка в БД") },
		{ QStringLiteral("timestampMs"), original.timestampMs },
		{ QStringLiteral("color"), -1 },
		{ QStringLiteral("version"), 1 },
	};
	auto updateOps = db->prepare(QStringLiteral(
		"UPDATE collab_replica_ops SET payload = :payload"
		" WHERE stream_id = :stream AND type = 'message'"));
	QVERIFY(updateOps);
	updateOps->bindValues({
		{ QStringLiteral(":payload"),
			QString::fromUtf8(QJsonDocument(tamperedPayload).toJson(
				QJsonDocument::Compact)) },
		{ QStringLiteral(":stream"), stream },
	});
	QVERIFY(updateOps->exec());
	auto updateProjection = db->prepare(QStringLiteral(
		"UPDATE chat_messages SET text = :text WHERE id = :id"));
	QVERIFY(updateProjection);
	updateProjection->bindValues({
		{ QStringLiteral(":text"), QStringLiteral("подделка в БД") },
		{ QStringLiteral(":id"), original.id },
	});
	QVERIFY(updateProjection->exec());

	QString error;
	{
		auto localCopy = openJournal(QStringLiteral("user:bob"));
		QVERIFY2(localCopy->load(&error), qPrintable(error));
		// До синхронизации локальная копия показывает испорченные данные.
		QCOMPARE(localCopy->history(10).first().text,
			QStringLiteral("подделка в БД"));
		QVERIFY(!localCopy->remove(original.id, &error));
		QVERIFY(!localCopy->edit(original, &error));

		// Пришло состояние самого автора: оно сильнее локальной правки БД.
		bool changed = false;
		QVERIFY2(localCopy->receiveState(original, true, true, &changed, &error),
			qPrintable(error));
		QVERIFY(changed);
		QCOMPARE(localCopy->history(10).first().text, original.text);

		auto reader = db->executeQuery(QStringLiteral(
			"SELECT text FROM chat_messages WHERE id = 'm1'"));
		QVERIFY(reader && reader->next());
		QCOMPARE(reader->value(0).toString(), original.text);
	}

	// После перезапуска журнал тоже остаётся в версии автора (лечение записано).
	{
		auto reloaded = openJournal(QStringLiteral("user:bob"));
		QVERIFY2(reloaded->load(&error), qPrintable(error));
		QCOMPARE(reloaded->history(10).size(), 1);
		QCOMPARE(reloaded->history(10).first().text, original.text);
	}

	// Прямая правка только таблицы chat_messages пересобирается из журнала.
	auto updateOnlyProjection = db->prepare(QStringLiteral(
		"UPDATE chat_messages SET text = 'правка только проекции' WHERE id = 'm1'"));
	QVERIFY(updateOnlyProjection);
	QVERIFY(updateOnlyProjection->exec());
	{
		auto reloaded = openJournal(QStringLiteral("user:bob"));
		QVERIFY2(reloaded->load(&error), qPrintable(error));
		QCOMPARE(reloaded->history(10).first().text, original.text);
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT COUNT(*), MIN(text) FROM chat_messages WHERE id = 'm1'"));
	QVERIFY(reader && reader->next());
	QCOMPARE(reader->value(0).toInt(), 1);
	QCOMPARE(reader->value(1).toString(), original.text);

	// Удаление автором убирает строку из плоской проекции и после перезапуска.
	{
		auto authorDb = openJournal(original.author);
		QVERIFY2(authorDb->load(&error), qPrintable(error));
		QVERIFY2(authorDb->remove(original.id, &error), qPrintable(error));
		QVERIFY(authorDb->history(10).isEmpty());
	}
	auto deletedReader = db->executeQuery(QStringLiteral(
		"SELECT COUNT(*) FROM chat_messages WHERE id = 'm1'"));
	QVERIFY(deletedReader && deletedReader->next());
	QCOMPARE(deletedReader->value(0).toInt(), 0);
	{
		auto reloaded = openJournal(original.author);
		QVERIFY2(reloaded->load(&error), qPrintable(error));
		QVERIFY(reloaded->history(10).isEmpty());
		QVERIFY(reloaded->message(original.id)->deleted);
	}
}

void TestCollabNetwork::testChat_EditDeleteNetworkSync() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	TestController carolController;
	auto aliceNetwork = makeService(aliceController, network, 61,
		QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 62,
		QStringLiteral("Bob"));
	auto carolNetwork = makeService(carolController, network, 63,
		QStringLiteral("Carol"));
	QVERIFY(aliceNetwork && bobNetwork && carolNetwork);

	auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());
	auto carolHost = std::make_unique<CollabHostService>(carolNetwork.get(),
		nullptr, std::make_unique<MemoryStorage>());

	const QString serviceId = QStringLiteral("svc-chat-edit");
	QString error;
	QVERIFY2(aliceHost->createService(makeServiceDescriptor(serviceId,
		QStringLiteral("alice")), &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	const PeerId alicePeer = aliceNetwork->localPeerId();

	auto joinRoom = [&](CollabNetworkService* guestNet,
		CollabHostService* guestHost) {
		QVERIFY2(guestNet->setEnabled(true, &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(!guestNet->discoveredPeers().isEmpty(), 3000);
		QVERIFY2(guestNet->connectTo(QHostAddress::LocalHost,
			aliceNetwork->localPort(), QString(), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(guestNet->peers().size() == 1, 3000);
		QTRY_VERIFY_WITH_TIMEOUT(guestHost->remoteCatalog(alicePeer).has_value()
			&& guestHost->remoteCatalog(alicePeer)->service(serviceId).has_value(),
			3000);
		QVERIFY2(guestHost->joinService(alicePeer, serviceId,
			QStringLiteral("board-1"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(guestHost->isServiceJoined(serviceId), 3000);
	};
	joinRoom(bobNetwork.get(), bobHost.get());

	auto findById = [](const QVector<ChatMessage>& list,
		const QString& id) -> std::optional<ChatMessage> {
		for (const auto& item : list) {
			if (item.id == id) {
				return item;
			}
		}
		return std::nullopt;
	};

	QVERIFY(aliceHost->sendChat(serviceId, QStringLiteral("от Алисы"), &error));
	QVERIFY(bobHost->sendChat(serviceId, QStringLiteral("от Боба"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(aliceHost->chatHistory(serviceId).size() == 2, 3000);
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->chatHistory(serviceId).size() == 2, 3000);

	const auto initial = aliceHost->chatHistory(serviceId);
	QString aliceMsgId;
	QString bobMsgId;
	for (const auto& item : initial) {
		if (item.text == QStringLiteral("от Алисы")) {
			aliceMsgId = item.id;
		}
		else if (item.text == QStringLiteral("от Боба")) {
			bobMsgId = item.id;
		}
	}
	QVERIFY(!aliceMsgId.isEmpty() && !bobMsgId.isEmpty());

	// Ни гость, ни хост комнаты не могут править или удалять чужие сообщения.
	QVERIFY(!bobHost->editChatMessage(serviceId, aliceMsgId,
		QStringLiteral("взлом"), &error));
	QVERIFY(!bobHost->deleteChatMessage(serviceId, aliceMsgId, &error));
	QVERIFY(!aliceHost->editChatMessage(serviceId, bobMsgId,
		QStringLiteral("взлом хостом"), &error));
	QVERIFY(!aliceHost->deleteChatMessage(serviceId, bobMsgId, &error));

	// Прямая подделка пакетов в сеть тоже отбрасывается хостом.
	ChatMessage forged;
	forged.id = aliceMsgId;
	forged.serviceId = serviceId;
	forged.author = aliceHost->localSubject();
	forged.text = QStringLiteral("поддельная правка автора");
	forged.version = 99;
	QVERIFY(bobNetwork->send(alicePeer, 0, ChatMessages::encodeUpdate(forged),
		&error));
	ChatMessage forgedAsSelf = forged;
	forgedAsSelf.author = bobHost->localSubject();
	QVERIFY(bobNetwork->send(alicePeer, 0, ChatMessages::encodeUpdate(forgedAsSelf),
		&error));
	ChatMessage spoofedCreate = forged;
	spoofedCreate.author = bobHost->localSubject();
	QVERIFY(bobNetwork->send(alicePeer, 0, ChatMessages::encode(spoofedCreate),
		&error));
	ChatMessage forgedDelete = forgedAsSelf;
	forgedDelete.id = aliceMsgId;
	forgedDelete.deleted = true;
	forgedDelete.text.clear();
	QVERIFY(bobNetwork->send(alicePeer, 0, ChatMessages::encodeUpdate(forgedDelete),
		&error));
	QTest::qWait(300);
	QCOMPARE(findById(aliceHost->chatHistory(serviceId), aliceMsgId)->text,
		QStringLiteral("от Алисы"));
	QCOMPARE(findById(bobHost->chatHistory(serviceId), aliceMsgId)->text,
		QStringLiteral("от Алисы"));

	// Правка своего сообщения автором расходится всем и не меняет порядок.
	QVERIFY2(aliceHost->editChatMessage(serviceId, aliceMsgId,
		QStringLiteral("Алиса исправила"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		findById(bobHost->chatHistory(serviceId), aliceMsgId).has_value()
		&& findById(bobHost->chatHistory(serviceId), aliceMsgId)->text
			== QStringLiteral("Алиса исправила"), 3000);
	const auto afterEditOrder = aliceHost->chatHistory(serviceId);
	QCOMPARE(afterEditOrder.size(), 2);
	QCOMPARE(afterEditOrder.at(0).id, bobMsgId);
	QCOMPARE(afterEditOrder.at(1).id, aliceMsgId);

	QVERIFY2(bobHost->editChatMessage(serviceId, bobMsgId,
		QStringLiteral("Боб исправил"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		findById(aliceHost->chatHistory(serviceId), bobMsgId).has_value()
		&& findById(aliceHost->chatHistory(serviceId), bobMsgId)->text
			== QStringLiteral("Боб исправил"), 3000);
	QTRY_VERIFY_WITH_TIMEOUT(
		findById(bobHost->chatHistory(serviceId), bobMsgId).has_value()
		&& findById(bobHost->chatHistory(serviceId), bobMsgId)->version
			== quint64(2), 3000);

	// Синхронизация состояния от самого автора чинит расхождение и на хосте, и
	// у других участников даже при той же версии, но другом тексте копии.
	const auto bobCurrent = findById(bobHost->chatHistory(serviceId), bobMsgId);
	QVERIFY(bobCurrent.has_value());
	ChatMessage authorState = *bobCurrent;
	authorState.author = bobHost->localSubject();
	authorState.text = QStringLiteral("каноническое состояние от автора");
	authorState.sync = true;
	authorState.fromAuthor = false;
	QVERIFY(bobNetwork->send(alicePeer, 0, ChatMessages::encodeUpdate(authorState),
		&error));
	QTRY_VERIFY_WITH_TIMEOUT(
		findById(aliceHost->chatHistory(serviceId), bobMsgId).has_value()
		&& findById(aliceHost->chatHistory(serviceId), bobMsgId)->text
			== authorState.text
		&& findById(bobHost->chatHistory(serviceId), bobMsgId).has_value()
		&& findById(bobHost->chatHistory(serviceId), bobMsgId)->text
			== authorState.text, 3000);

	// Удаление полностью скрывает сообщение у всех, включая поздно вошедших.
	QVERIFY2(bobHost->deleteChatMessage(serviceId, bobMsgId, &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(
		!findById(bobHost->chatHistory(serviceId), bobMsgId).has_value()
		&& !findById(aliceHost->chatHistory(serviceId), bobMsgId).has_value(),
		3000);
	QVERIFY2(aliceHost->deleteChatMessage(serviceId, aliceMsgId, &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost->chatHistory(serviceId).isEmpty(), 3000);
	QVERIFY(aliceHost->chatHistory(serviceId).isEmpty());

	joinRoom(carolNetwork.get(), carolHost.get());
	QTest::qWait(500);
	QVERIFY(carolHost->chatHistory(serviceId, 100).isEmpty());
	QCOMPARE(aliceHost->chatHistory(serviceId).size(), 0);
}

void TestCollabNetwork::testChatWidget_OwnMessageContextMenuAndEdit() {
	LoopbackNetwork network;
	TestController controller;
	auto net = makeService(controller, network, 81, QStringLiteral("Local"));
	QVERIFY(net);
	QString error;
	QVERIFY2(net->setEnabled(true, &error), qPrintable(error));
	CollabHostService host(net.get(), nullptr,
		std::make_unique<MemoryStorage>());

	const QString chatId = QStringLiteral("widget-own-chat");
	QVERIFY2(host.appendLocalChat(chatId, QStringLiteral("первое"), &error),
		qPrintable(error));
	QVERIFY2(host.appendLocalChat(chatId, QStringLiteral("второе"), &error),
		qPrintable(error));

	CollabChatWidget widget(&host, QString(), chatId, nullptr);
	auto* chatWidget = widget.findChild<ChatWidget*>();
	auto* historyView = widget.findChild<ChatFeedView*>();
	QVERIFY(chatWidget && historyView);
	QCOMPARE(chatWidget->model()->count(), 2);

	const auto history = host.localChatHistory(chatId, 10);
	QCOMPARE(history.size(), 2);
	const QString firstId = history.last().id;
	const QString secondId = history.first().id;

	// Пункты меню появляются только для сообщений текущего пользователя.
	const Feed::BlockContext context = chatWidget->blockContext();
	QVERIFY(context.extendContextMenu && context.handleContextMenuAction);
	QVariant ownData;
	for (const auto& entry : chatWidget->model()->entries()) {
		if (entry.id == firstId) {
			ownData = entry.data;
		}
	}
	QVERIFY(ownData.isValid());

	QMenu ownMenu;
	context.extendContextMenu(&ownMenu, ownData);
	QAction* editAction = nullptr;
	QAction* deleteAction = nullptr;
	for (auto* action : ownMenu.actions()) {
		if (action->objectName() == QStringLiteral("CollabChatEditMessage")) {
			editAction = action;
		}
		if (action->objectName() == QStringLiteral("CollabChatDeleteMessage")) {
			deleteAction = action;
		}
	}
	QVERIFY(editAction && deleteAction);

	CollabChatMessage foreign = ownData.value<CollabChatMessage>();
	foreign.id = QStringLiteral("foreign-entry");
	foreign.author = QStringLiteral("user:someone-else");
	foreign.own = false;
	Feed::Entry foreignEntry;
	foreignEntry.id = foreign.id;
	foreignEntry.sequence = 999999999999LL;
	foreignEntry.data = QVariant::fromValue(foreign);
	QVERIFY(chatWidget->model()->append(foreignEntry));

	QMenu foreignMenu;
	context.extendContextMenu(&foreignMenu,
		QVariant::fromValue(foreign));
	for (auto* action : foreignMenu.actions()) {
		QVERIFY(action->objectName() != QStringLiteral("CollabChatEditMessage"));
		QVERIFY(action->objectName() != QStringLiteral("CollabChatDeleteMessage"));
	}
	QVERIFY(!widget.startEditMessage(foreign.id));
	QVERIFY(!widget.deleteMessage(foreign.id, &error));

	// Пункт «Редактировать» открывает текст в строке ввода; отправка сохраняет.
	QVERIFY(context.handleContextMenuAction(editAction, ownData));
	QCOMPARE(widget.editingMessageId(), firstId);
	QVERIFY(chatWidget->isEditMode());
	QCOMPARE(chatWidget->inputText(), QStringLiteral("первое"));

	widget.setInputText(QStringLiteral("первое после правки"));
	emit chatWidget->messageSubmitted(QStringLiteral("первое после правки"));
	QVERIFY(widget.editingMessageId().isEmpty());
	QVERIFY(!chatWidget->isEditMode());
	QCOMPARE(chatWidget->model()->count(), 3);
	QVERIFY(historyView->containsEntry(firstId));
	QCOMPARE(historyView->entries().size(), 3);
	QString editedText;
	for (const auto& entry : chatWidget->model()->entries()) {
		if (entry.id == firstId) {
			editedText = entry.data.value<CollabChatMessage>().text;
		}
	}
	QCOMPARE(editedText, QStringLiteral("первое после правки"));

	// Отмена правки не меняет сохранённый текст.
	QVERIFY(widget.startEditMessage(firstId));
	widget.setInputText(QStringLiteral("черновик не сохранить"));
	widget.cancelEditMessage();
	QVERIFY(!chatWidget->isEditMode());
	QCOMPARE(host.localChatHistory(chatId, 10).last().text,
		QStringLiteral("первое после правки"));

	// Пункт «Удалить» сразу убирает сообщение из ленты, модели и истории.
	QVERIFY(context.handleContextMenuAction(deleteAction, ownData));
	QVERIFY(!chatWidget->model()->contains(firstId));
	QVERIFY(!historyView->containsEntry(firstId));
	QVERIFY(chatWidget->model()->contains(secondId));
	const auto remaining = host.localChatHistory(chatId, 10);
	QCOMPARE(remaining.size(), 1);
	QCOMPARE(remaining.first().id, secondId);
	widget.refresh();
	QVERIFY(!widget.findChild<ChatWidget*>()->model()->contains(firstId));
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
	auto network = std::make_unique<CollabNetworkService>(std::shared_ptr<CommandContext>(), CollabNetworkService::TransportFactory(), CollabNetworkService::ConfigFactory(), nullptr, nullptr);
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
	QFile inviteTokenMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/"
			"20261229120000-up-Invite-token-and-uses.sql"));
	QVERIFY2(inviteTokenMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(inviteTokenMigrationFile.fileName()));
	QVariantMap inviteTokenMigration;
	inviteTokenMigration.insert(QStringLiteral("version"),
		QVariant::fromValue<qint64>(20261229120000));
	inviteTokenMigration.insert(QStringLiteral("description"),
		QStringLiteral("invite-token-and-uses"));
	inviteTokenMigration.insert(QStringLiteral("up"),
		QString::fromUtf8(inviteTokenMigrationFile.readAll()));
	inviteTokenMigration.insert(QStringLiteral("down"),
		QStringLiteral("DROP TABLE IF EXISTS collab_invite_uses;"));
	QFile authorityMigrationFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/20261229160000-up-Authority-step21.sql"));
	QVERIFY2(authorityMigrationFile.open(QIODevice::ReadOnly | QIODevice::Text),
		qPrintable(authorityMigrationFile.fileName()));
	QFile authorityDownFile(QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/database_types/migrations/collab/20261229160000-down.sql"));
	QVERIFY(authorityDownFile.open(QIODevice::ReadOnly | QIODevice::Text));
	QVariantMap authorityMigration;
	authorityMigration.insert(QStringLiteral("version"), QVariant::fromValue<qint64>(20261229160000));
	authorityMigration.insert(QStringLiteral("description"), QStringLiteral("authority-step21"));
	authorityMigration.insert(QStringLiteral("up"), QString::fromUtf8(authorityMigrationFile.readAll()));
	authorityMigration.insert(QStringLiteral("down"), QString::fromUtf8(authorityDownFile.readAll()));
	collabType->setVariable(QStringLiteral("migrations"),
		QVariantList{ migration, roleMigration, participantsMigration, auditMigration,
			invitesMigration, trustMigration, chatMigration, lobbyMigration,
			inviteTokenMigration, authorityMigration });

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
	descriptor.authority.leader = QStringLiteral("0123456789abcdef0123456789abcdef");
	descriptor.authority.endpoint = QStringLiteral("203.0.113.5:32123");
	descriptor.authority.deputies = {
		{ QStringLiteral("bob"), QStringLiteral("hot"), 0, true },
		{ QStringLiteral("carol"), QStringLiteral("cold"), 1, false } };
	QVERIFY2(storage.saveService(descriptor, &error), qPrintable(error));
	QVERIFY2(storage.loadServices(&loaded, &error), qPrintable(error));
	QCOMPARE(loaded.size(), 1);
	QCOMPARE(loaded.first().toJson(), descriptor.toJson());

	AuthorityVoteRecord voteRecord;
	voteRecord.serviceId = QStringLiteral("svc-1");
	voteRecord.maxSeenEpoch = 7;
	voteRecord.lastVotedEpoch = 6;
	voteRecord.votedCandidatePeerId = QStringLiteral("0123456789abcdef0123456789abcdef");
	voteRecord.votedTermNonce = QStringLiteral("nonce-abc");
	QVERIFY2(storage.saveAuthorityVote(voteRecord, &error), qPrintable(error));
	AuthorityVoteRecord loadedVote;
	QVERIFY2(storage.loadAuthorityVote(QStringLiteral("svc-1"), &loadedVote, &error), qPrintable(error));
	QCOMPARE(loadedVote.maxSeenEpoch, quint64(7));
	QCOMPARE(loadedVote.lastVotedEpoch, quint64(6));
	QCOMPARE(loadedVote.votedTermNonce, QStringLiteral("nonce-abc"));

	StandbySnapshotRecord snapRecord;
	snapRecord.serviceId = QStringLiteral("svc-1");
	snapRecord.mode = QStringLiteral("cold");
	snapRecord.epoch = 6;
	snapRecord.state.insert(QStringLiteral("marker"), QStringLiteral("cold-copy"));
	QVERIFY2(storage.saveStandbySnapshot(snapRecord, &error), qPrintable(error));
	StandbySnapshotRecord loadedSnap;
	QVERIFY2(storage.loadStandbySnapshot(QStringLiteral("svc-1"), &loadedSnap, &error), qPrintable(error));
	QCOMPARE(loadedSnap.mode, QStringLiteral("cold"));
	QCOMPARE(loadedSnap.state.value(QStringLiteral("marker")).toString(), QStringLiteral("cold-copy"));
	QVERIFY2(storage.removeStandbySnapshot(QStringLiteral("svc-1"), &error), qPrintable(error));
	QVERIFY(!storage.loadStandbySnapshot(QStringLiteral("svc-1"), &loadedSnap, nullptr));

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
	invite.token = QStringLiteral("token-one");
	QVERIFY2(storage.saveInvite(invite, &error), qPrintable(error));
	QVector<InviteRecord> invites;
	QVERIFY2(storage.loadInvites(QStringLiteral("svc-1"), &invites, &error),
		qPrintable(error));
	QCOMPARE(invites.size(), 1);
	QCOMPARE(invites.first().token, QStringLiteral("token-one"));
	QVERIFY2(storage.loadInvites(QString(), &invites, &error), qPrintable(error));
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

void TestCollabNetwork::testMediaStore_QuotasDedupAndOptions() {
	SystemOptionsRegistry options;
	registerCollabSystemOptions(options);
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatMediaMaxBytes)).has_value());
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatMediaCacheDays)).has_value());
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatAttachmentMaxBytes)).has_value());
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatHistoryMaxBytes)).has_value());
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatMediaAutoDownload)).has_value());
	QVERIFY(options.option(QString::fromLatin1(SystemOptions::kChatMediaDbAlias)).has_value());
	QCOMPARE(options.defaultValue(QString::fromLatin1(SystemOptions::kChatMediaMaxBytes)).toInt(),
		SystemOptions::kChatMediaMaxBytesDefault);

	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
		QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
		QStringLiteral("collab_media/20261225120000-down.sql"), false);
	QVERIFY(mediaType != nullptr);

	auto global = controller.globalContext();
	global->setVariable(QString::fromLatin1(SystemOptions::kChatAttachmentMaxBytes), 4096);
	global->setVariable(QString::fromLatin1(SystemOptions::kChatMediaMaxBytes), 8192);
	global->setVariable(QString::fromLatin1(SystemOptions::kChatMediaCacheDays), 30);
	global->setVariable(QString::fromLatin1(SystemOptions::kChatMediaDbAlias),
		QStringLiteral("collab_media"));

	{
		DatabasesService databases(&resources, global);
		CollabMediaStore store(&databases, global);
		QSignalSpy available(&store, &CollabMediaStore::mediaAvailable);

		QByteArray first(2500, '\x11');
		QString error;
		const QString h1 = store.put(first, QStringLiteral("image/png"), 0, &error);
		QVERIFY2(!h1.isEmpty(), qPrintable(error));
		QCOMPARE(h1.size(), 64);
		QVERIFY(CollabMediaStore::isHexHash(h1));
		QCOMPARE(store.get(h1), first);
		QCOMPARE(store.dataForSource(CollabMediaStore::sourceForHash(h1)), first);
		QVERIFY(store.has(h1));
		QCOMPARE(available.count(), 1);

		QCOMPARE(store.put(first, QStringLiteral("image/png")), h1);
		QCOMPARE(available.count(), 1);
		QCOMPARE(store.totalStoredBytes(), qint64(first.size()));

		const QString tooBig = store.put(QByteArray(5000, 'x'),
			QStringLiteral("video/mp4"), 0, &error);
		QVERIFY(tooBig.isEmpty());
		QVERIFY(!error.isEmpty());
		QCOMPARE(store.maxAttachmentBytes(), qint64(4096));

		QString lastHash = h1;
		for (int i = 2; i <= 5; i++) {
			QThread::msleep(5);
			lastHash = store.put(QByteArray(2500, char('a' + i)),
				QStringLiteral("image/png"));
			QVERIFY(!lastHash.isEmpty());
		}
		QVERIFY(store.totalStoredBytes() <= 8192);
		QVERIFY(store.has(lastHash));

		CollabMediaStore readerStore(&databases, global);
		QCOMPARE(readerStore.get(lastHash).size(), 2500);
		const auto info = readerStore.info(lastHash);
		QVERIFY(info.has_value());
		QCOMPARE(info->mime, QStringLiteral("image/png"));

		const QString text = QStringLiteral("a media:%1 b media:%1")
			.arg(lastHash);
		QCOMPARE(CollabMediaStore::hashesInText(text).size(), 1);
		QCOMPARE(store.attachmentsForText(text).size(), 1);
	}
}

void TestCollabNetwork::testStickers_PackCrudZipAndDocument() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
		QStringLiteral("stickers/20261225121000-up-Initialize-stickers.sql"),
		QStringLiteral("stickers/20261225121000-down.sql"), false);
	const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
		QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
		QStringLiteral("collab_media/20261225120000-down.sql"), false);
	QVERIFY(stickersType != nullptr && mediaType != nullptr);
	controller.globalContext()->setVariable(
		QString::fromLatin1(SystemOptions::kChatMediaDbAlias),
		QStringLiteral("collab_media"));

	{
		DatabasesService databases(&resources, controller.globalContext());
		CollabMediaStore media(&databases, controller.globalContext());
		StickerPackService stickers(&databases, &media);

		QString error;
		const QString packId = stickers.createPack(QStringLiteral("fun_pack"),
			QStringLiteral("Fun Pack"), {}, &error);
		QVERIFY2(!packId.isEmpty(), qPrintable(error));
		QVERIFY(stickers.createPack(QStringLiteral("плохой код!"),
			QStringLiteral("bad"), {}, &error).isEmpty());
		QVERIFY(stickers.createPack(QStringLiteral("fun_pack"),
			QStringLiteral("dup"), {}, &error).isEmpty());

		const QByteArray png = makePngBytes(Qt::green);
		const auto s1 = stickers.addStickerFromData(packId, png,
			QStringLiteral("image/png"), QStringLiteral("cat"), QString(), &error);
		QVERIFY2(s1.has_value(), qPrintable(error));
		QCOMPARE(s1->name, QStringLiteral("cat"));
		QCOMPARE(s1->mediaHash, CollabMediaStore::hashForData(png));
		QCOMPARE(stickers.addStickerFromData(packId, png,
			QStringLiteral("image/png"), QStringLiteral("cat")).value().name,
			QStringLiteral("cat_2"));
		const auto cyrillic = stickers.addStickerFromData(packId, png,
			QStringLiteral("image/png"), QStringLiteral("Моя картинка"));
		QVERIFY(cyrillic.has_value());
		QVERIFY(!cyrillic->name.contains(QLatin1Char(' ')));

		QCOMPARE(StickerPackService::markdownToken(QStringLiteral("fun_pack"),
			QStringLiteral("cat")), QStringLiteral(":fun_pack/cat:"));
		const auto found = stickers.findSticker(QStringLiteral("fun_pack/cat"));
		QVERIFY(found.has_value());
		QCOMPARE(found->mediaHash, s1->mediaHash);
		QVERIFY(!stickers.stickerPixmap(QStringLiteral(":fun_pack/cat:")).isNull());

		const QString pngPath = dir.filePath(QStringLiteral("source.png"));
		QFile pngFile(pngPath);
		QVERIFY(pngFile.open(QIODevice::WriteOnly));
		QVERIFY(pngFile.write(png) == png.size());
		pngFile.close();
		QVERIFY(stickers.addStickerFromFile(packId, pngPath).has_value());
		QCOMPARE(stickers.packStickers(packId).size(), 4);

		// Пак хранит байты в своей БД и вообще не пишет в collab_media.
		const qint64 bytesBeforeExport = media.totalStoredBytes();
		QCOMPARE(bytesBeforeExport, qint64(0));
		const QString zipPath = dir.filePath(QStringLiteral("pack.zip"));
		QVERIFY2(stickers.exportPack(packId, zipPath, &error), qPrintable(error));
		QVERIFY(QFileInfo(zipPath).size() > 0);

		const auto importedId = stickers.importPack(zipPath, &error);
		QVERIFY2(importedId.has_value(), qPrintable(error));
		QVERIFY(*importedId != packId);
		QCOMPARE(stickers.packStickers(*importedId).size(), 4);
		QCOMPARE(media.totalStoredBytes(), bytesBeforeExport);

		QVERIFY(stickers.updateSticker(s1->id, QStringLiteral("renamed"),
			QStringLiteral("😀"), &error));
		QVERIFY(stickers.findSticker(QStringLiteral("fun_pack/renamed")).has_value());

		// Диалог параметров нового пака проверяет код до закрытия.
		NewStickerPackDialog dialog;
		dialog.setParams(QStringLiteral("bad code!"), QString(), QString());
		dialog.accept();
		QCOMPARE(dialog.result(), int(QDialog::Rejected));
		dialog.setParams(QStringLiteral("ok_pack"), QStringLiteral("OK"), QString());
		dialog.accept();
		QCOMPARE(dialog.result(), int(QDialog::Accepted));
		QCOMPARE(dialog.packCode(), QStringLiteral("ok_pack"));

		{
			StickerPackDocument doc(&stickers);
			doc.resize(480, 600);
			QVERIFY(doc.findChild<DocumentRibbon*>(QStringLiteral("StickerPackRibbon")));
			QVERIFY(doc.createNewPack(QStringLiteral("doc_pack"),
				QStringLiteral("Doc Pack"), QString()));
			QVERIFY(doc.currentPackId().isEmpty());
			QVERIFY(doc.isModified());
			QVERIFY(doc.addStickerFiles({ pngPath }));
			// Изменения ещё не в базе: модель рабочая, до нажатия «Сохранить».
			QVERIFY(doc.isModified());
			QVERIFY(!stickers.findPack(QStringLiteral("doc_pack")).has_value());

			// Закрытие с «Cancel» оставляет документ открытым с правками.
			QTimer::singleShot(20, &doc, [] {
				if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
					box->button(QMessageBox::Cancel)->click();
				}
			});
			QVERIFY(!doc.maybeClose());
			QVERIFY(doc.isModified());

			// Закрытие с «Save» вызывает save() и записывает пак в базу.
			QTimer::singleShot(20, &doc, [] {
				if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
					box->button(QMessageBox::Save)->click();
				}
			});
			QVERIFY(doc.maybeClose());
			QVERIFY(!doc.isModified());
			const auto savedPack = stickers.findPack(QStringLiteral("doc_pack"));
			QVERIFY(savedPack.has_value());
			QCOMPARE(stickers.packStickers(savedPack->id).size(), 1);
			QVERIFY(doc.exportToArchive(dir.filePath(QStringLiteral("doc.zip"))));
		}

		QVERIFY(stickers.removePack(packId, &error));
		QVERIFY(!stickers.findPack(packId).has_value());
		QVERIFY(stickers.packStickers(packId).isEmpty());
	}
}

void TestCollabNetwork::testStickers_PersistenceAcrossRestart() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
		QStringLiteral("stickers/20261225121000-up-Initialize-stickers.sql"),
		QStringLiteral("stickers/20261225121000-down.sql"), false);
	const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
		QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
		QStringLiteral("collab_media/20261225120000-down.sql"), false);
	QVERIFY(stickersType && mediaType);

	const QByteArray png = makePngBytes(Qt::magenta, 48, 48);
	QString mediaHash;
	QString stickerName;
	{
		DatabasesService db1(&resources, controller.globalContext());
		CollabMediaStore media1(&db1, controller.globalContext());
		StickerPackService stickers1(&db1, &media1);
		QString error;
		const QString packId = stickers1.createPack(QStringLiteral("persist_pack"),
			QStringLiteral("Persist"), {}, &error);
		QVERIFY2(!packId.isEmpty(), qPrintable(error));
		const auto s = stickers1.addStickerFromData(packId, png,
			QStringLiteral("image/png"), QStringLiteral("cat"), QString(), &error);
		QVERIFY2(s.has_value(), qPrintable(error));
		mediaHash = s->mediaHash;
		stickerName = s->name;
		// Стикер лежит в BLOB базы паков, а в медиа-кеш вообще не писался.
		QVERIFY(media1.get(mediaHash).isEmpty());
	}

	// Полностью новый набор сервисов (как после перезапуска приложения).
	{
		DatabasesService db2(&resources, controller.globalContext());
		CollabMediaStore media2(&db2, controller.globalContext());
		StickerPackService stickers2(&db2, &media2);
		QVERIFY(media2.get(mediaHash).isEmpty());
		const QString token = QStringLiteral("persist_pack/") + stickerName;
		const auto persisted = stickers2.stickerMedia(token);
		QVERIFY(persisted.has_value());
		QCOMPARE(persisted->data, png);
		QCOMPARE(persisted->mime, QStringLiteral("image/png"));
		QCOMPARE(stickers2.stickerData(token), png);
		QVERIFY(!stickers2.stickerPixmap(token).isNull());

		StickerPackDocument doc(&stickers2);
		auto* list = doc.findChild<QListWidget*>(QStringLiteral("StickerPackList"));
		QVERIFY(list);
		QCOMPARE(list->count(), 1);
		QVERIFY(!list->item(0)->icon().isNull());
		QVERIFY(!list->item(0)->icon().availableSizes().isEmpty());

		// Удаление меняет рабочий список сразу, но базу — только после save().
		list->item(0)->setSelected(true);
		QVERIFY(doc.removeSelectedStickers());
		QVERIFY(doc.isModified());
		QCOMPARE(list->count(), 0);
		QCOMPARE(stickers2.packStickers(doc.currentPackId()).size(), 1);
		QVERIFY(doc.save());
		QVERIFY(!doc.isModified());
		QCOMPARE(stickers2.packStickers(doc.currentPackId()).size(), 0);
	}
}

void TestCollabNetwork::testStickers_RibbonSelectionKeysAndOpenDatabase() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
		QStringLiteral("stickers/20261225121000-up-Initialize-stickers.sql"),
		QStringLiteral("stickers/20261225121000-down.sql"), false);
	const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
		QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
		QStringLiteral("collab_media/20261225120000-down.sql"), false);
	QVERIFY(stickersType && mediaType);

	{
		DatabasesService databases(&resources, controller.globalContext());
		CollabMediaStore media(&databases, controller.globalContext());
		StickerPackService sharedStickers(&databases, &media);

		QStringList paths;
		const QList<QColor> colors = { Qt::red, Qt::green, Qt::blue };
		for (int i = 0; i < colors.size(); i++) {
			const QString path = dir.filePath(QStringLiteral("s%1.png").arg(i));
			QFile f(path);
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write(makePngBytes(colors.at(i), 32 + i, 32));
			f.close();
			paths.append(path);
		}

		StickerPackDocument doc(&sharedStickers);
		doc.resize(520, 640);
		auto* list = doc.findChild<QListWidget*>(QStringLiteral("StickerPackList"));
		QVERIFY(list);
		QCOMPARE(list->selectionMode(), QAbstractItemView::ExtendedSelection);
		QVERIFY(list->isSelectionRectVisible());

		// На риббоне нет старых QPushButton — там RibbonButton и комбо паков.
		QVERIFY(qobject_cast<QPushButton*>(
			doc.findChild<QWidget*>(QStringLiteral("StickerPackSaveButton"))) == nullptr);
		for (const char* name : { "StickerPackNewButton", "StickerPackOpenButton",
			"StickerPackSaveButton", "StickerPackAddButton", "StickerPackPasteButton",
			"StickerPackDeleteButton", "StickerPackExportButton", "StickerPackImportButton" }) {
			QVERIFY(doc.findChild<RibbonButton*>(QString::fromLatin1(name)) != nullptr);
		}
		QVERIFY(doc.findChild<QComboBox*>(QStringLiteral("StickerPackSelector")) != nullptr);

		QVERIFY(doc.createNewPack(QStringLiteral("keys_pack"),
			QStringLiteral("Keys"), QString()));
		QVERIFY(doc.addStickerFiles(paths));
		QCOMPARE(list->count(), 3);
		QVERIFY(doc.isModified());

		auto* saveBtn = doc.findChild<RibbonButton*>(QStringLiteral("StickerPackSaveButton"));
		emit saveBtn->clicked();
		QVERIFY(!doc.isModified());
		QCOMPARE(sharedStickers.packStickers(doc.currentPackId()).size(), 3);

		// Мультивыделение и удаление по горячей клавише Delete через QShortcut.
		list->clearSelection();
		list->item(0)->setSelected(true);
		list->item(2)->setSelected(true);
		QCOMPARE(list->selectedItems().size(), 2);
		QShortcut* deleteShortcut = nullptr;
		QShortcut* cutShortcut = nullptr;
		QShortcut* pasteShortcut = nullptr;
		for (auto* sc : doc.findChildren<QShortcut*>()) {
			if (sc->key() == QKeySequence(QKeySequence::Delete)) {
				deleteShortcut = sc;
			}
			if (sc->key() == QKeySequence(QKeySequence::Cut)) {
				cutShortcut = sc;
			}
			if (sc->key() == QKeySequence(QKeySequence::Paste)) {
				pasteShortcut = sc;
			}
		}
		QVERIFY(deleteShortcut && cutShortcut && pasteShortcut);
		emit deleteShortcut->activated();
		QCOMPARE(list->count(), 1);
		QVERIFY(doc.isModified());
		QCOMPARE(sharedStickers.packStickers(doc.currentPackId()).size(), 3);

		// Ctrl+X вырезает в буфер и удаляет из списка, Ctrl+V вставляет обратно.
		list->item(0)->setSelected(true);
		emit cutShortcut->activated();
		QCOMPARE(list->count(), 0);
		QVERIFY(QGuiApplication::clipboard()->mimeData()->hasFormat(
			QStringLiteral("application/x-redcomplex-stickers+json")));
		emit pasteShortcut->activated();
		QCOMPARE(list->count(), 1);

		// Вставка картинки из буфера обмена в пак.
		QImage yellow(24, 24, QImage::Format_RGB32);
		yellow.fill(Qt::yellow);
		QGuiApplication::clipboard()->setImage(yellow);
		QVERIFY(doc.pasteFromClipboard());
		QCOMPARE(list->count(), 2);

		// Экспорт выделенного (1) и всего (2), затем импорт через сервис базы.
		QVERIFY(doc.save());
		list->clearSelection();
		list->item(0)->setSelected(true);
		const QString selectedZip = dir.filePath(QStringLiteral("selected.zip"));
		const QString allZip = dir.filePath(QStringLiteral("all.zip"));
		QVERIFY(doc.exportToArchive(selectedZip));
		list->clearSelection();
		QVERIFY(doc.exportToArchive(allZip));
		const auto p1 = sharedStickers.importPack(selectedZip);
		const auto p2 = sharedStickers.importPack(allZip);
		QVERIFY(p1 && p2);
		QCOMPARE(sharedStickers.packStickers(*p1).size(), 1);
		QCOMPARE(sharedStickers.packStickers(*p2).size(), 2);

		// Открытие другой базы: сохранение идёт в неё, стандартная база чата не меняется.
		const QString customDb = dir.filePath(QStringLiteral("custom_stickers.db"));
		QString customPackId;
		{
			StickerPackService customService(&databases, &media, nullptr, customDb);
			QString error;
			QVERIFY(customService.verifyDatabase(&error));
			customPackId = customService.createPack(QStringLiteral("custom_only"),
				QStringLiteral("Custom"), {}, &error);
			QVERIFY2(!customPackId.isEmpty(), qPrintable(error));
		}
		QVERIFY(doc.openDatabase(customDb));
		QCOMPARE(doc.currentDatabasePath(), QFileInfo(customDb).absoluteFilePath());
		QCOMPARE(doc.currentPackId(), customPackId);
		QVERIFY(doc.addStickerFiles({ paths.first() }));
		QVERIFY(doc.save());
		{
			StickerPackService customCheck(&databases, &media, nullptr, customDb);
			QCOMPARE(customCheck.packStickers(customPackId).size(), 1);
		}
		QVERIFY(!sharedStickers.findPack(QStringLiteral("custom_only")).has_value());
		QVERIFY(sharedStickers.databasePath().isEmpty());

		QVERIFY(doc.openDatabase(QString()));
		QVERIFY(doc.currentDatabasePath().isEmpty());
	}
	QGuiApplication::clipboard()->clear();
}

void TestCollabNetwork::testStickers_UnencryptedMediaMigrationAndRename() {
	// 1. Старая зашифрованная collab_media.db конвертируется в открытую через ключ.
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		Resources resources;
		resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
		TestController controller;
		const auto types = makeTypesScope(controller.globalContext());
		const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
			QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
			QStringLiteral("collab_media/20261225120000-down.sql"), false);
		QVERIFY(mediaType != nullptr);
		controller.globalContext()->setVariable(
			QString::fromLatin1(SystemOptions::kChatMediaDbAlias),
			QStringLiteral("collab_media"));

		const QString path = QDir(dir.path()).filePath(QStringLiteral("collab_media.db"));
		const QByteArray key(32, 'k');
		{
			SQLiteConnection legacy;
			QVERIFY(legacy.open(QStringLiteral("file=%1;token=%2;")
				.arg(path, QString::fromLatin1(key.toHex()))));
			QVERIFY(legacy.execute(QStringLiteral(
				"CREATE TABLE legacy_marker (v TEXT);"
				"INSERT INTO legacy_marker (v) VALUES ('secret');")));
			legacy.close();
		}
		// Убеждаемся, что файл действительно не plaintext SQLite.
		QFile rawCheck(path);
		QVERIFY(rawCheck.open(QIODevice::ReadOnly));
		QVERIFY(!rawCheck.read(16).startsWith("SQLite format 3"));
		rawCheck.close();

		{
			DatabasesService databases(&resources, controller.globalContext());
			databases.setEncryptionKey(key);
			CollabMediaStore media(&databases, controller.globalContext());
			const QByteArray png = makePngBytes(Qt::cyan);
			QString error;
			const QString hash = media.put(png, QStringLiteral("image/png"), 0, &error);
			QVERIFY2(!hash.isEmpty(), qPrintable(error));
			QCOMPARE(media.get(hash), png);
		}

		QFile converted(path);
		QVERIFY(converted.open(QIODevice::ReadOnly));
		QVERIFY(converted.read(16).startsWith("SQLite format 3"));
		converted.close();
		QVERIFY(QFileInfo::exists(path + QStringLiteral(".encrypted.bak")));
	}

	// 2. Профиль без ключа (default): старый шифрованный файл откладывается в
	// .bak, новая открытая база работает без ошибки доступа к шифрованной БД.
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		Resources resources;
		resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
		TestController controller;
		const auto types = makeTypesScope(controller.globalContext());
		const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
			QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
			QStringLiteral("collab_media/20261225120000-down.sql"), false);
		const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
			QStringLiteral("stickers/20261225121000-up-Initialize-stickers.sql"),
			QStringLiteral("stickers/20261225121000-down.sql"), false);
		QVERIFY(mediaType && stickersType);
		controller.globalContext()->setVariable(
			QString::fromLatin1(SystemOptions::kChatMediaDbAlias),
			QStringLiteral("collab_media"));

		const QString path = QDir(dir.path()).filePath(QStringLiteral("collab_media.db"));
		{
			SQLiteConnection legacy;
			QVERIFY(legacy.open(QStringLiteral("file=%1;token=%2;")
				.arg(path, QString(64, QLatin1Char('a')))));
			legacy.close();
		}

		DatabasesService databases(&resources, controller.globalContext());
		// Ключ намеренно не задаётся — как в открытом профиле default.
		CollabMediaStore media(&databases, controller.globalContext());
		const QByteArray png = makePngBytes(Qt::darkGreen);
		QString error;
		const QString hash = media.put(png, QStringLiteral("image/png"), 0, &error);
		QVERIFY2(!hash.isEmpty(), qPrintable(error));
		QVERIFY(QFileInfo::exists(path + QStringLiteral(".encrypted.bak")));

		// Сохраняем стикер с этим медиа и перечитываем с диска новыми объектами.
		StickerPackService stickers(&databases, &media);
		const QString packId = stickers.createPack(QStringLiteral("rename_pack"),
			QStringLiteral("Rename"), {}, &error);
		QVERIFY2(!packId.isEmpty(), qPrintable(error));
		QFile pngFile(dir.filePath(QStringLiteral("one.png")));
		QVERIFY(pngFile.open(QIODevice::WriteOnly));
		pngFile.write(png);
		pngFile.close();
		const auto added1 = stickers.addStickerFromFile(packId, pngFile.fileName(), QStringLiteral("first"), &error);
		QVERIFY2(added1.has_value(), qPrintable(error));

		{
			StickerPackDocument doc(&stickers);
			auto* list = doc.findChild<QListWidget*>(QStringLiteral("StickerPackList"));
			QVERIFY(list);
			QVERIFY(!list->item(0)->icon().isNull());

			RenameStickerDialog dlg;
			dlg.setName(QString());
			dlg.accept();
			QVERIFY(dlg.result() != int(QDialog::Accepted));
			dlg.setName(QStringLiteral("ok_name"));
			dlg.accept();
			QCOMPARE(dlg.stickerName(), QStringLiteral("ok_name"));

			// Прямое переименование через API модели (до save() в базе старое имя).
			QVERIFY(doc.renameSticker(added1->id, QStringLiteral("second_name")));
			QVERIFY(doc.isModified());
			QVERIFY(list->item(0)->text().contains(QStringLiteral(":second_name:")));
			QVERIFY(!stickers.findSticker(QStringLiteral("rename_pack/second_name")).has_value());

			// Диалог через кнопку «Переименовать» риббона.
			auto* renameBtn = doc.findChild<RibbonButton*>(
				QStringLiteral("StickerPackRenameButton"));
			QVERIFY(renameBtn);
			QTimer::singleShot(20, &doc, [] {
				if (auto* dlg = qobject_cast<RenameStickerDialog*>(
					QApplication::activeModalWidget())) {
					dlg->setName(QStringLiteral("via_ribbon"));
					dlg->accept();
				}
			});
			emit renameBtn->clicked();
			QVERIFY(list->item(0)->text().contains(QStringLiteral(":via_ribbon:")));

			// Диалог по сигналу двойного щелчка списка.
			QTimer::singleShot(20, &doc, [] {
				if (auto* dlg = qobject_cast<RenameStickerDialog*>(
					QApplication::activeModalWidget())) {
					dlg->setName(QStringLiteral("via_dblclick"));
					dlg->accept();
				}
			});
			emit list->itemDoubleClicked(list->item(0));
			QVERIFY(list->item(0)->text().contains(QStringLiteral(":via_dblclick:")));

			// Контекстное меню содержит активный пункт «Переименовать».
			auto menuChecked = std::make_shared<bool>(false);
			QTimer::singleShot(20, &doc, [menuChecked] {
				auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
				if (!menu) {
					return;
				}
				for (auto* action : menu->actions()) {
					if (action->objectName() == QLatin1String("StickerMenuRename")) {
						*menuChecked = action->isEnabled();
					}
				}
				menu->close();
			});
			doc.showStickerContextMenu(doc.mapToGlobal(QPoint(10, 10)));
			QVERIFY(*menuChecked);

			QVERIFY(doc.save());
			QVERIFY(stickers.findSticker(QStringLiteral("rename_pack/via_dblclick")).has_value());
		}
	}
}

void TestCollabNetwork::testChatInput_MediaPasteDragDropAndPicker() {

	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString pngPath = dir.filePath(QStringLiteral("pic.png"));
	QFile pngFile(pngPath);
	QVERIFY(pngFile.open(QIODevice::WriteOnly));
	pngFile.write(makePngBytes(Qt::blue));
	pngFile.close();
	const QString videoPath = dir.filePath(QStringLiteral("clip.mp4"));
	QFile videoFile(videoPath);
	QVERIFY(videoFile.open(QIODevice::WriteOnly));
	videoFile.write("dummy-video-bytes");
	videoFile.close();

	ChatInput input;
	input.setText(QString());
	auto imagePastes = std::make_shared<int>(0);
	const QString imageHash(64, QLatin1Char('a'));
	const QString videoHash(64, QLatin1Char('b'));
	const QString pasteHash(64, QLatin1Char('c'));

	input.setMediaHandlers(
		[imageHash, videoHash](const QString& path, QString*) -> QString {
			if (path.endsWith(QLatin1String(".mp4"))) {
				return QStringLiteral("!video[clip](media:%1)").arg(videoHash);
			}
			return QStringLiteral("![pic](media:%1)").arg(imageHash);
		},
		[imagePastes, pasteHash](const QImage&, QString*) -> QString {
			(*imagePastes)++;
			return QStringLiteral("![paste](media:%1)").arg(pasteHash);
		});
	input.setStickerPacksLoader([]() {
		ChatStickerPackChoice pack;
		pack.id = QStringLiteral("p1");
		pack.name = QStringLiteral("fun");
		pack.title = QStringLiteral("Fun");
		const QStringList tokens = { QStringLiteral(":fun/cat:"),
			QStringLiteral(":fun/s1:"), QStringLiteral(":fun/s2:"),
			QStringLiteral(":fun/s3:"), QStringLiteral(":fun/s4:") };
		for (const auto& tok : tokens) {
			ChatStickerChoice sticker;
			sticker.token = tok;
			sticker.name = tok.section(QLatin1Char('/'), 1).section(QLatin1Char(':'), 0, 0);
			pack.stickers.append(sticker);
		}
		return QVector<ChatStickerPackChoice>{ pack };
	});

	QVERIFY(input.insertFileMedia(pngPath));
	QVERIFY(input.text().isEmpty());
	QCOMPARE(input.attachmentCount(), 1);
	auto* attachmentsArea = input.findChild<QWidget*>(
		QStringLiteral("ChatAttachmentsArea"));
	QVERIFY(attachmentsArea);
	QVERIFY(!attachmentsArea->isHidden());

	QWidget* editor = input.findChild<QWidget*>(QStringLiteral("ChatInputEditor"));
	QVERIFY(editor);

	QMimeData urlsMime;
	urlsMime.setUrls({ QUrl::fromLocalFile(videoPath) });
	QVERIFY(input.canDropMedia(&urlsMime));
	QVERIFY(input.dropMedia(&urlsMime));
	QCOMPARE(input.attachmentCount(), 2);
	QVERIFY(input.text().isEmpty());

	QImage blue(20, 20, QImage::Format_RGB32);
	blue.fill(Qt::blue);
	QGuiApplication::clipboard()->setImage(blue);
	QVERIFY(input.canPasteFromClipboard());

	// Ctrl+V идёт через ChatInputEditor::keyPressEvent и вставляет картинку.
	const int beforeHotkey = *imagePastes;
	QKeyEvent keyV(QEvent::KeyPress, Qt::Key_V, Qt::ControlModifier);
	QCoreApplication::sendEvent(editor, &keyV);
	QCOMPARE(*imagePastes, beforeHotkey + 1);
	QCOMPARE(input.attachmentCount(), 3);
	QVERIFY(input.text().isEmpty());

	// Контекстное меню «Вставить» активно для картинки буфера и вставляет её.
	auto contextMenuOk = std::make_shared<bool>(false);
	auto contextHandled = std::make_shared<bool>(false);
	const int beforeContext = *imagePastes;
	QTimer::singleShot(30, &input,
		[contextMenuOk, contextHandled, imagePastes, beforeContext] {
			auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
			if (!menu) {
				return;
			}
			*contextHandled = true;
			QAction* paste = nullptr;
			for (auto* action : menu->actions()) {
				if (action->text() == QStringLiteral("Вставить")) {
					paste = action;
				}
			}
			*contextMenuOk = paste && paste->isEnabled();
			if (paste) {
				paste->trigger();
			}
			menu->close();
		});
	QTimer::singleShot(600, &input, [contextHandled] {
		if (!*contextHandled) {
			if (auto* popup = QApplication::activePopupWidget()) {
				popup->close();
			}
		}
	});
	input.showContextMenu(input.mapToGlobal(QPoint(20, 20)));
	QVERIFY(*contextMenuOk);
	QCOMPARE(*imagePastes, beforeContext + 1);
	QCOMPARE(input.attachmentCount(), 4);

	// Меню «＋» содержит пункты картинки, видео, файла и вставки.
	auto addMenuOk = std::make_shared<bool>(false);
	auto addMenuHandled = std::make_shared<bool>(false);
	const int beforeMenuPaste = *imagePastes;
	QTimer::singleShot(30, &input,
		[addMenuOk, addMenuHandled, imagePastes, beforeMenuPaste] {
			auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
			if (!menu) {
				return;
			}
			*addMenuHandled = true;
			QAction* paste = nullptr;
			bool hasImage = false;
			bool hasVideo = false;
			bool hasFile = false;
			for (auto* action : menu->actions()) {
				if (action->text() == QStringLiteral("Изображение…")) {
					hasImage = true;
				}
				else if (action->text() == QStringLiteral("Видео…")) {
					hasVideo = true;
				}
				else if (action->text() == QStringLiteral("Файл…")) {
					hasFile = true;
				}
				else if (action->text() == QStringLiteral("Вставить")) {
					paste = action;
				}
			}
			*addMenuOk = hasImage && hasVideo && hasFile && paste && paste->isEnabled();
			if (paste) {
				paste->trigger();
			}
			menu->close();
		});
	QTimer::singleShot(600, &input, [addMenuHandled] {
		if (!*addMenuHandled) {
			if (auto* popup = QApplication::activePopupWidget()) {
				popup->close();
			}
		}
	});
	auto* menuButton = input.findChild<QToolButton*>(
		QStringLiteral("ChatInputMenuButton"));
	QVERIFY(menuButton);
	// Прямая эмиссия clicked синхронна, в отличие от анимированного click().
	emit menuButton->clicked();
	QVERIFY(*addMenuOk);
	QCOMPARE(*imagePastes, beforeMenuPaste + 1);
	QCOMPARE(input.attachmentCount(), 5);

	// Пикер эмодзи вставляет эмодзи в текст, а стикер — только отправляет.
	auto findPicker = []() -> QWidget* {
		for (QWidget* widget : QApplication::topLevelWidgets()) {
			if (widget->objectName() == QLatin1String("ChatEmojiStickerPicker")
				&& widget->isVisible()) {
				return widget;
			}
		}
		return nullptr;
	};
	input.setText(QString());
	input.openEmojiStickerPicker();
	QWidget* picker = findPicker();
	QVERIFY(picker);
	for (auto* button : picker->findChildren<QToolButton*>()) {
		if (button->property("chatEmoji").toString() == QStringLiteral("😀")) {
			button->click();
			break;
		}
	}
	QVERIFY(input.text().contains(QStringLiteral("😀")));

	input.setText(QStringLiteral("черновик"));
	input.openEmojiStickerPicker();
	picker = findPicker();
	QVERIFY(picker);
	auto* tabs = picker->findChild<QTabWidget*>();
	QVERIFY(tabs);
	tabs->setCurrentIndex(1);
	QApplication::processEvents();

	const QStringList wantedTokens = { QStringLiteral(":fun/cat:"),
		QStringLiteral(":fun/s1:"), QStringLiteral(":fun/s2:"),
		QStringLiteral(":fun/s3:"), QStringLiteral(":fun/s4:") };
	QVector<QToolButton*> ordered;
	for (const auto& tok : wantedTokens) {
		for (auto* button : picker->findChildren<QToolButton*>()) {
			if (button->property("chatStickerToken").toString() == tok) {
				ordered.append(button);
				break;
			}
		}
	}
	QCOMPARE(ordered.size(), 5);

	// Слева направо и сверху вниз: первая строка слева, следующие ниже.
	const QPoint p0 = ordered.at(0)->pos();
	const QPoint p1 = ordered.at(1)->pos();
	const QPoint p4 = ordered.at(4)->pos();
	QCOMPARE(p0.y(), p1.y());
	QVERIFY(p1.x() > p0.x());
	QVERIFY(p0.x() <= 20);
	QVERIFY(p4.y() > p0.y());
	QCOMPARE(qAbs(p4.x() - p0.x()), 0);

	QSignalSpy stickerSend(&input, &ChatInput::stickerSendRequested);
	ordered.at(0)->click();
	QCOMPARE(stickerSend.count(), 1);
	QCOMPARE(stickerSend.first().at(0).toString(), QStringLiteral(":fun/cat:"));
	// Текст в строке ввода не вставлен и черновик с вложениями не изменён.
	QCOMPARE(input.text(), QStringLiteral("черновик"));
	QCOMPARE(input.attachmentCount(), 5);

	// ChatWidget пробрасывает сигнал немедленной отправки стикера наружу.
	ChatWidget composite;
	composite.setInputText(QStringLiteral("текст"));
	QSignalSpy forwarded(&composite, &ChatWidget::stickerSubmitted);
	emit composite.inputWidget()->stickerSendRequested(QStringLiteral(":fun/cat:"));
	QCOMPARE(forwarded.count(), 1);
	QCOMPARE(composite.inputText(), QStringLiteral("текст"));

	QGuiApplication::clipboard()->clear();
}

void TestCollabNetwork::testChatInput_AttachmentAreaAndArbitraryFiles() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString pngPath = dir.filePath(QStringLiteral("pic.png"));
	QFile pngFile(pngPath);
	QVERIFY(pngFile.open(QIODevice::WriteOnly));
	pngFile.write(makePngBytes(Qt::blue));
	pngFile.close();

	const QString customPath = dir.filePath(QStringLiteral("report.final.customext"));
	const QByteArray customBytes("custom-attachment-bytes");
	QFile customFile(customPath);
	QVERIFY(customFile.open(QIODevice::WriteOnly));
	customFile.write(customBytes);
	customFile.close();

	const QString bundlePath = dir.filePath(QStringLiteral("bundle.tar.gz"));
	const QByteArray bundleBytes("tar-gzip-payload");
	QFile bundleFile(bundlePath);
	QVERIFY(bundleFile.open(QIODevice::WriteOnly));
	bundleFile.write(bundleBytes);
	bundleFile.close();

	TestController controller;
	CollabMediaStore media(nullptr, controller.globalContext());
	CollabHostService host(nullptr, nullptr,
		std::make_unique<MemoryStorage>());
	host.setMediaStore(&media);

	CollabChatWidget widget(&host, QString(), QStringLiteral("local-attachments"),
		nullptr);
	widget.resize(560, 680);
	widget.show();
	auto* chat = widget.findChild<ChatWidget*>();
	QVERIFY(chat);
	ChatInput* input = chat->inputWidget();
	QVERIFY(input);
	QApplication::processEvents();
	const int heightWithoutAttachments = input->preferredHeight();

	QVERIFY(input->insertFileMedia(pngPath));
	QVERIFY(input->insertFileMedia(customPath));
	QVERIFY(input->insertFileMedia(customPath));
	QCOMPARE(input->attachmentCount(), 3);
	QVERIFY(input->text().isEmpty());

	auto* area = input->findChild<QWidget*>(QStringLiteral("ChatAttachmentsArea"));
	QWidget* editor = input->findChild<QWidget*>(QStringLiteral("ChatInputEditor"));
	QVERIFY(area);
	QVERIFY(editor);
	QVERIFY(!area->isHidden());
	QVERIFY(area->mapToGlobal(QPoint(0, 0)).y()
		< editor->mapToGlobal(QPoint(0, 0)).y());
	QVERIFY(input->preferredHeight() > heightWithoutAttachments);

	// Кнопка «✕» удаляет только выбранное вложение, черновик не трогает.
	widget.setInputText(QStringLiteral("черновик остаётся"));
	QVector<QToolButton*> customRemoveButtons;
	for (auto* button : input->findChildren<QToolButton*>(
		QStringLiteral("ChatAttachmentRemoveButton"))) {
		if (button->parentWidget()->property("fileName").toString()
			== QFileInfo(customPath).fileName()) {
			customRemoveButtons.append(button);
		}
	}
	QCOMPARE(customRemoveButtons.size(), 2);
	customRemoveButtons.at(1)->click();
	QApplication::processEvents();
	QCOMPARE(input->attachmentCount(), 2);
	QCOMPARE(input->text(), QStringLiteral("черновик остаётся"));

	// Перетаскивание принимает произвольный файл, а не только медиа.
	QMimeData fileMime;
	fileMime.setUrls({ QUrl::fromLocalFile(bundlePath) });
	QVERIFY(input->canDropMedia(&fileMime));
	QVERIFY(input->dropMedia(&fileMime));
	QCOMPARE(input->attachmentCount(), 3);

	// Буфер с локальным URL и превью картинки вставляет сам файл, а не превью.
	auto* clipboardMime = new QMimeData();
	clipboardMime->setUrls({ QUrl::fromLocalFile(bundlePath) });
	QImage previewImage(16, 16, QImage::Format_RGB32);
	previewImage.fill(Qt::red);
	clipboardMime->setImageData(previewImage);
	QGuiApplication::clipboard()->setMimeData(clipboardMime);
	QVERIFY(input->canPasteFromClipboard());
	QVERIFY(input->pasteFromClipboard());
	QCOMPARE(input->attachmentCount(), 4);
	QCOMPARE(input->attachmentFileNames().last(),
		QStringLiteral("bundle.tar.gz"));
	QGuiApplication::clipboard()->clear();

	widget.setInputText(QStringLiteral("смотрите вложения"));
	auto* sendButton = input->findChild<QToolButton*>(
		QStringLiteral("ChatInputSendButton"));
	QVERIFY(sendButton);
	emit sendButton->clicked();
	QCOMPARE(chat->model()->count(), 1);
	QVERIFY(input->text().isEmpty());
	QCOMPARE(input->attachmentCount(), 0);
	QVERIFY(area->isHidden());

	const CollabChatMessage first = chat->model()->entries().first()
		.data.value<CollabChatMessage>();
	QVERIFY(first.text.startsWith(QStringLiteral("смотрите вложения")));
	int imageBlocks = 0;
	int fileBlocks = 0;
	int videoBlocks = 0;
	for (const auto& block : Markdown::parse(first.text)) {
		if (std::get_if<Markdown::ImageBlock>(&block.content)) {
			imageBlocks++;
		}
		else if (std::get_if<Markdown::FileBlock>(&block.content)) {
			fileBlocks++;
		}
		else if (std::get_if<Markdown::VideoBlock>(&block.content)) {
			videoBlocks++;
		}
	}
	QCOMPARE(imageBlocks, 1);
	QCOMPARE(fileBlocks, 3);
	QCOMPARE(videoBlocks, 0);

	QJsonObject fileAttachment;
	for (const auto& value : first.attachments) {
		const QJsonObject item = value.toObject();
		if (item.value(QStringLiteral("name")).toString()
			== QFileInfo(customPath).fileName()) {
			fileAttachment = item;
		}
	}
	QCOMPARE(fileAttachment.value(QStringLiteral("kind")).toString(),
		QStringLiteral("file"));
	const QString customHash = fileAttachment.value(QStringLiteral("hash")).toString();
	QVERIFY(CollabMediaStore::isHexHash(customHash));
	const QString materialized = media.materializeFile(customHash,
		QFileInfo(customPath).fileName());
	QVERIFY(materialized.endsWith(QFileInfo(customPath).fileName()));
	QFile materializedFile(materialized);
	QVERIFY(materializedFile.open(QIODevice::ReadOnly));
	QCOMPARE(materializedFile.readAll(), customBytes);
	materializedFile.close();

	const QString traversalMaterialized = media.materializeFile(customHash,
		QStringLiteral("../../outside.customext"));
	QCOMPARE(QFileInfo(traversalMaterialized).fileName(),
		QStringLiteral("outside.customext"));
	QCOMPARE(QFileInfo(traversalMaterialized).absolutePath(),
		QFileInfo(materialized).absolutePath());

	// Повторная отправка без текста: одно вложение уходит как сообщение само по себе.
	widget.setInputText(QString());
	QVERIFY(input->insertFileMedia(customPath));
	QCOMPARE(input->attachmentCount(), 1);
	emit sendButton->clicked();
	QCOMPARE(chat->model()->count(), 2);
	QVERIFY(input->text().isEmpty());
	QCOMPARE(input->attachmentCount(), 0);
	const CollabChatMessage second = chat->model()->entries().last()
		.data.value<CollabChatMessage>();
	const auto secondBlocks = Markdown::parse(second.text);
	QCOMPARE(secondBlocks.size(), 1);
	QVERIFY(std::get_if<Markdown::FileBlock>(&secondBlocks.first().content) != nullptr);
}

void TestCollabNetwork::testChat_DropFilesEverywhereAndSendAllAsGroup() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	QStringList imagePaths;
	const QList<QColor> imageColors = { QColor(230, 30, 30), QColor(30, 200, 40),
		QColor(30, 60, 230), QColor(230, 190, 30) };
	for (int i = 0; i < 4; i++) {
		const bool jpeg = (i % 2 == 0);
		const QString path = dir.filePath(QStringLiteral("photo_%1.%2")
			.arg(i).arg(jpeg ? QStringLiteral("jpg") : QStringLiteral("png")));
		QImage image(72, 48, QImage::Format_RGB32);
		image.fill(imageColors.at(i));
		QVERIFY(image.save(path, jpeg ? "JPG" : "PNG"));
		imagePaths.append(path);
	}
	QStringList filePaths;
	for (int i = 0; i < 4; i++) {
		const QString path = dir.filePath(QStringLiteral("document_%1.custom").arg(i));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		const QByteArray payload = QByteArrayLiteral("payload-")
			+ QByteArray::number(i + 100);
		file.write(payload);
		file.close();
		filePaths.append(path);
	}
	const QString outsidePath = dir.filePath(QStringLiteral("outside.txt"));
	QFile outsideFile(outsidePath);
	QVERIFY(outsideFile.open(QIODevice::WriteOnly));
	outsideFile.write("outside");
	outsideFile.close();

	TestController controller;
	CollabMediaStore media(nullptr, controller.globalContext());
	CollabHostService host(nullptr, nullptr,
		std::make_unique<MemoryStorage>());
	host.setMediaStore(&media);

	class TestDocumentArea final : public DocumentArea {
	public:
		using DocumentArea::dropEvent;
	};
	TestDocumentArea documentArea;
	documentArea.resize(1100, 900);
	CollabChatWidget widget(&host, QString(), QStringLiteral("drop-all"),
		nullptr, &documentArea);
	widget.setGeometry(20, 20, 760, 700);
	documentArea.show();
	widget.raise();
	widget.show();
	QApplication::processEvents();

	ChatWidget* chat = widget.findChild<ChatWidget*>();
	QVERIFY(chat);
	ChatInput* input = chat->inputWidget();
	QVERIFY(input);
	QSignalSpy globalDropSpy(&documentArea, &DocumentArea::fileDropped);

	QVERIFY(widget.acceptDrops());
	struct DropResult {
		bool enterAccepted = false;
		bool dropAccepted = false;
	};
	auto dropFilesOn = [&](QWidget* target, const QPoint& localPos,
		const QStringList& paths) {
		QMimeData mime;
		QList<QUrl> urls;
		for (const auto& path : paths) {
			urls.append(QUrl::fromLocalFile(path));
		}
		mime.setUrls(urls);
		QDragEnterEvent enter(localPos, Qt::CopyAction, &mime, Qt::LeftButton,
			Qt::NoModifier);
		QApplication::sendEvent(target, &enter);
		QDropEvent drop(QPointF(localPos), Qt::CopyAction, &mime, Qt::LeftButton,
			Qt::NoModifier);
		QApplication::sendEvent(target, &drop);
		return DropResult{ enter.isAccepted(), drop.isAccepted() };
	};

	auto* headerLabel = widget.findChild<QLabel*>(
		QStringLiteral("CollabChatChannel"));
	auto* history = widget.findChild<ChatFeedView*>();
	QWidget* editor = input->findChild<QWidget*>(
		QStringLiteral("ChatInputEditor"));
	QVERIFY(headerLabel);
	QVERIFY(history);
	QVERIFY(editor);

	// Сброс на любой виджет чата перехватывается вложениями чата: оба файла
	// добавляются по одному разу, DocumentArea сигнал не получает.
	DropResult first = dropFilesOn(headerLabel, headerLabel->rect().center(),
		{ imagePaths.at(0), imagePaths.at(1) });
	QVERIFY(first.enterAccepted && first.dropAccepted);
	QCOMPARE(input->attachmentCount(), 2);

	QWidget* historyTarget = history->viewport();
	QVERIFY(historyTarget);
	DropResult second = dropFilesOn(historyTarget,
		historyTarget->rect().center(), { imagePaths.at(2), imagePaths.at(3) });
	QVERIFY(second.enterAccepted && second.dropAccepted);
	QCOMPARE(input->attachmentCount(), 4);

	// Прямой сброс на редактор и его viewport тоже обрабатывается без дублей.
	auto* scrollEditor = qobject_cast<QAbstractScrollArea*>(editor);
	QVERIFY(scrollEditor);
	DropResult third = dropFilesOn(scrollEditor->viewport(),
		scrollEditor->viewport()->rect().center(),
		{ filePaths.at(0), filePaths.at(1) });
	QVERIFY(third.enterAccepted && third.dropAccepted);
	QCOMPARE(input->attachmentCount(), 6);

	auto* area = input->findChild<QWidget*>(QStringLiteral("ChatAttachmentsArea"));
	QVERIFY(area && !area->isHidden());
	auto* chip = area->findChild<QFrame*>(QStringLiteral("ChatAttachmentItem"));
	QVERIFY(chip);
	DropResult fourth = dropFilesOn(chip, chip->rect().center(),
		{ filePaths.at(2), filePaths.at(3) });
	QVERIFY(fourth.enterAccepted && fourth.dropAccepted);
	QCOMPARE(input->attachmentCount(), 8);
	QCOMPARE(globalDropSpy.count(), 0);
	QCOMPARE(input->attachmentFileNames(), QStringList({
		QStringLiteral("photo_0.jpg"), QStringLiteral("photo_1.png"),
		QStringLiteral("photo_2.jpg"), QStringLiteral("photo_3.png"),
		QStringLiteral("document_0.custom"), QStringLiteral("document_1.custom"),
		QStringLiteral("document_2.custom"), QStringLiteral("document_3.custom")
	}));

	// Сброс вне чата по-прежнему принадлежит глобальному DocumentArea.
	QMimeData outsideMime;
	outsideMime.setUrls({ QUrl::fromLocalFile(outsidePath) });
	const QPointF outsideLocal = QPointF(1000, 850);
	QDropEvent outsideDrop(outsideLocal, Qt::CopyAction, &outsideMime,
		Qt::LeftButton, Qt::NoModifier);
	documentArea.dropEvent(&outsideDrop);
	QVERIFY(outsideDrop.isAccepted());
	QCOMPARE(globalDropSpy.count(), 1);
	QCOMPARE(globalDropSpy.first().at(0).toString(),
		QFileInfo(outsidePath).absoluteFilePath());
	QCOMPARE(input->attachmentCount(), 8);

	widget.setInputText(QStringLiteral("общий альбом"));
	auto* sendButton = input->findChild<QToolButton*>(
		QStringLiteral("ChatInputSendButton"));
	QVERIFY(sendButton);
	emit sendButton->clicked();
	QApplication::processEvents();

	QCOMPARE(chat->model()->count(), 1);
	QCOMPARE(globalDropSpy.count(), 1);
	QVERIFY(input->text().isEmpty());
	QCOMPARE(input->attachmentCount(), 0);

	const CollabChatMessage sent = chat->model()->entries().first()
		.data.value<CollabChatMessage>();
	QCOMPARE(sent.attachments.size(), 8);
	QCOMPARE(CollabMediaStore::hashesInText(sent.text).size(), 8);
	const auto blocks = Markdown::parse(sent.text);
	QCOMPARE(blocks.size(), 9);

	QCOMPARE(history->entries().size(), 1);
	const Feed::Entry viewEntry = history->entries().first();
	QCOMPARE(viewEntry.cards.size(), 2);
	QCOMPARE(viewEntry.cards.at(1).blocks.size(), 9);

	QVector<Feed::AttachmentGroupWidget*> groups;
	int standaloneFiles = 0;
	for (auto* child : history->findChildren<Feed::BlockWidget*>()) {
		if (auto* groupWidget = dynamic_cast<Feed::AttachmentGroupWidget*>(child)) {
			groups.append(groupWidget);
		}
		else if (dynamic_cast<Feed::FileBlockWidget*>(child)) {
			standaloneFiles++;
		}
	}
	QCOMPARE(groups.size(), 1);
	QCOMPARE(groups.at(0)->itemCount(), 8);
	QCOMPARE(standaloneFiles, 0);
	QApplication::processEvents();
	for (int i = 0; i < groups.at(0)->itemCount(); i++) {
		for (int j = i + 1; j < groups.at(0)->itemCount(); j++) {
			QVERIFY(!groups.at(0)->itemRect(i).intersects(
				groups.at(0)->itemRect(j)));
		}
	}

	// В группе должны отрисоваться именно байты всех четырёх картинок (JPG и PNG),
	// а не тёмная заглушка недоступного изображения.
	const QImage renderedGroup = groups.at(0)->grab().toImage();
	const qreal dpr = renderedGroup.devicePixelRatio();
	for (int i = 0; i < 4; i++) {
		const QRect tile = groups.at(0)->itemRect(i);
		const QPoint pixelPoint = (QPointF(tile.center()) * dpr).toPoint();
		const QColor pixel = renderedGroup.pixelColor(pixelPoint);
		QVERIFY2(qAbs(pixel.red() - imageColors.at(i).red()) < 45
			&& qAbs(pixel.green() - imageColors.at(i).green()) < 45
			&& qAbs(pixel.blue() - imageColors.at(i).blue()) < 45,
			qPrintable(QStringLiteral("Плитка %1 не отрисована: %2").arg(i)
				.arg(pixel.name())));
	}
}

void TestCollabNetwork::testChat_StickerImmediateSendAndHistoryBlock() {
	const QString shippedTheme = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/assets/themes/dark/chat.yaml");
	const ChatTheme dark = ChatTheme::loadFromFile(shippedTheme);
	QCOMPARE(dark.stickerMaxWidth, 200);
	QCOMPARE(dark.stickerMaxHeight, 200);
	QCOMPARE(dark.stickerPlaceholderHeight, 120);

	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString customYamlPath = dir.filePath(QStringLiteral("chat_custom.yaml"));
	QFile customYaml(customYamlPath);
	QVERIFY(customYaml.open(QIODevice::WriteOnly | QIODevice::Text));
	customYaml.write("chat:\n  metrics:\n    stickerMaxWidth: 240\n"
		"    stickerMaxHeight: 180\n    stickerPlaceholderHeight: 90\n");
	customYaml.close();
	const ChatTheme customTheme = ChatTheme::loadFromFile(customYamlPath);
	QCOMPARE(customTheme.stickerMaxWidth, 240);
	QCOMPARE(customTheme.stickerMaxHeight, 180);
	QCOMPARE(customTheme.stickerPlaceholderHeight, 90);

	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
		QStringLiteral("stickers/20261225121000-up-Initialize-stickers.sql"),
		QStringLiteral("stickers/20261225121000-down.sql"), false);
	const auto mediaType = addDbTypeToScope(types, QStringLiteral("collab_media"),
		QStringLiteral("collab_media/20261225120000-up-Initialize-media.sql"),
		QStringLiteral("collab_media/20261225120000-down.sql"), false);
	QVERIFY(stickersType && mediaType);

	{
		DatabasesService databases(&resources, controller.globalContext());
		CollabMediaStore media(&databases, controller.globalContext());
		StickerPackService stickers(&databases, &media);
		QString error;
		const QString packId = stickers.createPack(QStringLiteral("fun"),
			QStringLiteral("Fun"), {}, &error);
		QVERIFY2(!packId.isEmpty(), qPrintable(error));
		const QByteArray png = makePngBytes(Qt::darkBlue, 120, 80);
		QFile f(dir.filePath(QStringLiteral("cat.png")));
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(png);
		f.close();
		const auto added = stickers.addStickerFromFile(packId, f.fileName(),
			QStringLiteral("cat"), &error);
		QVERIFY2(added.has_value(), qPrintable(error));

		CollabHostService host(nullptr, nullptr,
			std::make_unique<MemoryStorage>());
		host.setMediaStore(&media);
		host.setStickerPackService(&stickers);

		CollabChatWidget widget(&host, QString(), QStringLiteral("local-stickers"),
			nullptr);
		widget.resize(520, 640);
		widget.setStickerService(&stickers);
		widget.setTheme(customTheme);
		widget.show();

		auto* chat = widget.findChild<ChatWidget*>();
		QVERIFY(chat);
		QCOMPARE(chat->blockContext().stickerMaxWidth, 240);
		QCOMPARE(chat->blockContext().stickerMaxHeight, 180);
		QCOMPARE(chat->blockContext().stickerPlaceholderHeight, 90);

		// Черновик в строке ввода заранее, стикер выбираем из пикера кнопкой.
		widget.setInputText(QStringLiteral("мой черновик"));
		chat->inputWidget()->setFocus(Qt::OtherFocusReason);
		chat->inputWidget()->openEmojiStickerPicker();
		QWidget* picker = nullptr;
		for (QWidget* top : QApplication::topLevelWidgets()) {
			if (top->objectName() == QLatin1String("ChatEmojiStickerPicker")
				&& top->isVisible()) {
				picker = top;
			}
		}
		QVERIFY(picker);
		auto* tabs = picker->findChild<QTabWidget*>();
		QVERIFY(tabs);
		tabs->setCurrentIndex(1);
		QApplication::processEvents();
		const QString expectedToken = StickerPackService::markdownToken(packId,
			QStringLiteral("cat"));
		QToolButton* stickerButton = nullptr;
		for (auto* b : picker->findChildren<QToolButton*>()) {
			if (b->property("chatStickerToken").toString() == expectedToken) {
				stickerButton = b;
				break;
			}
		}
		QVERIFY(stickerButton);
		stickerButton->click();
		QApplication::processEvents();

		// Стикер сразу отправлен в историю, а черновик не очищен и не изменён.
		QCOMPARE(chat->inputText(), QStringLiteral("мой черновик"));
		const auto history = host.localChatHistory(
			QStringLiteral("local-stickers"), 10);
		QVERIFY(!history.isEmpty());
		QCOMPARE(history.first().text, expectedToken);
		QCOMPARE(history.first().kind, QStringLiteral("sticker"));
		QCOMPARE(history.first().attachments.size(), 1);
		const QJsonObject att = history.first().attachments.first().toObject();
		QCOMPARE(att.value(QStringLiteral("kind")).toString(),
			QStringLiteral("sticker"));
		QCOMPARE(att.value(QStringLiteral("name")).toString(),
			packId + QStringLiteral("/cat"));
		// И в истории блок стикера находит байты и в паке, и через вложения.
		QCOMPARE(chat->blockContext().stickerMedia(expectedToken).data, png);

		QWidget* stickerWidget = widget.findChild<QWidget*>(
			QStringLiteral("FeedStickerBlock"));
		QVERIFY(stickerWidget != nullptr);
		auto* sw = static_cast<Feed::StickerBlockWidget*>(stickerWidget);
		QVERIFY(!sw->hasSelectableText());
		// 120x80 в пределах 240x180 масштабируется до ширины 240 (высота 160).
		QCOMPARE(sw->targetSize(400), QSize(240, 160));
		QCOMPARE(sw->heightForWidth(400), 160 + 2 * Feed::kBlockMargin);

		// Блок стикера есть в дереве ленты, а не только в данных модели.
		QVERIFY(widget.findChildren<QWidget*>(
			QStringLiteral("FeedStickerBlock")).size() == 1);
		widget.close();
	}
}

void TestCollabNetwork::testStickers_SelfContainedAndDownloadsPack() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	Resources resources;
	resources.Directories.set(QStringLiteral("path.databases"), QDir(dir.path()));
	TestController controller;
	const auto types = makeTypesScope(controller.globalContext());
	// Намеренно регистрируем ТОЛЬКО тип stickers: типа collab_media в контексте
	// нет вообще — любая скрытая зависимость паков от медиа-БД проявится сразу.
	const auto stickersType = addDbTypeToScope(types, QStringLiteral("stickers"),
		QString(), QString(), false);
	QVERIFY(stickersType != nullptr);

	const QByteArray png = makePngBytes(Qt::darkCyan, 64, 40);
	const QByteArray gif = QByteArray::fromHex(
		"47494638396101000100800000000000FFFFFF21F90401000000002C00000000010001000002024401003B");
	QVERIFY(!QImage::fromData(gif).isNull());
	const QByteArray video("fake-video-clip-bytes", 21);

	QString packId;
	QString exportedIdPack;
	{
		DatabasesService databases(&resources, controller.globalContext());
		StickerPackService stickers(&databases, nullptr);
		QString error;
		QVERIFY(stickers.verifyDatabase(&error));
		packId = stickers.createPack(QStringLiteral("self_pack"),
			QStringLiteral("Self Contained"), {}, &error);
		QVERIFY2(!packId.isEmpty(), qPrintable(error));

		const auto sPng = stickers.addStickerFromData(packId, png,
			QStringLiteral("image/png"), QStringLiteral("cat"), QString(), &error);
		QVERIFY2(sPng.has_value(), qPrintable(error));
		const auto sGif = stickers.addStickerFromData(packId, gif,
			QStringLiteral("image/gif"), QStringLiteral("anim"), QString(), &error);
		QVERIFY2(sGif.has_value(), qPrintable(error));
		const auto sVideo = stickers.addStickerFromData(packId, video,
			QStringLiteral("video/mp4"), QStringLiteral("clip"), QString(), &error, 2500);
		QVERIFY2(sVideo.has_value(), qPrintable(error));

		const QString gifToken = StickerPackService::markdownToken(packId,
			sGif->name);
		const auto gifMedia = stickers.stickerMedia(gifToken);
		QVERIFY(gifMedia.has_value());
		QCOMPARE(gifMedia->data, gif);
		QCOMPARE(gifMedia->mime, QStringLiteral("image/gif"));

		const QString videoToken = StickerPackService::markdownToken(packId,
			sVideo->name);
		const auto vidMedia = stickers.stickerMedia(videoToken);
		QVERIFY(vidMedia.has_value());
		QCOMPARE(vidMedia->data, video);
		QCOMPARE(vidMedia->mime, QStringLiteral("video/mp4"));
		QCOMPARE(vidMedia->durationMs, 2500);
		// Видео-стикер не даёт QPixmap кадра, но байты и mime доступны.
		QVERIFY(!stickers.stickerData(videoToken).isEmpty());

		// Токен по UUID пака тоже разрешается (устойчивость к одноимённым пакам).
		QVERIFY(stickers.stickerMedia(StickerPackService::markdownToken(packId,
			sPng->name)).has_value());

		const QString zipPath = dir.filePath(QStringLiteral("self_pack.zip"));
		QVERIFY2(stickers.exportPack(packId, zipPath, &error), qPrintable(error));
		const auto importedId = stickers.importPack(zipPath, &error);
		QVERIFY2(importedId.has_value(), qPrintable(error));
		exportedIdPack = *importedId;
		const auto importedStickers = stickers.packStickers(*importedId, true);
		QCOMPARE(importedStickers.size(), 3);
		for (const auto& s : importedStickers) {
			if (s.mime == QLatin1String("image/gif")) {
				QCOMPARE(s.data, gif);
			}
			else if (s.mime == QLatin1String("video/mp4")) {
				QCOMPARE(s.data, video);
				QCOMPARE(s.durationMs, 2500);
			}
			else {
				QCOMPARE(s.data, png);
			}
		}

		// Пак downloads: дедупликация по sha256 (с verifiedHash и без него) и
		// обновление last_used_at без создания копий.
		const QString downloadsId = stickers.ensureDownloadsPack();
		QCOMPARE(downloadsId, QString::fromLatin1(StickerPackService::kDownloadsPackId));
		const QString hashA = CollabMediaStore::hashForData(png);
		const auto d1 = stickers.saveDownloadedSticker(png,
			QStringLiteral("image/png"), QStringLiteral("one"), QString(), 0,
			QString(), &error);
		QVERIFY2(d1.has_value(), qPrintable(error));
		QCOMPARE(d1->mediaHash, hashA);
		const auto d2 = stickers.saveDownloadedSticker(png,
			QStringLiteral("image/png"), QStringLiteral("two"), QString(), 0,
			hashA, &error);
		QVERIFY2(d2.has_value(), qPrintable(error));
		QCOMPARE(d2->id, d1->id);
		QCOMPARE(stickers.packStickers(downloadsId).size(), 1);

		const auto d3 = stickers.saveDownloadedSticker(video,
			QStringLiteral("video/mp4"), QStringLiteral("vclip"), QString(), 700,
			QString(), &error);
		QVERIFY2(d3.has_value(), qPrintable(error));
		QCOMPARE(stickers.packStickers(downloadsId).size(), 2);
		QVERIFY(!stickers.packStickers(packId).isEmpty());
	}

	// Новые объекты сервиса на том же файле базы: байты читаются из BLOB и
	// отображаются в документе без участия collab_media.
	{
		DatabasesService databases2(&resources, controller.globalContext());
		StickerPackService stickers2(&databases2, nullptr);
		StickerPackDocument doc(&stickers2);
		auto* list = doc.findChild<QListWidget*>(QStringLiteral("StickerPackList"));
		QVERIFY(list);
		auto* combo = doc.findChild<QComboBox*>(QStringLiteral("StickerPackSelector"));
		QVERIFY(combo);
		const int packIdx = combo->findData(packId);
		QVERIFY(packIdx >= 0);
		combo->setCurrentIndex(packIdx);
		combo->activated(packIdx);
		QApplication::processEvents();
		QCOMPARE(list->count(), 3);
		for (int i = 0; i < list->count(); ++i) {
			QVERIFY(!list->item(i)->icon().isNull());
			QVERIFY(!list->item(i)->icon().availableSizes().isEmpty());
		}
		QVERIFY(stickers2.findPack(exportedIdPack).has_value());
	}
}

void TestCollabNetwork::testStickers_NetworkDeliveryToDownloads() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 251,
		QStringLiteral("Alice"), true);
	auto bobNetwork = makeService(bobController, network, 252,
		QStringLiteral("Bob"), true);
	QVERIFY(aliceNetwork && bobNetwork);

	QTemporaryDir dirA;
	QTemporaryDir dirB;
	QVERIFY(dirA.isValid() && dirB.isValid());
	Resources resA;
	Resources resB;
	resA.Directories.set(QStringLiteral("path.databases"), QDir(dirA.path()));
	resB.Directories.set(QStringLiteral("path.databases"), QDir(dirB.path()));

	const auto typesA = makeTypesScope(aliceController.globalContext());
	const auto typesB = makeTypesScope(bobController.globalContext());
	// Удерживаем сильные ссылки на контексты типов: дерево контекстов слабое.
	const auto typeSA = addDbTypeToScope(typesA, QStringLiteral("stickers"), {}, {}, false);
	const auto typeSB = addDbTypeToScope(typesB, QStringLiteral("stickers"), {}, {}, false);
	const auto typeMA = addDbTypeToScope(typesA, QStringLiteral("collab_media"), {}, {}, false);
	const auto typeMB = addDbTypeToScope(typesB, QStringLiteral("collab_media"), {}, {}, false);
	QVERIFY(typeSA && typeSB && typeMA && typeMB);

	{
		DatabasesService dbA(&resA, aliceController.globalContext());
		DatabasesService dbB(&resB, bobController.globalContext());
		CollabMediaStore aliceMedia(&dbA, aliceController.globalContext());
		CollabMediaStore bobMedia(&dbB, bobController.globalContext());
		StickerPackService aliceStickers(&dbA, &aliceMedia);
		StickerPackService bobStickers(&dbB, &bobMedia);

		QString error;
		const QString bobPack = bobStickers.createPack(QStringLiteral("bob_pack"),
			QStringLiteral("Bob Pack"), {}, &error);
		QVERIFY2(!bobPack.isEmpty(), qPrintable(error));
		const QByteArray smallPng = makePngBytes(Qt::red, 32, 24);
		const auto smallSt = bobStickers.addStickerFromData(bobPack, smallPng,
			QStringLiteral("image/png"), QStringLiteral("cat"), QString(), &error);
		QVERIFY2(smallSt.has_value(), qPrintable(error));

		// Шумная картинка > 512 КиБ: не пушится с сообщением, скачивается по запросу.
		QImage noise(480, 480, QImage::Format_RGB32);
		for (int y = 0; y < noise.height(); ++y) {
			for (int x = 0; x < noise.width(); ++x) {
				noise.setPixel(x, y, int(((quint32(x) * 2654435761u) ^ (quint32(y) * 2246822519u) ^ (quint32(x + y) * 3266489917u)) & 0xffffffu));
			}
		}
		QByteArray bigPng;
		{
			QBuffer buffer(&bigPng);
			buffer.open(QIODevice::WriteOnly);
			QVERIFY(noise.save(&buffer, "PNG"));
		}
		QVERIFY(bigPng.size() > 512 * 1024);
		const auto bigSt = bobStickers.addStickerFromData(bobPack, bigPng,
			QStringLiteral("image/png"), QStringLiteral("dog"), QString(), &error);
		QVERIFY2(bigSt.has_value(), qPrintable(error));

		auto aliceHost = std::make_unique<CollabHostService>(aliceNetwork.get(),
			nullptr, std::make_unique<MemoryStorage>());
		auto bobHost = std::make_unique<CollabHostService>(bobNetwork.get(),
			nullptr, std::make_unique<MemoryStorage>());
		aliceHost->setMediaStore(&aliceMedia);
		bobHost->setMediaStore(&bobMedia);
		aliceHost->setStickerPackService(&aliceStickers);
		bobHost->setStickerPackService(&bobStickers);

		QVERIFY2(aliceHost->createService(makeServiceDescriptor(
			QStringLiteral("svc-stickers"), QStringLiteral("alice")), &error),
			qPrintable(error));
		QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
		QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost,
			aliceNetwork->localPort(), QString(), &error));
		QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
		QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
		const PeerId alicePeer = aliceNetwork->localPeerId();
		QTRY_VERIFY_WITH_TIMEOUT(
			bobHost->remoteCatalog(alicePeer).has_value()
			&& bobHost->remoteCatalog(alicePeer)->service(QStringLiteral("svc-stickers")).has_value(),
			3000);
		QVERIFY(bobHost->joinService(alicePeer, QStringLiteral("svc-stickers"),
			QStringLiteral("board-1"), &error));
		QTRY_VERIFY_WITH_TIMEOUT(bobHost->isServiceJoined(QStringLiteral("svc-stickers")), 3000);

		const QString token1 = StickerPackService::markdownToken(bobPack,
			smallSt->name);
		const QString token2 = StickerPackService::markdownToken(bobPack,
			bigSt->name);
		QVERIFY2(bobHost->sendChat(QStringLiteral("svc-stickers"), token1, &error),
			qPrintable(error));
		QVERIFY2(bobHost->sendChat(QStringLiteral("svc-stickers"), token2, &error),
			qPrintable(error));

		// Получатель получает стикер как помеченное медиа и складывает его в
		// свой пак downloads (байты совпадают, mime и токены на месте).
		QTRY_VERIFY_WITH_TIMEOUT(!aliceHost->chatHistory(
			QStringLiteral("svc-stickers"), 10).isEmpty(), 3000);
		const auto aliceHistory = aliceHost->chatHistory(
			QStringLiteral("svc-stickers"), 10);
		QCOMPARE(aliceHistory.size(), 2);
		bool sawStickerKind = false;
		for (const auto& m : aliceHistory) {
			if (m.kind == QLatin1String("sticker")) {
				sawStickerKind = true;
			}
		}
		QVERIFY(sawStickerKind);

		const QString aliceDownloads = aliceStickers.ensureDownloadsPack();
		QTRY_COMPARE_WITH_TIMEOUT(
			aliceStickers.packStickers(aliceDownloads).size(), 2, 8000);
		const auto received = aliceStickers.packStickers(aliceDownloads, true);
		bool foundSmall = false;
		bool foundBig = false;
		for (const auto& s : received) {
			if (s.data == smallPng) {
				foundSmall = true;
			}
			if (s.data == bigPng) {
				foundBig = true;
			}
		}
		QVERIFY(foundSmall);
		QVERIFY(foundBig);

		// Повторная отправка того же стикера не создаёт копию в downloads.
		QVERIFY2(bobHost->sendChat(QStringLiteral("svc-stickers"), token1, &error),
			qPrintable(error));
		QTest::qWait(600);
		QCOMPARE(aliceStickers.packStickers(aliceDownloads).size(), 2);
	}
}


void TestCollabNetwork::testPresence_GnsUnreliableChannelDelivery() {
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeGnsService(aliceController, 223, QStringLiteral("Alice"));
	auto bobNetwork = makeGnsService(bobController, 224, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	CollabHostService aliceHost(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	CollabHostService bobHost(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	QString error;
	auto descriptor = makeServiceDescriptor(QStringLiteral("svc-pres"),
		QStringLiteral("alice"));
	QVERIFY2(aliceHost.createService(descriptor, &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost,
		aliceNetwork->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost.remoteCatalog(alicePeer).has_value()
		&& bobHost.remoteCatalog(alicePeer)->service(
			QStringLiteral("svc-pres")).has_value(), 3000);
	QVERIFY2(bobHost.joinService(alicePeer, QStringLiteral("svc-pres"),
		descriptor.document.id, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(bobHost.can(QStringLiteral("svc-pres"),
		QStringLiteral("board.view")), 3000);

	// Канал 7 в плане CollabNetworkService имеет defaultReliability Unreliable:
	// кадр уходит GNS Unreliable (не в очереди надёжных повторов) и разбирается
	// на хосте обработчиком именно канала kCollabPresenceChannel.
	const QByteArray peerKey = bobNetwork->localPeerId().toHex();
	CollabPresence outgoing;
	outgoing.boardCursor = QPointF(17.5, 42.25);
	outgoing.tool = QStringLiteral("cursor");
	outgoing.visible = true;
	QVERIFY2(bobHost.sendPresence(QStringLiteral("svc-pres"),
		descriptor.document.id, outgoing, &error), qPrintable(error));

	QTRY_VERIFY_WITH_TIMEOUT(!aliceHost.presence(QStringLiteral("svc-pres"),
		descriptor.document.id).isEmpty(), 5000);
	const QVector<CollabPresence> received = aliceHost.presence(
		QStringLiteral("svc-pres"), descriptor.document.id);
	QCOMPARE(received.size(), 1);
	QCOMPARE(received.first().peerId, QString::fromLatin1(normalizePeerId(peerKey)));
	QCOMPARE(received.first().boardCursor, QPointF(17.5, 42.25));
}

void TestCollabNetwork::testChatMedia_JoinReceivesJpgAndPngIntoGroup() {
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeGnsService(aliceController, 221, QStringLiteral("Alice"));
	auto bobNetwork = makeGnsService(bobController, 222, QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	QTemporaryDir dirA;
	QTemporaryDir dirB;
	QVERIFY(dirA.isValid() && dirB.isValid());
	QFile jpgFile(dirA.filePath(QStringLiteral("photo.jpg")));
	QVERIFY(jpgFile.open(QIODevice::WriteOnly));
	QImage jpgImage(96, 64, QImage::Format_RGB32);
	jpgImage.fill(QColor(220, 50, 40));
	QVERIFY(jpgImage.save(&jpgFile, "JPG"));
	jpgFile.close();
	QFile jpgRead(jpgFile.fileName());
	QVERIFY(jpgRead.open(QIODevice::ReadOnly));
	const QByteArray jpgData = jpgRead.readAll();
	jpgRead.close();

	// Шумный PNG > 512 КиБ идёт по media-request множеством чанков (~22 по
	// 32 КиБ) и превышает буфер отправки GNS (512 КиБ). Центр оставляем
	// однотонным, чтобы проверить пиксель плитки в ленте.
	const QString pngPath = dirB.filePath(QStringLiteral("diagram.png"));
	QImage pngImage(520, 480, QImage::Format_RGB32);
	for (int y = 0; y < pngImage.height(); y++) {
		for (int x = 0; x < pngImage.width(); x++) {
			pngImage.setPixel(x, y, int(((quint32(x) * 2654435761u)
				^ (quint32(y) * 2246822519u)) & 0xffffffu));
		}
	}
	for (int y = 170; y < 310; y++) {
		for (int x = 190; x < 330; x++) {
			pngImage.setPixel(x, y, QColor(30, 180, 80).rgb());
		}
	}
	QVERIFY(pngImage.save(pngPath, "PNG"));
	QFile pngFile(pngPath);
	QVERIFY(pngFile.open(QIODevice::ReadOnly));
	const QByteArray pngData = pngFile.readAll();
	pngFile.close();
	QVERIFY(pngData.size() > 512 * 1024);

	Resources resA;
	Resources resB;
	resA.Directories.set(QStringLiteral("path.databases"), QDir(dirA.path()));
	resB.Directories.set(QStringLiteral("path.databases"), QDir(dirB.path()));
	const auto aliceTypes = makeTypesScope(aliceController.globalContext());
	const auto bobTypes = makeTypesScope(bobController.globalContext());
	const auto aliceType = addDbTypeToScope(aliceTypes,
		QStringLiteral("collab_media"), {}, {}, false);
	const auto bobType = addDbTypeToScope(bobTypes,
		QStringLiteral("collab_media"), {}, {}, false);
	QVERIFY(aliceType && bobType);

	DatabasesService dbA(&resA, aliceController.globalContext());
	DatabasesService dbB(&resB, bobController.globalContext());
	CollabMediaStore aliceStore(&dbA, aliceController.globalContext());
	CollabMediaStore bobStore(&dbB, bobController.globalContext());
	CollabHostService aliceHost(aliceNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	CollabHostService bobHost(bobNetwork.get(), nullptr,
		std::make_unique<MemoryStorage>());
	aliceHost.setMediaStore(&aliceStore);
	bobHost.setMediaStore(&bobStore);

	QString error;
	auto descriptor = makeServiceDescriptor(QStringLiteral("svc-pic"),
		QStringLiteral("alice"));
	descriptor.document.documentClass = QStringLiteral("collab-chat");
	QVERIFY2(aliceHost.createService(descriptor, &error), qPrintable(error));
	QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));

	CollabChatWidget qChat(&aliceHost, QStringLiteral("svc-pic"), QString(), nullptr);
	auto* chatWidget = qChat.findChild<ChatWidget*>();
	QVERIFY(chatWidget);
	auto* qInput = chatWidget->inputWidget();
	QVERIFY(qInput->addFileAttachments({ jpgFile.fileName(), pngPath }) == 2);
	auto* qSend = qInput->findChild<QToolButton*>(QStringLiteral("ChatInputSendButton"));
	QVERIFY(qSend);
	emit qSend->clicked();
	QVERIFY(!aliceHost.chatHistory(QStringLiteral("svc-pic"), 5).isEmpty());

	QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
	QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost,
		aliceNetwork->localPort(), QString(), &error));
	QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
	QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
	const PeerId alicePeer = aliceNetwork->localPeerId();
	QTRY_VERIFY_WITH_TIMEOUT(bobHost.remoteCatalog(alicePeer).has_value()
		&& bobHost.remoteCatalog(alicePeer)->service(QStringLiteral("svc-pic")).has_value(), 3000);

	CollabChatWidget wChat(&bobHost, QStringLiteral("svc-pic"), QString(), nullptr);
	wChat.resize(700, 700);
	wChat.show();
	QVERIFY2(bobHost.joinService(alicePeer, QStringLiteral("svc-pic"),
		descriptor.document.id, &error), qPrintable(error));

	const QString jpgHash = CollabMediaStore::hashForData(jpgData);
	const QString pngHash = CollabMediaStore::hashForData(pngData);
	QTRY_VERIFY_WITH_TIMEOUT(bobStore.has(jpgHash) && bobStore.has(pngHash), 8000);
	QCOMPARE(bobStore.get(jpgHash), jpgData);
	QCOMPARE(bobStore.get(pngHash), pngData);

	auto* feedView = wChat.findChild<ChatFeedView*>();
	QVERIFY(feedView);
	QTRY_VERIFY_WITH_TIMEOUT(feedView->count() >= 1, 3000);
	QApplication::processEvents();
	QVector<Feed::AttachmentGroupWidget*> groups;
	for (auto* child : wChat.findChildren<Feed::BlockWidget*>()) {
		if (auto* g = dynamic_cast<Feed::AttachmentGroupWidget*>(child)) {
			groups.append(g);
		}
	}
	QCOMPARE(groups.size(), 1);
	QCOMPARE(groups.at(0)->itemCount(), 2);
	QApplication::processEvents();
	const QImage rendered = groups.at(0)->grab().toImage();
	const qreal dpr = rendered.devicePixelRatio();
	for (int i = 0; i < 2; i++) {
		const QPoint p = (QPointF(groups.at(0)->itemRect(i).center()) * dpr).toPoint();
		const QColor pixel = rendered.pixelColor(p);
		if (i == 0) {
			QVERIFY(qAbs(pixel.red() - 220) < 50);
		}
		else {
			QVERIFY(qAbs(pixel.green() - 180) < 50);
		}
	}

	// Живая отправка картинки < 512 КиБ при уже подключённом w: маршрут прямого
	// пуша с теми же множественными чанками, а не скачивание по запросу истории.
	QImage mediumImage(380, 380, QImage::Format_RGB32);
	for (int y = 0; y < mediumImage.height(); y++) {
		for (int x = 0; x < mediumImage.width(); x++) {
			mediumImage.setPixel(x, y, int(((quint32(x) * 2246822519u)
				^ (quint32(y) * 3266489917u)) & 0xffffffu));
		}
	}
	const QString mediumPngPath = dirB.filePath(QStringLiteral("live.png"));
	QVERIFY(mediumImage.save(mediumPngPath, "PNG"));
	QFile mediumFile(mediumPngPath);
	QVERIFY(mediumFile.open(QIODevice::ReadOnly));
	const QByteArray mediumData = mediumFile.readAll();
	mediumFile.close();
	QVERIFY(mediumData.size() > 0 && mediumData.size() < 512 * 1024);
	const QString mediumHash = CollabMediaStore::hashForData(mediumData);

	QVERIFY(qInput->addFileAttachments({ mediumPngPath }) == 1);
	emit qSend->clicked();
	QTRY_VERIFY_WITH_TIMEOUT(bobStore.has(mediumHash), 8000);
	QCOMPARE(bobStore.get(mediumHash), mediumData);

	QTRY_VERIFY_WITH_TIMEOUT(feedView->count() >= 2, 3000);
	QApplication::processEvents();
	QVector<Feed::ImageBlockWidget*> images;
	for (auto* child : wChat.findChildren<Feed::BlockWidget*>()) {
		if (auto* imageWidget = dynamic_cast<Feed::ImageBlockWidget*>(child)) {
			images.append(imageWidget);
		}
	}
	QVERIFY(!images.isEmpty());
	QCOMPARE(images.last()->imageSize(), mediumImage.size());
}

void TestCollabNetwork::testChatMedia_NetworkChunksAndHashVerification() {
	LoopbackNetwork network;
	TestController aliceController;
	TestController bobController;
	auto aliceNetwork = makeService(aliceController, network, 241,
		QStringLiteral("Alice"));
	auto bobNetwork = makeService(bobController, network, 242,
		QStringLiteral("Bob"));
	QVERIFY(aliceNetwork && bobNetwork);

	QTemporaryDir dirA;
	QTemporaryDir dirB;
	QVERIFY(dirA.isValid() && dirB.isValid());
	Resources resA;
	Resources resB;
	resA.Directories.set(QStringLiteral("path.databases"), QDir(dirA.path()));
	resB.Directories.set(QStringLiteral("path.databases"), QDir(dirB.path()));

	const QString upRel = QStringLiteral(
		"collab_media/20261225120000-up-Initialize-media.sql");
	const QString downRel = QStringLiteral(
		"collab_media/20261225120000-down.sql");
	const auto aliceTypes = makeTypesScope(aliceController.globalContext());
	const auto bobTypes = makeTypesScope(bobController.globalContext());
	const auto aliceType = addDbTypeToScope(aliceTypes,
		QStringLiteral("collab_media"), upRel, downRel, false);
	const auto bobType = addDbTypeToScope(bobTypes,
		QStringLiteral("collab_media"), upRel, downRel, false);
	QVERIFY(aliceType != nullptr && bobType != nullptr);

	{
		DatabasesService dbA(&resA, aliceController.globalContext());
		DatabasesService dbB(&resB, bobController.globalContext());
		CollabMediaStore aliceStore(&dbA, aliceController.globalContext());
		CollabMediaStore bobStore(&dbB, bobController.globalContext());

		CollabHostService aliceHost(aliceNetwork.get(), nullptr,
			std::make_unique<MemoryStorage>());
		CollabHostService bobHost(bobNetwork.get(), nullptr,
			std::make_unique<MemoryStorage>());
		aliceHost.setMediaStore(&aliceStore);
		bobHost.setMediaStore(&bobStore);

		QString error;
		QVERIFY2(aliceNetwork->setEnabled(true, &error), qPrintable(error));
		QVERIFY2(bobNetwork->setEnabled(true, &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(!bobNetwork->discoveredPeers().isEmpty(), 3000);
		QVERIFY(bobNetwork->connectTo(QHostAddress::LocalHost,
			aliceNetwork->localPort(), QString(), &error));
		QTRY_COMPARE_WITH_TIMEOUT(aliceNetwork->peers().size(), 1, 3000);
		QTRY_COMPARE_WITH_TIMEOUT(bobNetwork->peers().size(), 1, 3000);
		const PeerId bobPeer = bobNetwork->localPeerId();
		QTRY_VERIFY_WITH_TIMEOUT(
			aliceNetwork->channel(bobPeer, 2) != nullptr, 3000);

		// Байты заведомо больше трёх чанков (32 КиБ каждый), mime видео.
		QByteArray videoBytes(100000, '\0');
		for (int i = 0; i < videoBytes.size(); i++) {
			videoBytes[i] = char((i * 31 + (i >> 4)) & 0xff);
		}
		const QString hash = aliceStore.put(videoBytes,
			QStringLiteral("video/mp4"), 5000, &error);
		QVERIFY2(!hash.isEmpty(), qPrintable(error));
		QVERIFY(!bobStore.has(hash));

		QVERIFY2(aliceHost.sendMediaToPeer(bobPeer, hash, &error),
			qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(bobStore.has(hash), 5000);
		QCOMPARE(bobStore.get(hash), videoBytes);
		const auto receivedInfo = bobStore.info(hash);
		QVERIFY(receivedInfo.has_value());
		QCOMPARE(receivedInfo->mime, QStringLiteral("video/mp4"));
		const QString materialized = bobStore.materializeFile(hash);
		QVERIFY(!materialized.isEmpty());
		QVERIFY(materialized.endsWith(QStringLiteral(".mp4")));
		QFile matFile(materialized);
		QVERIFY(matFile.open(QIODevice::ReadOnly));
		QCOMPARE(matFile.readAll(), videoBytes);
		matFile.close();

		// Запрос по хешу от отсутствующего объекта: получатель просит у сети.
		const QByteArray otherBytes(45000, 'Q');
		const QString hash2 = aliceStore.put(otherBytes,
			QStringLiteral("application/octet-stream"));
		QVERIFY(!bobStore.has(hash2));
		QVERIFY2(bobHost.requestMedia(hash2, QString(), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(bobStore.has(hash2), 5000);
		QCOMPARE(bobStore.get(hash2), otherBytes);

		// Подменённые байты с чужим хешем отбрасываются и не попадают в кеш.
		const QByteArray honest = QByteArray("honest-payload");
		const QString expectedHash = CollabMediaStore::hashForData(honest);
		QJsonObject fake;
		fake.insert(QStringLiteral("v"), 1);
		fake.insert(QStringLiteral("type"), QStringLiteral("media-chunk"));
		fake.insert(QStringLiteral("hash"), expectedHash);
		fake.insert(QStringLiteral("mime"), QStringLiteral("image/png"));
		fake.insert(QStringLiteral("size"), qint64(honest.size()));
		fake.insert(QStringLiteral("index"), 0);
		fake.insert(QStringLiteral("count"), 1);
		fake.insert(QStringLiteral("data"), QString::fromLatin1(
			QByteArray("tampered-bytes!").toBase64()));
		const QByteArray fakeJson = QJsonDocument(fake).toJson(QJsonDocument::Compact);
		QVERIFY(aliceNetwork->send(bobPeer, 2, fakeJson, &error));
		QTest::qWait(200);
		QVERIFY(!bobStore.has(expectedHash));

		// Отправка сообщения с media:<hash> формирует attachments и kind.
		QVERIFY2(aliceHost.appendLocalChat(QStringLiteral("local-chat"),
			QStringLiteral("![pic](media:%1)").arg(hash), &error), qPrintable(error));
		const auto localHistory = aliceHost.localChatHistory(
			QStringLiteral("local-chat"), 5);
		QVERIFY(!localHistory.isEmpty());
		QCOMPARE(localHistory.first().kind, QStringLiteral("media"));
		QCOMPARE(localHistory.first().attachments.size(), 1);
	}
}

namespace {

struct AuthorityTestNode {
	TestController controller;
	std::unique_ptr<CollabNamesService> names;
	std::unique_ptr<CollabNetworkService> network;
	std::unique_ptr<CollabHostService> host;
};

std::unique_ptr<AuthorityTestNode> makeAuthorityNode(LoopbackNetwork& network,
	quint8 seed, const QString& name, bool e2e = false, quint32 maxPeers = 16) {
	auto node = std::make_unique<AuthorityTestNode>();
	node->network = makeService(node->controller, network, seed, name, e2e, true, maxPeers);
	node->names = std::make_unique<CollabNamesService>(std::make_unique<MemoryStorage>());
	node->host = std::make_unique<CollabHostService>(node->network.get(), nullptr,
		std::make_unique<MemoryStorage>(), node->names.get());
	return node;
}

AuthorityTimings fastAuthorityTimings() {
	AuthorityTimings t;
	t.heartbeatIntervalMs = 150;
	t.suspicionMs = 500;
	t.failureMs = 800;
	t.electionTimeoutMs = 400;
	t.maxAttempts = 3;
	t.coldDelayMs = 100;
	t.campaignStaggerMs = 30;
	t.retryCooldownMs = 5000;
	t.disconnectGraceMs = 60;
	t.transferPrepareTimeoutMs = 1500;
	return t;
}

bool setupAuthorityServiceOnHost(AuthorityTestNode& owner, const ServiceDescriptor& descriptor,
	const QStringList& rules, QString* error) {
	if (!owner.host->createService(descriptor, error)) {
		return false;
	}
	for (const QString& key : rules) {
		if (!owner.host->setAccessRule(descriptor.id,
			makeBoolRule(QStringLiteral("all"), QStringLiteral("service"), key, true), error)) {
			return false;
		}
	}
	return true;
}

bool connectGuestToLeader(AuthorityTestNode& guest, AuthorityTestNode& leader,
	const QString& serviceId, const QString& docId, QString* error) {
	if (!guest.network->isRunning() && !guest.network->setEnabled(true, error)) {
		return false;
	}
	if (!guest.network->connectTo(QHostAddress::LocalHost, leader.network->localPort(), QString(), error)) {
		return false;
	}
	const PeerId leaderPeer = leader.network->localPeerId();
	QElapsedTimer timer;
	timer.start();
	while (guest.network->peers().isEmpty() && timer.elapsed() < 5000) {
		QTest::qWait(20);
	}
	while (timer.elapsed() < 5000) {
		const auto catalog = guest.host->remoteCatalog(leaderPeer);
		if (catalog.has_value() && catalog->service(serviceId).has_value()) {
			return guest.host->joinService(leaderPeer, serviceId, docId, error);
		}
		QTest::qWait(20);
	}
	return false;
}

} // namespace

void TestCollabNetwork::testAuthority_VoterSingleVoteAndTranscripts() {
	const QString candA = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const QString candB = QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const QString voterSelf = QStringLiteral("cccccccccccccccccccccccccccccccc");
	const QStringList members = { candA, voterSelf, candB };
	const QStringList allowed = { QStringLiteral("user:hash-bob"), QStringLiteral("user:hash-cat") };

	AuthorityVoter voter;
	const auto first = voter.vote(candA, 5, QStringLiteral("n-1"), QStringLiteral("user:hash-bob"),
		voterSelf, members, allowed);
	QVERIFY(first.accepted && !first.duplicate);
	QCOMPARE(AuthorityVoter::quorumForMembers(3), 2);
	QCOMPARE(AuthorityVoter::quorumForMembers(4), 3);
	QCOMPARE(AuthorityVoter::quorumForMembers(0), 0);

	// Повтор того же claim — идемпотентный ack; другой кандидат/nonce в той же эпохе — отказ.
	const auto repeat = voter.vote(candA, 5, QStringLiteral("n-1"), QStringLiteral("user:hash-bob"),
		voterSelf, members, allowed);
	QVERIFY(repeat.accepted && repeat.duplicate);
	const auto otherCandidate = voter.vote(candB, 5, QStringLiteral("n-2"), QStringLiteral("user:hash-cat"),
		voterSelf, members, allowed);
	QVERIFY(!otherCandidate.accepted);
	QCOMPARE(otherCandidate.reason, QStringLiteral("already-voted"));
	QVERIFY(!voter.vote(candA, 4, QStringLiteral("n-0"), QStringLiteral("user:hash-bob"),
		voterSelf, members, allowed).accepted);
	QVERIFY(voter.vote(candB, 6, QStringLiteral("n-3"), QStringLiteral("user:hash-cat"),
		voterSelf, members, allowed).accepted); // новая эпоха с новым кандидатом разрешена

	AuthorityVoter freshNonMember;
	QVERIFY(!freshNonMember.vote(candA, 1, QStringLiteral("n"), QStringLiteral("user:hash-bob"),
		voterSelf, { candA, candB }, allowed).accepted);
	AuthorityVoter freshOutsider;
	const auto outsider = freshOutsider.vote(candB, 1, QStringLiteral("n"),
		QStringLiteral("user:not-successor"), voterSelf, members, allowed);
	QVERIFY(!outsider.accepted);
	QCOMPARE(outsider.reason, QStringLiteral("not-candidate"));

	// Персистентность голоса через «перезапуск» (снимок в MemoryStorage и обратно).
	auto storage = std::make_unique<MemoryStorage>();
	auto* mem = storage.get();
	AuthorityVoteRecord rec;
	rec.serviceId = QStringLiteral("svc-v");
	rec.maxSeenEpoch = voter.snapshot().maxSeenEpoch;
	rec.lastVotedEpoch = voter.snapshot().lastVotedEpoch;
	rec.votedCandidatePeerId = voter.snapshot().votedCandidatePeerId;
	rec.votedTermNonce = voter.snapshot().votedTermNonce;
	QVERIFY(storage->saveAuthorityVote(rec, nullptr));
	AuthorityVoteRecord loaded;
	QVERIFY(mem->loadAuthorityVote(QStringLiteral("svc-v"), &loaded, nullptr));
	AuthorityVoter restartedVoter;
	AuthorityVoterSnapshot restartedSnap;
	restartedSnap.maxSeenEpoch = loaded.maxSeenEpoch;
	restartedSnap.lastVotedEpoch = loaded.lastVotedEpoch;
	restartedSnap.votedCandidatePeerId = loaded.votedCandidatePeerId;
	restartedSnap.votedTermNonce = loaded.votedTermNonce;
	restartedVoter.setSnapshot(restartedSnap);
	QVERIFY(!restartedVoter.vote(candA, 6, QStringLiteral("n-other"),
		QStringLiteral("user:hash-bob"), voterSelf, members, allowed).accepted);

	// Подписи claim/ack/changed/standby-apply: доменная разделённость и защита от порчи.
	const auto keysA = Identity::fromMasterSeed(makeSeed(61));
	const auto keysB = Identity::fromMasterSeed(makeSeed(62));
	QVERIFY(keysA && keysB);
	AuthorityMessage claim;
	claim.type = QStringLiteral("authority-claim");
	claim.service = QStringLiteral("svc-1");
	claim.candidate = candA;
	claim.epoch = 9;
	claim.members = { candB, candA };
	claim.termNonce = QStringLiteral("nonce-xyz");
	const QByteArray sigA = Identity::sign(*keysA, AuthorityMessages::signatureTranscript(claim));
	QVERIFY(Identity::verify(keysA->signPublicKey, AuthorityMessages::signatureTranscript(claim), sigA));
	AuthorityMessage shuffled = claim;
	shuffled.members = { candA, candB };
	QCOMPARE(AuthorityMessages::signatureTranscript(shuffled),
		AuthorityMessages::signatureTranscript(claim));
	QVERIFY(!Identity::verify(keysB->signPublicKey, AuthorityMessages::signatureTranscript(claim), sigA));
	AuthorityMessage tampered = claim;
	tampered.epoch = 10;
	QVERIFY(!Identity::verify(keysA->signPublicKey,
		AuthorityMessages::signatureTranscript(tampered), sigA));
	tampered = claim;
	tampered.type = QStringLiteral("authority-ack");
	tampered.voter = candB;
	QVERIFY(!Identity::verify(keysA->signPublicKey,
		AuthorityMessages::signatureTranscript(tampered), sigA));

	ServiceDescriptor desc = makeServiceDescriptor(QStringLiteral("svc-a"), QStringLiteral("user:owner"));
	desc.authority.leader = candA;
	desc.authority.endpoint = QStringLiteral("127.0.0.1:55555");
	desc.authority.deputies = {
		{ QStringLiteral("user:hash-bob"), QStringLiteral("hot"), 0, true },
		{ QStringLiteral("user:hash-cat"), QStringLiteral("cold"), 1, false }
	};
	desc.authority.syncSuccessorsFromDeputies();
	const ServiceAuthority parsed = ServiceAuthority::fromJson(desc.authority.toJson());
	QCOMPARE(parsed.toJson(), desc.authority.toJson());
	QCOMPARE(parsed.leader, candA);
	QCOMPARE(parsed.deputies.size(), 2);
	QCOMPARE(parsed.deputies.at(1).mode, QStringLiteral("cold"));
}

void TestCollabNetwork::testAuthority_ThreeNodeAutoFailoverAndRejoin() {
	MetricsService metrics;
	MetricsOptions metricsOptions;
	QVERIFY(metrics.start(metricsOptions));
	LoopbackNetwork network;
	auto a = makeAuthorityNode(network, 231, QStringLiteral("LeaderA"));
	auto b = makeAuthorityNode(network, 232, QStringLiteral("StandbyB"));
	auto c = makeAuthorityNode(network, 233, QStringLiteral("ClientC"));
	QString error;

	// Включение сетей даёт localIdentityCard с userHash.
	QVERIFY(a->network->setEnabled(true, &error));
	QVERIFY(b->network->setEnabled(true, &error));
	QVERIFY(c->network->setEnabled(true, &error));

	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-1"),
		QStringLiteral("user:") + a->network->localIdentityCard().userHash);
	QVERIFY2(setupAuthorityServiceOnHost(*a, descriptor,
		{ QStringLiteral("board.view"), QStringLiteral("board.card.content.edit"),
			QStringLiteral("board.card.move") }, &error), qPrintable(error));
	const QString bSubject = QStringLiteral("user:") + b->network->localIdentityCard().userHash;
	QVERIFY2(a->host->addSuccessor(QStringLiteral("svc-1"), bSubject, 0, QStringLiteral("hot"), &error),
		qPrintable(error));

	AuthorityTimings timings = fastAuthorityTimings();
	a->host->setAuthorityTimings(timings);
	b->host->setAuthorityTimings(timings);
	c->host->setAuthorityTimings(timings);
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("always"));

	QVERIFY2(connectGuestToLeader(*b, *a, QStringLiteral("svc-1"), QStringLiteral("board-1"), &error),
		qPrintable(error));
	QVERIFY2(connectGuestToLeader(*c, *a, QStringLiteral("svc-1"), QStringLiteral("board-1"), &error),
		qPrintable(error));

	QTRY_COMPARE_WITH_TIMEOUT(a->network->peers().size(), 2, 5000);
	QTRY_VERIFY_WITH_TIMEOUT(b->host->hasStandbyCopy(QStringLiteral("svc-1")), 5000);
	// Обычный клиент C вне successors резервной копии не получает.
	QVERIFY(!c->host->hasStandbyCopy(QStringLiteral("svc-1")));

	const QString aPeerCanonical = QString::fromLatin1(normalizePeerId(a->network->localPeerId()));
	const QString bPeerCanonical = QString::fromLatin1(normalizePeerId(b->network->localPeerId()));

	QVERIFY2(a->host->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		a->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"))->length(),
		QStringLiteral("before-crash"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"))
		&& b->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"))->text().contains(QStringLiteral("before-crash")), 5000);

	// Ждём heartbeat с полным составом members из 3 узлов у обоих кандидата и клиента.
	QTRY_COMPARE_WITH_TIMEOUT(b->host->authority(QStringLiteral("svc-1"))->members().size(), 3, 5000);
	QTRY_COMPARE_WITH_TIMEOUT(c->host->authority(QStringLiteral("svc-1"))->members().size(), 3, 5000);

	CollabWhiteboardDocument cDoc(nullptr, nullptr, nullptr, nullptr,
		c->host.get(), QStringLiteral("svc-1"), QStringLiteral("board-1"));
	cDoc.setContext(c->controller.globalContext()->createScopedContext(QStringLiteral("cdoc")));
	cDoc.show();
	auto* banner = cDoc.findChild<QLabel*>(QStringLiteral("CollabAuthorityBanner"));
	QVERIFY(banner != nullptr);

	auto observedStatuses = std::make_shared<QSet<QString>>();
	QObject::connect(c->controller.globalContext().get(), &CommandContext::variableChanged,
		c->host.get(), [observedStatuses](const QString&, const QString& name, const QVariant&, const QVariant& value) {
			if (name == QLatin1String("collab.authority.svc-1")) {
				observedStatuses->insert(value.toMap().value(QStringLiteral("status")).toString());
			}
		});

	// «Убиваем» ведущего: сеть владельца выключена.
	QVERIFY2(a->network->setEnabled(false, &error), qPrintable(error));

	// Первый доступный hot-заместитель B избирается с кворумом (2 из 3).
	QTRY_VERIFY_WITH_TIMEOUT(b->host->isServiceHostedLocally(QStringLiteral("svc-1")), 8000);
	QTRY_VERIFY_WITH_TIMEOUT(b->host->authority(QStringLiteral("svc-1")).has_value()
		&& b->host->authority(QStringLiteral("svc-1"))->leader() == bPeerCanonical
		&& b->host->authority(QStringLiteral("svc-1"))->status() == AuthorityStatus::Running, 8000);
	QVERIFY(b->host->authority(QStringLiteral("svc-1"))->epoch() >= 1);

	// Клиент C (не заместитель) переподключился, получил права и снимок от B и снова writable.
	QTRY_VERIFY_WITH_TIMEOUT(c->host->isServiceWritable(QStringLiteral("svc-1")), 12000);
	QTRY_COMPARE_WITH_TIMEOUT(c->host->authority(QStringLiteral("svc-1"))->leader(), bPeerCanonical, 5000);
	QVERIFY(observedStatuses->contains(QStringLiteral("no-leader")));
	QVERIFY(observedStatuses->contains(QStringLiteral("running")));

	auto* cText = c->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"));
	QVERIFY(cText != nullptr);
	QVERIFY(cText->text().contains(QStringLiteral("before-crash")));
	QVERIFY2(c->host->insertText(QStringLiteral("svc-1"), QStringLiteral("board-1"),
		cText->length(), QStringLiteral("+after-failover"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"))
		&& b->host->textReplica(QStringLiteral("svc-1"), QStringLiteral("board-1"))->text().contains(QStringLiteral("+after-failover")), 5000);

	// Переменная глобального контекста опубликована и не попадает в options.yaml.
	const QVariantMap published = c->controller.globalContext()
		->variable(QStringLiteral("collab.authority.svc-1")).toMap();
	QCOMPARE(published.value(QStringLiteral("leader")).toString(), bPeerCanonical);
	QCOMPARE(published.value(QStringLiteral("status")).toString(), QStringLiteral("running"));
	SystemOptionsRegistry registry;
	registerCollabSystemOptions(registry);
	QVERIFY(!registry.option(QStringLiteral("collab.authority.svc-1")).has_value());

	// Баннер на Running на удалённом сервисе небольшой, без блокировки; при NoLeader показывался текст.
	QVERIFY(banner->text().isEmpty() || banner->text().contains(QStringLiteral("Ведущий")));
	// Метрика длительности failover публикуется и не обнуляется фоновым refreshMetricGauges.
	auto findDurationGauge = [&]() -> double {
		for (const auto& p : metrics.snapshot().points) {
			if (p.name == QLatin1String("redcomplex.collab.failover.duration_ms") && p.isGauge) {
				return p.doubleValue;
			}
		}
		return -1.0;
	};
	QTRY_VERIFY_WITH_TIMEOUT(findDurationGauge() > 0.0, 8000);
	const double firstDuration = findDurationGauge();
	QTest::qWait(1300);
	QVERIFY(findDurationGauge() >= firstDuration);
	QVERIFY(findDurationGauge() > 0.0);
	bool hasDurationSum = false;
	for (const auto& p : metrics.snapshot().points) {
		if (p.name == QLatin1String("redcomplex.collab.failover.duration_sum")) hasDurationSum = true;
	}
	QVERIFY(hasDurationSum);
	metrics.stop();
	Q_UNUSED(aPeerCanonical);
}

void TestCollabNetwork::testAuthority_NoQuorumAndForgedMessages() {
	LoopbackNetwork network;
	auto a = makeAuthorityNode(network, 241, QStringLiteral("NqLeader"));
	auto b = makeAuthorityNode(network, 242, QStringLiteral("NqSuccessor"));
	auto d1 = makeAuthorityNode(network, 243, QStringLiteral("NqD1"));
	auto d2 = makeAuthorityNode(network, 244, QStringLiteral("NqD2"));
	QString error;

	QVERIFY(a->network->setEnabled(true, &error));
	QVERIFY(b->network->setEnabled(true, &error));
	QVERIFY(d1->network->setEnabled(true, &error));
	QVERIFY(d2->network->setEnabled(true, &error));

	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-nq"),
		QStringLiteral("user:") + a->network->localIdentityCard().userHash);
	QVERIFY2(setupAuthorityServiceOnHost(*a, descriptor, { QStringLiteral("board.view") }, &error),
		qPrintable(error));
	const QString bSubject = QStringLiteral("user:") + b->network->localIdentityCard().userHash;
	QVERIFY(a->host->addSuccessor(QStringLiteral("svc-nq"), bSubject, 0, QStringLiteral("hot"), &error));

	AuthorityTimings timings = fastAuthorityTimings();
	timings.electionTimeoutMs = 180;
	timings.maxAttempts = 2;
	timings.retryCooldownMs = 60000; // после no-quorum тест проверяет стабильное состояние
	a->host->setAuthorityTimings(timings);
	b->host->setAuthorityTimings(timings);
	d1->host->setAuthorityTimings(timings);
	d2->host->setAuthorityTimings(timings);
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("always"));

	QVERIFY(connectGuestToLeader(*b, *a, QStringLiteral("svc-nq"), QStringLiteral("board-1"), &error));
	QVERIFY(connectGuestToLeader(*d1, *a, QStringLiteral("svc-nq"), QStringLiteral("board-1"), &error));
	QVERIFY(connectGuestToLeader(*d2, *a, QStringLiteral("svc-nq"), QStringLiteral("board-1"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->hasStandbyCopy(QStringLiteral("svc-nq")), 5000);
	QTRY_COMPARE_WITH_TIMEOUT(b->host->authority(QStringLiteral("svc-nq"))->members().size(), 4, 5000);

	// Из 4 голосующих недоступны A (лидер) и D2 -> живых 2 из 4, кворум 3 недостижим.
	QVERIFY(a->network->setEnabled(false, &error));
	QVERIFY(d2->network->setEnabled(false, &error));

	QTRY_VERIFY_WITH_TIMEOUT(b->host->authority(QStringLiteral("svc-nq")).has_value()
		&& b->host->authority(QStringLiteral("svc-nq"))->status() == AuthorityStatus::NoLeader
		&& b->host->authority(QStringLiteral("svc-nq"))->reason() == QStringLiteral("no-quorum"), 8000);
	QVERIFY(!b->host->isServiceHostedLocally(QStringLiteral("svc-nq")));
	QVERIFY(!b->host->isServiceWritable(QStringLiteral("svc-nq")));
	QCOMPARE(b->controller.globalContext()->variable(QStringLiteral("collab.authority.svc-nq"))
		.toMap().value(QStringLiteral("status")).toString(), QStringLiteral("no-leader"));

	// Подделка authority-changed с чужим leader и левой подписью не принимается.
	const auto d1Keys = Identity::fromMasterSeed(makeSeed(243));
	QVERIFY(d1Keys.has_value());
	AuthorityMessage forged;
	forged.type = QStringLiteral("authority-changed");
	forged.service = QStringLiteral("svc-nq");
	forged.leader = QStringLiteral("0123456789abcdef0123456789abcdef");
	forged.owner = QStringLiteral("user:evil");
	forged.epoch = 9999;
	forged.reason = QStringLiteral("forged");
	const QByteArray sig = Identity::sign(*d1Keys, AuthorityMessages::signatureTranscript(forged));
	forged.signature = QString::fromLatin1(sig.toHex());
	if (auto* ch = b->network->channel(d1->network->localPeerId(), 0)) {
		// Отправим через открытую сессию от d1 напрямую к b ниже.
		Q_UNUSED(ch);
	}
	// Отправляем напрямую сокетом d1 на b через сырую канальную доставку:
	if (auto* d1Out = d1->network->channel(b->network->localPeerId(), 0)) {
		d1Out->send(AuthorityMessages::encode(forged));
	}
	QTest::qWait(250);
	QVERIFY(b->host->authority(QStringLiteral("svc-nq"))->epoch() < 9999);
}

void TestCollabNetwork::testAuthority_HotColdStandbyConsentModes() {
	LoopbackNetwork network;
	auto a = makeAuthorityNode(network, 251, QStringLiteral("CLeader"));
	auto b = makeAuthorityNode(network, 252, QStringLiteral("CStandby"));
	auto c = makeAuthorityNode(network, 253, QStringLiteral("CGuest"));
	QString error;

	QVERIFY(a->network->setEnabled(true, &error));
	QVERIFY(b->network->setEnabled(true, &error));
	QVERIFY(c->network->setEnabled(true, &error));
	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-c"),
		QStringLiteral("user:") + a->network->localIdentityCard().userHash);
	QVERIFY2(setupAuthorityServiceOnHost(*a, descriptor,
		{ QStringLiteral("board.view"), QStringLiteral("board.card.content.read"), QStringLiteral("board.card.content.edit") }, &error), qPrintable(error));

	const QString bSubject = QStringLiteral("user:") + b->network->localIdentityCard().userHash;
	QVERIFY(connectGuestToLeader(*b, *a, QStringLiteral("svc-c"), QStringLiteral("board-1"), &error));
	QVERIFY(connectGuestToLeader(*c, *a, QStringLiteral("svc-c"), QStringLiteral("board-1"), &error));
	QTRY_COMPARE_WITH_TIMEOUT(a->network->peers().size(), 2, 5000);

	// never: отказ от предложения, копии нет.
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("never"));
	QVERIFY(a->host->addSuccessor(QStringLiteral("svc-c"), bSubject, 0, QStringLiteral("hot"), &error));
	QTest::qWait(300);
	QVERIFY(!b->host->hasStandbyCopy(QStringLiteral("svc-c")));
	QVERIFY(b->host->pendingStandbyOffer(QStringLiteral("svc-c")).isEmpty());
	// C — обычный гость вне successors: предложений заместителя нет вообще.
	QVERIFY(!c->host->hasStandbyCopy(QStringLiteral("svc-c")));
	QVERIFY(c->host->pendingStandbyOffer(QStringLiteral("svc-c")).isEmpty());

	// ask: предложение приходит, копия НЕ применяется без ответа; «Сейчас» применяет,
	// но не меняет глобальный дефолт ask.
	QSignalSpy offerSpy(b->host.get(), &CollabHostService::standbyOffered);
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("ask"));
	QVERIFY(a->host->removeSuccessor(QStringLiteral("svc-c"), bSubject, &error));
	QVERIFY(a->host->addSuccessor(QStringLiteral("svc-c"), bSubject, 0, QStringLiteral("hot"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(offerSpy.count() >= 1, 3000);
	QTest::qWait(200);
	QVERIFY(!b->host->hasStandbyCopy(QStringLiteral("svc-c")));
	QVERIFY(!b->host->pendingStandbyOffer(QStringLiteral("svc-c")).isEmpty());
	QVERIFY2(b->host->respondToStandbyOffer(QStringLiteral("svc-c"), true, false, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->hasStandbyCopy(QStringLiteral("svc-c")), 5000);
	QCOMPARE(b->controller.globalContext()->variable(QStringLiteral("collab.autoStandby")).toString(),
		QStringLiteral("ask"));

	// «Всегда» на ask-предложении записывает collab.autoStandby=always и принимает копию.
	QVERIFY(a->host->removeSuccessor(QStringLiteral("svc-c"), bSubject, &error));
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("ask"));
	QVERIFY(a->host->addSuccessor(QStringLiteral("svc-c"), bSubject, 0, QStringLiteral("hot"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(!b->host->pendingStandbyOffer(QStringLiteral("svc-c")).isEmpty(), 3000);
	QVERIFY2(b->host->respondToStandbyOffer(QStringLiteral("svc-c"), true, true, &error), qPrintable(error));
	QCOMPARE(b->controller.globalContext()->variable(QStringLiteral("collab.autoStandby")).toString(),
		QStringLiteral("always"));

	// Теперь при always переводим заместителя в режим cold: предложение принимается автоматически.
	QVERIFY(a->host->removeSuccessor(QStringLiteral("svc-c"), bSubject, &error));
	QVERIFY(a->host->addSuccessor(QStringLiteral("svc-c"), bSubject, 0, QStringLiteral("cold"), &error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->hasStandbyCopy(QStringLiteral("svc-c")), 5000);

	// Cold-заместитель: вставляем карточку в доску, ждём реплику у B, обновляем конфиг через standby-apply
	// (чекпоинт снимка в storage), затем проверяем снятие hot-копии при режиме never.
	QJsonObject item{
		{ QStringLiteral("id"), QStringLiteral("cold-card") },
		{ QStringLiteral("kind"), QStringLiteral("text") },
		{ QStringLiteral("text"), QStringLiteral("COLD_CARD_TEXT") },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 0 }, { QStringLiteral("y"), 0 },
			{ QStringLiteral("width"), 100 }, { QStringLiteral("height"), 60 } } }
	};
	QVERIFY2(a->host->setBoardState(QStringLiteral("svc-c"), QStringLiteral("board-1"),
		QJsonObject{ { QStringLiteral("items"), QJsonArray{ item } },
			{ QStringLiteral("connections"), QJsonArray() } }, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(b->host->boardState(QStringLiteral("svc-c"),
		QStringLiteral("board-1")), QStringLiteral("cold-card")).value(QStringLiteral("text")).toString()
		== QStringLiteral("COLD_CARD_TEXT"), 5000);
	QVERIFY2(a->host->setAccessRule(QStringLiteral("svc-c"),
		makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.card.title.read"), true), &error), qPrintable(error));
	QTest::qWait(300);

	// Cold promote из сохранённого снимка восстанавливает карточки (force — владелец ещё доступен в этом тесте).
	QVERIFY2(b->host->promoteStandby(QStringLiteral("svc-c"), &error, true), qPrintable(error));
	QVERIFY(testBoardItemById(b->host->boardState(QStringLiteral("svc-c"), QStringLiteral("board-1")),
		QStringLiteral("cold-card")).value(QStringLiteral("text")).toString() == QStringLiteral("COLD_CARD_TEXT"));
}

void TestCollabNetwork::testAuthority_TransferAndHandbackTwoPhase() {
	LoopbackNetwork network;
	auto a = makeAuthorityNode(network, 111, QStringLiteral("TOwner"));
	auto b = makeAuthorityNode(network, 112, QStringLiteral("THot"));
	QString error;

	QVERIFY(a->network->setEnabled(true, &error));
	QVERIFY(b->network->setEnabled(true, &error));
	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-t"),
		QStringLiteral("user:") + a->network->localIdentityCard().userHash);
	QVERIFY2(setupAuthorityServiceOnHost(*a, descriptor,
		{ QStringLiteral("board.view"), QStringLiteral("board.card.content.read"), QStringLiteral("board.card.content.edit") }, &error), qPrintable(error));
	const QString bSubject = QStringLiteral("user:") + b->network->localIdentityCard().userHash;
	QVERIFY2(a->host->addSuccessor(QStringLiteral("svc-t"), bSubject, 0, QStringLiteral("hot"), &error),
		qPrintable(error));
	AuthorityTimings timings = fastAuthorityTimings();
	a->host->setAuthorityTimings(timings);
	b->host->setAuthorityTimings(timings);
	b->controller.globalContext()->setVariable(QStringLiteral("collab.autoStandby"), QStringLiteral("always"));

	QVERIFY2(connectGuestToLeader(*b, *a, QStringLiteral("svc-t"), QStringLiteral("board-1"), &error),
		qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->hasStandbyCopy(QStringLiteral("svc-t")), 5000);
	QVERIFY2(a->host->insertText(QStringLiteral("svc-t"), QStringLiteral("board-1"),
		0, QStringLiteral("before-transfer"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->textReplica(QStringLiteral("svc-t"), QStringLiteral("board-1"))
		&& b->host->textReplica(QStringLiteral("svc-t"), QStringLiteral("board-1"))->text().contains(QStringLiteral("before-transfer")), 5000);

	const QString aCanonical = QString::fromLatin1(normalizePeerId(a->network->localPeerId()));
	const QString bCanonical = QString::fromLatin1(normalizePeerId(b->network->localPeerId()));
	const quint64 initialEpoch = b->host->authority(QStringLiteral("svc-t"))->epoch();

	// Transfer двухфазный: prepare -> ready -> commit, эпоха +1, старый ведущий стал репликой.
	QSignalSpy handbackSpy(b->host.get(), &CollabHostService::handbackRequested);
	QVERIFY2(a->host->transferAuthority(QStringLiteral("svc-t"), bSubject, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(b->host->isServiceHostedLocally(QStringLiteral("svc-t")), 5000);
	QTRY_VERIFY_WITH_TIMEOUT(b->host->authority(QStringLiteral("svc-t")).has_value()
		&& b->host->authority(QStringLiteral("svc-t"))->leader() == bCanonical
		&& b->host->authority(QStringLiteral("svc-t"))->status() == AuthorityStatus::Running, 5000);
	QVERIFY(b->host->authority(QStringLiteral("svc-t"))->epoch() == initialEpoch + 1);
	QTRY_VERIFY_WITH_TIMEOUT(!a->host->isServiceHostedLocally(QStringLiteral("svc-t")), 3000);
	QVERIFY(b->host->textReplica(QStringLiteral("svc-t"), QStringLiteral("board-1"))->text()
		.contains(QStringLiteral("before-transfer")));

	// Никакого автоматического handback при том, что владелец по-прежнему доступен.
	QTest::qWait(350);
	QVERIFY(b->host->isServiceHostedLocally(QStringLiteral("svc-t")));

	// Handback при policy=confirm: отказ ничего не меняет, принятие переводит на владельца.
	QVERIFY2(a->host->requestHandback(QStringLiteral("svc-t"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(handbackSpy.count() >= 1
		&& !b->host->pendingHandbackInfo(QStringLiteral("svc-t")).isEmpty(), 3000);
	const quint64 beforeHandbackEpoch = b->host->authority(QStringLiteral("svc-t"))->epoch();
	QVERIFY2(b->host->respondToHandback(QStringLiteral("svc-t"), false, &error), qPrintable(error));
	QTest::qWait(250);
	QVERIFY(b->host->isServiceHostedLocally(QStringLiteral("svc-t")));
	QCOMPARE(b->host->authority(QStringLiteral("svc-t"))->epoch(), beforeHandbackEpoch);

	QVERIFY2(a->host->requestHandback(QStringLiteral("svc-t"), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!b->host->pendingHandbackInfo(QStringLiteral("svc-t")).isEmpty(), 3000);
	QVERIFY2(b->host->respondToHandback(QStringLiteral("svc-t"), true, &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(a->host->isServiceHostedLocally(QStringLiteral("svc-t")), 5000);
	QTRY_VERIFY_WITH_TIMEOUT(a->host->authority(QStringLiteral("svc-t")).has_value()
		&& a->host->authority(QStringLiteral("svc-t"))->leader() == aCanonical, 5000);
	QCOMPARE(a->host->authority(QStringLiteral("svc-t"))->reason(), QStringLiteral("handback"));
	QVERIFY(!b->host->isServiceHostedLocally(QStringLiteral("svc-t")));

	// Проверка команды collab-authority: mode=cold, некорректный режим, help.
	{
		LoopbackNetwork cmdNet;
		TestController cmdCtrl;
		NetworkCommandRegistry commandRegistry;
		NetworkCommandController commandController(&commandRegistry);
		auto cmdNetwork = makeService(commandController, cmdNet, 113, QStringLiteral("CmdHost"), false, false);
		QVERIFY(cmdNetwork);
		auto cmdHost = std::make_unique<CollabHostService>(cmdNetwork.get(), nullptr,
			std::make_unique<MemoryStorage>());
		QString cmdError;
		QVERIFY2(cmdHost->createService(makeServiceDescriptor(QStringLiteral("svc-cmd"),
			QStringLiteral("user:owner")), &cmdError), qPrintable(cmdError));
		CollabHostService* rawHost = cmdHost.get();
		commandRegistry.put(std::move(cmdHost));

		CollabAuthorityCommand command;
		QVERIFY(command.help().contains(QStringLiteral("mode=hot|cold")));
		QVERIFY(command.help().contains(QStringLiteral("transfer")));
		auto ctx = std::make_shared<CommandContext>(&commandController,
			commandController.globalContext(), QStringLiteral("auth-cmd"));
		ctx->setVariable(QStringLiteral("service"), QStringLiteral("svc-cmd"));
		ctx->setVariable(QStringLiteral("action"), QStringLiteral("standby"));
		ctx->setVariable(QStringLiteral("subject"), QStringLiteral("user:hash1"));
		ctx->setVariable(QStringLiteral("mode"), QStringLiteral("cold"));
		QVERIFY(command.execute(ctx));
		ctx->setVariable(QStringLiteral("mode"), QStringLiteral("bad-mode"));
		QVERIFY(!command.execute(ctx));
		ctx->setVariable(QStringLiteral("action"), QStringLiteral("promote"));
		ctx->setVariable(QStringLiteral("force"), QStringLiteral("true"));
		QVERIFY(!command.execute(ctx)); // у обычного хоста без резервной копии нет копии для promote
		Q_UNUSED(rawHost);
	}
}

void TestCollabNetwork::testFanout_RouterTopologyConsentAndDedupe() {
	FanoutRouter router;
	router.setParameters(4, 16);

	QStringList ten;
	for (int i = 0; i < 10; i++) {
		ten.append(QStringLiteral("peer-%1").arg(i));
	}
	QVector<FanoutParticipant> small;
	for (const QString& id : ten) {
		FanoutParticipant p;
		p.peerId = id;
		p.hasView = true;
		small.append(p);
	}
	router.recompute(QStringLiteral("leader"), 1, small, true);
	QVERIFY(!router.isTreeActive());
	QVERIFY(router.relayIds().isEmpty());
	QCOMPARE(router.directChildren().size(), 10);
	QCOMPARE(router.downlinkPeerIds().size(), 10);

	QVector<FanoutParticipant> big;
	for (int i = 0; i < 20; i++) {
		FanoutParticipant p;
		p.peerId = QStringLiteral("v%1").arg(i, 2, 10, QLatin1Char('0'));
		p.hasView = true;
		p.relayConsent = (i < 6);
		p.relayCapable = (i < 6);
		p.endpoint = p.relayCapable ? QStringLiteral("127.0.0.1:5000") : QString();
		p.rttMs = (i == 6) ? 1 : 10 + i;
		big.append(p);
	}
	// У v06 самый низкий RTT, но нет согласия — он не может стать релеем.
	router.recompute(QStringLiteral("leader"), 1, big, true);
	QVERIFY(router.isTreeActive());
	const QStringList relays = router.relayIds();
	QVERIFY(relays.size() >= 1 && relays.size() <= 4);
	for (const QString& relay : relays) {
		QVERIFY(relay != QStringLiteral("v06"));
		QVERIFY(router.childrenOf(relay).size() <= 4);
		QCOMPARE(router.parentOf(relay), QStringLiteral("leader"));
	}
	QCOMPARE(router.allViewers().size(), 20);
	for (const QString& v : router.allViewers()) {
		QVERIFY(router.isViewer(v));
		QVERIFY(!router.parentOf(v).isEmpty());
	}
	QVERIFY(!router.isViewer(QStringLiteral("v99")));

	// Отзыв права просмотра исключает из дерева.
	auto noView = big;
	noView[0].hasView = false;
	router.recompute(QStringLiteral("leader"), 1, noView, true);
	QVERIFY(!router.isViewer(noView.at(0).peerId));
	QCOMPARE(router.allViewers().size(), 19);

	// Отказ первого релея переназначает детей без смены лидера и эпохи.
	const QString firstRelay = router.relayIds().first();
	const quint64 revBefore = router.topologyRevision();
	router.noteRelayUnavailable(firstRelay);
	QVERIFY(router.topologyRevision() > revBefore);
	QVERIFY(!router.relayIds().contains(firstRelay));
	QCOMPARE(router.leaderPeerId(), QStringLiteral("leader"));
	QCOMPARE(router.epoch(), 1);
	for (const QString& v : router.allViewers()) {
		QVERIFY(!router.parentOf(v).isEmpty());
	}

	// Падение ниже порога переводит в звезду.
	auto few = big;
	few.resize(5);
	router.recompute(QStringLiteral("leader"), 1, few, true);
	QVERIFY(!router.isTreeActive());
	QCOMPARE(router.directChildren().size(), 5);

	// Локальное назначение и проверка attach.
	FanoutRouter local;
	QVERIFY(local.applyLocalAssign(10, 3, QStringLiteral("relayA"), true,
		{ QStringLiteral("c1"), QStringLiteral("c2") }));
	QVERIFY(local.localIsRelay());
	QVERIFY(!local.applyLocalAssign(9, 3, QStringLiteral("relayB"), false, {}));
	QCOMPARE(local.localTopologyRevision(), 10);
	QVERIFY(!local.acceptAttach(QStringLiteral("c3"), 10, 3));
	QVERIFY(!local.acceptAttach(QStringLiteral("c1"), 9, 3));
	QVERIFY(!local.acceptAttach(QStringLiteral("c1"), 10, 4));
	QVERIFY(local.acceptAttach(QStringLiteral("c1"), 10, 3));
	QVERIFY(local.acceptAttach(QStringLiteral("c1"), 10, 3));
	QCOMPARE(local.localAttachedChildren(), QStringList{ QStringLiteral("c1") });
	// Новое назначение с меньшим списком детей отсекает отсоединённых.
	QVERIFY(local.applyLocalAssign(11, 3, QStringLiteral("leader"), false, {}));
	QVERIFY(!local.localIsRelay());
	QVERIFY(local.localAttachedChildren().isEmpty());

	// Дедупликация (origin, channel, seq) и ограничение памяти.
	FanoutRouter dedupe;
	const QByteArray origin1 = QByteArrayLiteral("0123456789abcdef0123456789abcdef");
	QVERIFY(dedupe.acceptFrame(origin1, 7, 1, 1000));
	QVERIFY(!dedupe.acceptFrame(origin1, 7, 1, 1001));
	QVERIFY(dedupe.acceptFrame(origin1, 7, 1, 1003, true));
	QVERIFY(dedupe.acceptFrame(origin1, 8, 1, 1002));
	for (quint64 seq = 1; seq <= 100000; seq++) {
		QVERIFY(dedupe.acceptFrame(origin1, 7, seq + 100, 2000));
	}
	QVERIFY(dedupe.dedupeSize() <= FanoutRouter::kDedupeCapacity);
	QVERIFY(dedupe.dedupeSize() >= 4000);
}

void TestCollabNetwork::testFanout_ExtraAadAndFrameCodec() {
	const QByteArray key = CollabE2E::generateRoomKey();
	const QByteArray originA = QByteArrayLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const QByteArray originB = QByteArrayLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const QByteArray payload = QByteArrayLiteral("presence-cursor-body");

	const QByteArray legacy = CollabE2E::sealGroup(key, 5, 7, 42, payload);
	quint64 epoch = 0, seq = 0;
	quint16 channel = 0;
	const auto openedLegacy = CollabE2E::openGroup(key, legacy, &epoch, &channel, &seq);
	QVERIFY(openedLegacy.has_value() && *openedLegacy == payload);
	QCOMPARE(epoch, 5ULL);
	QCOMPARE(channel, quint16(7));
	QCOMPARE(seq, 42ULL);

	const QByteArray sealedAad = CollabE2E::sealGroup(key, 5, 7, 43, payload, originA);
	const auto good = CollabE2E::openGroup(key, sealedAad, &epoch, &channel, &seq, originA);
	QVERIFY(good.has_value() && *good == payload);
	QCOMPARE(seq, 43ULL);
	QVERIFY(!CollabE2E::openGroup(key, sealedAad, nullptr, nullptr, nullptr, originB).has_value());
	QVERIFY(!CollabE2E::openGroup(key, sealedAad).has_value());
	QVERIFY(!CollabE2E::openGroup(key, legacy, nullptr, nullptr, nullptr, originA).has_value());
	QByteArray tampered = sealedAad;
	tampered[tampered.size() - 1] = tampered.at(tampered.size() - 1) ^ 0x01;
	QVERIFY(!CollabE2E::openGroup(key, tampered, nullptr, nullptr, nullptr, originA).has_value());

	FanoutMessage msg;
	msg.type = QStringLiteral("fanout-assign");
	msg.service = QStringLiteral("svc-1");
	msg.epoch = 4;
	msg.topologyRevision = 77;
	msg.leaderPeerId = QString::fromLatin1(originA);
	msg.parentPeerId = QString::fromLatin1(originB);
	msg.parentEndpoint = QStringLiteral("192.168.1.5:48630");
	msg.isRelay = true;
	msg.children = { QStringLiteral("c1"), QStringLiteral("c2") };
	const auto decodedMsg = decodeFanoutMessage(encodeFanoutMessage(msg));
	QVERIFY(decodedMsg.has_value());
	QCOMPARE(decodedMsg->type, msg.type);
	QCOMPARE(decodedMsg->epoch, quint64(4));
	QCOMPARE(decodedMsg->topologyRevision, quint64(77));
	QCOMPARE(decodedMsg->children, msg.children);
	QCOMPARE(decodedMsg->parentEndpoint, msg.parentEndpoint);
	QVERIFY(decodedMsg->isRelay);
	QVERIFY(!decodeFanoutMessage(QByteArrayLiteral("{\"v\":2,\"type\":\"fanout-assign\",\"service\":\"s\"}")).has_value());

	FanoutMessage cap;
	cap.type = QStringLiteral("fanout-capability");
	cap.service = QStringLiteral("svc-1");
	cap.relayAllowed = true;
	cap.listenPort = 49152;
	const auto decodedCap = decodeFanoutMessage(encodeFanoutMessage(cap));
	QVERIFY(decodedCap.has_value() && decodedCap->relayAllowed);
	QCOMPARE(decodedCap->listenPort, quint16(49152));

	const QByteArray inner = QByteArrayLiteral("CGRP-fake-inner-bytes");
	const QByteArray frameBytes = FanoutFrameCodec::encode(QStringLiteral("svc-1"),
		originA, 12345, true, 1, inner);
	QVERIFY(!frameBytes.isEmpty());
	QVERIFY(FanoutFrameCodec::isFanoutFrame(frameBytes));
	const auto frame = FanoutFrameCodec::decode(frameBytes);
	QVERIFY(frame.has_value());
	QVERIFY(frame->down);
	QCOMPARE(frame->hops, quint8(1));
	QCOMPARE(frame->service, QStringLiteral("svc-1"));
	QCOMPARE(frame->origin, originA);
	QCOMPARE(frame->seq, quint64(12345));
	QCOMPARE(frame->groupFrame, inner);

	QByteArray badOrigin = frameBytes;
	badOrigin[15] = 'z';
	QVERIFY(!FanoutFrameCodec::decode(badOrigin).has_value());
	QByteArray badHops = frameBytes;
	badHops[5] = 3;
	QVERIFY(!FanoutFrameCodec::decode(badHops).has_value());
	QByteArray tooBig = frameBytes;
	tooBig.append(QByteArray(17 * 1024, 'x'));
	QVERIFY(!FanoutFrameCodec::decode(tooBig).has_value());
}

void TestCollabNetwork::testFanout_RelayTreeNetworkDeliveryRebindAndSecurity() {
	LoopbackNetwork network;
	std::vector<std::unique_ptr<AuthorityTestNode>> all;
	auto a = makeAuthorityNode(network, static_cast<quint8>(301), QStringLiteral("FanoutLeader"), true);
	all.push_back(std::move(a));
	QString error;

	// 12 обычных зрителей + 1 будущий отзыв прав: всего 13 клиентов.
	constexpr int kClients = 13;
	std::vector<AuthorityTestNode*> clients;
	for (int i = 0; i < kClients; i++) {
		auto node = makeAuthorityNode(network, static_cast<quint8>(302 + i),
			QStringLiteral("FanoutClient%1").arg(i), true);
		// Ровно 4 узла дали согласие на роль ретранслятора (collab.fanoutRelayAllowed=true).
		node->controller.globalContext()->setVariable(QStringLiteral("collab.fanoutRelayAllowed"),
			i < 4);
		QVERIFY(node->network->setEnabled(true, &error));
		clients.push_back(node.get());
		all.push_back(std::move(node));
	}
	auto& leader = *all.at(0);
	QVERIFY(leader.network->setEnabled(true, &error));
	QCOMPARE(clients.at(4)->controller.globalContext()
		->variable(QStringLiteral("collab.fanoutRelayAllowed")).toBool(), false);

	const QString serviceId = QStringLiteral("svc-f");
	ServiceDescriptor descriptor = makeServiceDescriptor(serviceId,
		QStringLiteral("user:") + leader.network->localIdentityCard().userHash);
	QVERIFY2(setupAuthorityServiceOnHost(leader, descriptor, { QStringLiteral("board.view") }, &error),
		qPrintable(error));
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.presence.aoi"), false);

	for (int i = 0; i < kClients; i++) {
		QVERIFY2(connectGuestToLeader(*clients.at(i), leader, serviceId,
			QStringLiteral("board-1"), &error), qPrintable(error));
	}
	QTRY_COMPARE_WITH_TIMEOUT(leader.network->peers().size(), kClients, 8000);
	QTRY_VERIFY_WITH_TIMEOUT(leader.network->groupEpoch() > 0, 5000);
	QTRY_VERIFY_WITH_TIMEOUT(leader.network->hasGroupRoomKey(), 5000);

	// Ждём синхронизации roomKey/epoch группы у всех клиентов до прямых сессий с релеями.
QTRY_VERIFY_WITH_TIMEOUT([&]() {
		for (auto* c : clients) {
			if (!c->network->hasGroupRoomKey()
				|| c->network->groupEpoch() != leader.network->groupEpoch()) {
				return false;
			}
		}
		return true;
	}(), 10000);

	// Отзываем board.view у последнего клиента конкретным правилом.
	auto* deniedNode = clients.at(12);
	const QString deniedSubject = QStringLiteral("user:")
		+ deniedNode->network->localIdentityCard().userHash;
	QVERIFY2(leader.host->setAccessRule(serviceId,
		makeBoolRule(deniedSubject, QStringLiteral("service"), QStringLiteral("board.view"), false),
		&error), qPrintable(error));
	QVERIFY(!leader.host->effectiveRightsForSubject(serviceId, deniedSubject)
		->allowed(QStringLiteral("board.view")));

	const auto makeCursor = [](qreal x, qreal y) {
		CollabPresence p;
		p.boardCursor = QPointF(x, y);
		p.visible = true;
		return p;
	};
	auto* src = clients.at(5);
	auto* dst = clients.at(9);
	const QByteArray srcCanonical = normalizePeerId(src->network->localPeerId());
	const QByteArray leaderCanonical = normalizePeerId(leader.network->localPeerId());

	// Базовый режим star: считаем исходящие presence-копии корня.
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.fanout"),
		QStringLiteral("star"));
	QTest::qWait(700);
	const quint64 starBefore = leader.host->rootPresenceCopiesSent(serviceId);
	for (int i = 0; i < 20; i++) {
		QVERIFY(src->host->sendPresence(serviceId, QStringLiteral("board-1"),
			makeCursor(100.0 + i, 200.0), &error));
		QTest::qWait(3);
	}
	QTest::qWait(300);
	const quint64 starCopies = leader.host->rootPresenceCopiesSent(serviceId) - starBefore;
	QVERIFY(starCopies >= quint64(20 * 8));
	QTRY_VERIFY_WITH_TIMEOUT(findPresence(dst->host->presence(serviceId,
		QStringLiteral("board-1")), srcCanonical).has_value(), 5000);

	// Включаем relay-tree на ведущем: width=3, порог=4.
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.fanoutWidth"), 3);
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.fanoutThreshold"), 4);
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.fanout"),
		QStringLiteral("relay-tree"));

	QTRY_VERIFY_WITH_TIMEOUT(leader.host->isFanoutTreeActive(serviceId), 10000);
	QTRY_VERIFY_WITH_TIMEOUT(leader.host->fanoutActiveRelayCount(serviceId) >= 2
		&& leader.host->fanoutActiveRelayCount(serviceId) <= 3, 10000);

	const QString leaderHex = QString::fromLatin1(leaderCanonical);
	QTRY_VERIFY_WITH_TIMEOUT([&]() {
		int localActiveCount = 0;
		for (int i = 0; i < 12; i++) {
			if (clients.at(i)->host->isFanoutTreeActive(serviceId)) {
				localActiveCount++;
			}
		}
		return localActiveCount >= 9;
	}(), 10000);

	// Узлы без согласия (клиенты 4..11) не становятся ретрансляторами: роли релеев
	// проверяются по parentPeerId их детей и по согласию самих узлов.
	QTRY_VERIFY_WITH_TIMEOUT([&]() {
		QSet<QString> parentHexes;
		for (int i = 0; i < 12; i++) {
			const QString p = clients.at(i)->host->fanoutLocalParent(serviceId);
			if (!p.isEmpty() && p != leaderHex) {
				parentHexes.insert(p);
			}
		}
		return !parentHexes.isEmpty();
	}(), 10000);

	// Ретрансляторы — только из четырёх согласившихся узлов.
	QSet<QString> consentedHexes;
	for (int i = 0; i < 4; i++) {
		consentedHexes.insert(QString::fromLatin1(
			normalizePeerId(clients.at(i)->network->localPeerId())));
	}
	QSet<QString> relayHexes;
	for (int i = 0; i < 12; i++) {
		const QString p = clients.at(i)->host->fanoutLocalParent(serviceId);
		if (!p.isEmpty() && p != leaderHex) {
			QVERIFY(consentedHexes.contains(p));
			relayHexes.insert(p);
		}
	}
	QVERIFY(!relayHexes.isEmpty());

	// Подождём attach и перенос детей в ветки релеев (movedChildren).
	QTest::qWait(1800);

	// Доставка между ветками и один раз у автора/получателя.
	auto* leafA = clients.at(6);
	auto* leafB = clients.at(7);
	for (int i = 0; i < 12; i++) {
		const QString p = clients.at(i)->host->fanoutLocalParent(serviceId);
		if (clients.at(i) != deniedNode && !p.isEmpty() && p != leaderHex
			&& clients.at(i)->host->isFanoutTreeActive(serviceId)) {
			leafA = clients.at(i);
			break;
		}
	}
	for (int i = 8; i < 12; i++) {
		const QString p = clients.at(i)->host->fanoutLocalParent(serviceId);
		if (clients.at(i) != leafA && !p.isEmpty() && clients.at(i)->host->isFanoutTreeActive(serviceId)) {
			leafB = clients.at(i);
			break;
		}
	}
	const QByteArray leafAHex = normalizePeerId(leafA->network->localPeerId());
	QSignalSpy dstSpy(leafB->host.get(), &CollabHostService::presenceChanged);
	QVERIFY(leafA->host->sendPresence(serviceId, QStringLiteral("board-1"),
		makeCursor(515.0, 625.0), &error));
	QTRY_VERIFY_WITH_TIMEOUT([&]() {
		const auto found = findPresence(leafB->host->presence(serviceId,
			QStringLiteral("board-1")), leafAHex);
		return found.has_value() && found->boardCursor == QPointF(515.0, 625.0);
	}(), 6000);
	const int spyAtDelivery = dstSpy.count();
	QTest::qWait(400);
	QCOMPARE(dstSpy.count(), spyAtDelivery);

	// У отозванного узла новый курсор не появляется.
	const auto deniedBefore = findPresence(deniedNode->host->presence(serviceId,
		QStringLiteral("board-1")), leafAHex);
	QVERIFY(!deniedBefore.has_value()
		|| !(deniedBefore->boardCursor == QPointF(515.0, 625.0)));

	// Нагрузка корня в relay-tree ниже, чем в star для тех же 20 исходных кадров.
	const quint64 treeBefore = leader.host->rootPresenceCopiesSent(serviceId);
	for (int i = 0; i < 20; i++) {
		QVERIFY(src->host->sendPresence(serviceId, QStringLiteral("board-1"),
			makeCursor(700.0 + i, 800.0), &error));
		QTest::qWait(3);
	}
	QTest::qWait(300);
	const quint64 treeCopies = leader.host->rootPresenceCopiesSent(serviceId) - treeBefore;
	QVERIFY(treeCopies < starCopies);
	QCOMPARE(leader.host->fanoutActiveRelayCount(serviceId) > 0, true);

	// Подмена origin внешнего RCF1 ретранслятором ломает проверку тега/AAD у ребёнка.
	QString victimRelayHex;
	for (const QString& rHex : relayHexes) {
		for (int i = 0; i < 12; i++) {
			if (clients.at(i)->host->fanoutLocalParent(serviceId) == rHex) {
				victimRelayHex = rHex;
				break;
			}
		}
		if (!victimRelayHex.isEmpty()) {
			break;
		}
	}
	QVERIFY(!victimRelayHex.isEmpty());
	AuthorityTestNode* relayNode = nullptr;
	AuthorityTestNode* childNode = nullptr;
	const QByteArray childPeerTarget = [&]() -> QByteArray {
		for (int i = 0; i < 12; i++) {
			if (clients.at(i)->host->fanoutLocalParent(serviceId) == victimRelayHex) {
				childNode = clients.at(i);
				return normalizePeerId(clients.at(i)->network->localPeerId());
			}
		}
		return {};
	}();
	for (int i = 0; i < 12; i++) {
		const QString hex = QString::fromLatin1(normalizePeerId(
			clients.at(i)->network->localPeerId()));
		if (hex == victimRelayHex) {
			relayNode = clients.at(i);
			break;
		}
	}
	QVERIFY(relayNode && childNode);
	const QByteArray fakeOrigin = normalizePeerId(src->network->localPeerId());
	CollabPresence forgedPresence = makeCursor(4242.0, 2424.0);
	const quint64 forgedSeq = 987654321ULL;
	forgedPresence.seq = forgedSeq;
	forgedPresence.peerId = QString::fromLatin1(fakeOrigin);
	const QByteArray forgedSealed = relayNode->network->sealGroupForOrigin(7,
		normalizePeerId(relayNode->network->localPeerId()),
		CollabMessages::encodePresence(forgedPresence, serviceId, QStringLiteral("board-1")));
	QVERIFY(!forgedSealed.isEmpty());
	const QByteArray forgedFrame = FanoutFrameCodec::encode(serviceId, fakeOrigin,
		forgedSeq, true, 0, forgedSealed);
	QVERIFY(!forgedFrame.isEmpty());
	QVERIFY(relayNode->network->send(childPeerTarget, 7, forgedFrame, nullptr));
	QTest::qWait(300);
	const auto childView = findPresence(childNode->host->presence(serviceId,
		QStringLiteral("board-1")), fakeOrigin);
	QVERIFY(!childView.has_value()
		|| !(childView->boardCursor == QPointF(4242.0, 2424.0)));

	// Ложный fanout-assign от не-лидера отклоняется.
	const QString parentBeforeForgery = childNode->host->fanoutLocalParent(serviceId);
	FanoutMessage fakeAssign;
	fakeAssign.type = QStringLiteral("fanout-assign");
	fakeAssign.service = serviceId;
	fakeAssign.epoch = leader.host->authority(serviceId)->epoch();
	fakeAssign.topologyRevision = 999999;
	fakeAssign.leaderPeerId = leaderHex;
	fakeAssign.parentPeerId = QString::fromLatin1(fakeOrigin);
	// Отправляем с узла relayNode (не ведущий) к childNode.
	QVERIFY(relayNode->network->send(childPeerTarget, 0, encodeFanoutMessage(fakeAssign), nullptr));
	QTest::qWait(250);
	QCOMPARE(childNode->host->fanoutLocalParent(serviceId), parentBeforeForgery);

	// Потеря ретранслятора перепривязывает ветку без смены ведущего и authority.epoch.
	const quint64 leaderEpochBefore = leader.host->authority(serviceId)->epoch();
	const QString leaderAuthorityBefore = leader.host->authority(serviceId)->leader();
	const QByteArray lostRelayPeer = normalizePeerId(relayNode->network->localPeerId());
	// Отключаем сессию релея с ведущим (ведущий видит peerDisconnected релея).
	leader.network->disconnectPeer(lostRelayPeer, DisconnectReason::LocalRequest);
	QTRY_VERIFY_WITH_TIMEOUT(leader.host->isFanoutTreeActive(serviceId)
		&& leader.host->fanoutActiveRelayCount(serviceId) >= 1, 8000);
	QCOMPARE(leader.host->authority(serviceId)->epoch(), leaderEpochBefore);
	QCOMPARE(leader.host->authority(serviceId)->leader(), leaderAuthorityBefore);

	// Дети потерянного релея больше не смотрят на него как на parent.
	QTRY_VERIFY_WITH_TIMEOUT([&]() {
		for (int i = 0; i < 12; i++) {
			if (clients.at(i) == relayNode) {
				continue;
			}
			if (clients.at(i)->host->fanoutLocalParent(serviceId) == victimRelayHex) {
				return false;
			}
		}
		return true;
	}(), 8000);

	// И после перепривязки курсор от ребёнка продолжает доходить до другого участника.
	// Presence идёт unreliable-потоком и в реальной доске шлётся с cursorHz:
	// повторяем кадр, пока ветка/ключи комнаты окончательно не устаканятся.
	QTRY_VERIFY_WITH_TIMEOUT(([&]() {
		leafA->host->sendPresence(serviceId, QStringLiteral("board-1"),
			makeCursor(911.0, 922.0), &error);
		const auto found = findPresence(leafB->host->presence(serviceId,
			QStringLiteral("board-1")), leafAHex);
		return found.has_value() && found->boardCursor == QPointF(911.0, 922.0);
	})(), 8000);

	// Возврат всех в star сбрасывает роли и метрику релеев до нуля.
	leader.controller.globalContext()->setVariable(QStringLiteral("collab.fanout"),
		QStringLiteral("star"));
	QTRY_VERIFY_WITH_TIMEOUT(!leader.host->isFanoutTreeActive(serviceId)
		&& leader.host->fanoutActiveRelayCount(serviceId) == 0, 5000);
	QTRY_VERIFY_WITH_TIMEOUT([&]() {
		for (int i = 0; i < 12; i++) {
			if (clients.at(i) != relayNode && clients.at(i)->host->fanoutLocalParent(serviceId) != leaderHex
				&& !clients.at(i)->host->fanoutLocalParent(serviceId).isEmpty()) {
				return false;
			}
		}
		return true;
	}(), 5000);
}

namespace {

class MemoryRoomStore final : public ICollabRoomStore {
public:
	QHash<QString, ServiceDescriptor> services;
	QHash<QString, AccessPolicy> policies;
	QHash<QString, CollabRoomPersistedState> states;
	QHash<QString, QHash<QString, QString>> roles;
	QVector<ChatMessage> chat;

	bool loadServices(QVector<ServiceDescriptor>* out, QString*) override {
		if (out) {
			out->clear();
			for (const auto& v : services) {
				out->append(v);
			}
		}
		return true;
	}
	bool saveService(const ServiceDescriptor& d, QString*) override {
		services.insert(d.id, d);
		return true;
	}
	bool removeService(const QString& id, QString*) override {
		services.remove(id);
		return true;
	}
	bool saveAccessPolicy(const QString& id, const AccessPolicy& p, QString*) override {
		policies.insert(id, p);
		return true;
	}
	bool loadAccessPolicy(const QString& id, AccessPolicy* out, QString*) override {
		if (!policies.contains(id)) {
			return false;
		}
		if (out) {
			*out = policies.value(id);
		}
		return true;
	}
	bool saveRoomState(const QString& id, const CollabRoomPersistedState& s, QString*) override {
		states.insert(id, s);
		return true;
	}
	bool loadRoomState(const QString& id, CollabRoomPersistedState* out, QString*) override {
		if (!states.contains(id)) {
			return false;
		}
		if (out) {
			*out = states.value(id);
		}
		return true;
	}
	bool appendChatMessage(const ChatMessage& m, QString* error = nullptr) override {
		return appendChatMessageWithSeq(m, nullptr, nullptr, error);
	}
	bool appendChatMessageWithSeq(const ChatMessage& m, qint64* serverSeq,
		bool* inserted, QString*) override {
		qint64 maxSeq = 0;
		for (const auto& item : chat) {
			if (item.serviceId == m.serviceId) {
				maxSeq = qMax(maxSeq, item.serverSeq);
				if (item.id == m.id) {
					if (serverSeq) *serverSeq = item.serverSeq;
					if (inserted) *inserted = false;
					return true;
				}
			}
		}
		ChatMessage copy = m;
		copy.serverSeq = maxSeq + 1;
		chat.append(copy);
		if (serverSeq) *serverSeq = copy.serverSeq;
		if (inserted) *inserted = true;
		return true;
	}
	bool loadChatPage(const QString& serviceId, qint64 afterSeq, int limit,
		ChatSyncStorePage* out, QString*) override {
		if (!out) return false;
		out->messages.clear();
		out->nextCursor = afterSeq;
		out->hasMore = false;
		out->oldestAvailableSeq = 0;
		const int pageLimit = qBound(1, limit, 500);
		for (const auto& item : chat) {
			if (item.serviceId != serviceId) continue;
			if (out->oldestAvailableSeq == 0 || item.serverSeq < out->oldestAvailableSeq) {
				out->oldestAvailableSeq = item.serverSeq;
			}
			if (item.serverSeq <= afterSeq) continue;
			if (out->messages.size() < pageLimit) {
				out->messages.append(item);
				out->nextCursor = item.serverSeq;
			} else {
				out->hasMore = true;
			}
		}
		return true;
	}
	bool loadChatSeqBounds(const QString& serviceId, qint64* oldestSeq,
		qint64* latestSeq, QString*) override {
		if (oldestSeq) *oldestSeq = 0;
		if (latestSeq) *latestSeq = 0;
		for (const auto& item : chat) {
			if (item.serviceId != serviceId) continue;
			if (oldestSeq && (*oldestSeq == 0 || item.serverSeq < *oldestSeq)) *oldestSeq = item.serverSeq;
			if (latestSeq && item.serverSeq > *latestSeq) *latestSeq = item.serverSeq;
		}
		return true;
	}
	bool loadRecentChat(const QString& serviceId, int limit,
		QVector<ChatMessage>* out, QString*) override {
		if (!out) {
			return true;
		}
		out->clear();
		for (const auto& m : chat) {
			if (m.serviceId == serviceId) {
				out->append(m);
			}
		}
		while (out->size() > limit) {
			out->removeFirst();
		}
		return true;
	}
	bool saveRole(const QString& id, const QString& subject,
		const QString& role, QString*) override {
		roles[id].insert(subject, role);
		return true;
	}
	bool loadRoles(const QString& id, QHash<QString, QString>* out, QString*) override {
		if (out) {
			*out = roles.value(id);
		}
		return true;
	}
};

QJsonObject roomPolicyRule(const QString& subject, const QString& key, const QJsonValue& value) {
	return QJsonObject{
		{ QStringLiteral("subject"), subject },
		{ QStringLiteral("scope"), QStringLiteral("service") },
		{ QStringLiteral("key"), key },
		{ QStringLiteral("value"), value },
	};
}

QJsonObject makeTestCard(const QString& id, const QString& text) {
	return QJsonObject{
		{ QStringLiteral("id"), id },
		{ QStringLiteral("kind"), QStringLiteral("text") },
		{ QStringLiteral("text"), text },
		{ QStringLiteral("rect"), QJsonObject{ { QStringLiteral("x"), 0 },
			{ QStringLiteral("y"), 0 }, { QStringLiteral("width"), 120 },
			{ QStringLiteral("height"), 60 } } },
	};
}

QJsonObject boardDocFromCard(const QJsonObject& card) {
	return QJsonObject{
		{ QStringLiteral("items"), QJsonArray{ card } },
		{ QStringLiteral("connections"), QJsonArray() },
	};
}

QString extractStdoutField(const QByteArray& buffer, const QByteArray& marker,
	const QByteArray& key) {
	const int pos = buffer.lastIndexOf(marker);
	if (pos < 0) {
		return {};
	}
	int end = buffer.indexOf('\n', pos);
	if (end < 0) {
		end = buffer.size();
	}
	const QByteArray line = buffer.mid(pos, end - pos);
	const QByteArray token = key + '=';
	const int k = line.indexOf(token);
	if (k < 0) {
		return {};
	}
	const int vStart = k + token.size();
	int vEnd = line.indexOf(' ', vStart);
	if (vEnd < 0) {
		vEnd = line.size();
	}
	return QString::fromLatin1(line.mid(vStart, vEnd - vStart));
}

bool startRoomProcess(std::unique_ptr<QProcess>& proc, const QStringList& args,
	QByteArray& outBuf, QString* portOut, QString* peerOut, QString* errOut) {
	proc = std::make_unique<QProcess>();
	proc->setProgram(QStringLiteral(COLLAB_ROOM_EXE));
	proc->setArguments(args);
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
	proc->setProcessEnvironment(env);
	proc->setProcessChannelMode(QProcess::SeparateChannels);
	QByteArray* buf = &outBuf;
	QProcess* raw = proc.get();
	QObject::connect(raw, &QProcess::readyReadStandardOutput, raw, [buf, raw]() {
		*buf += raw->readAllStandardOutput();
	});
	proc->start();
	if (!proc->waitForStarted(8000)) {
		if (errOut) {
			*errOut = QStringLiteral("QProcess не стартовал: %1").arg(proc->errorString());
		}
		proc->kill();
		proc->waitForFinished(2000);
		return false;
	}
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 15000) {
		if (proc->state() != QProcess::Running) {
			outBuf += proc->readAllStandardOutput();
			if (errOut) {
				*errOut = QStringLiteral("CollabRoom рано завершился (%1): %2 | %3")
					.arg(proc->exitCode())
					.arg(QString::fromUtf8(outBuf.left(500)))
					.arg(QString::fromUtf8(proc->readAllStandardError().left(500)));
			}
			return false;
		}
		const QString p = extractStdoutField(outBuf, QByteArrayLiteral("COLLAB_ROOM_READY"), QByteArrayLiteral("port"));
		const QString peer = extractStdoutField(outBuf, QByteArrayLiteral("COLLAB_ROOM_READY"), QByteArrayLiteral("peerId"));
		if (!p.isEmpty() && !peer.isEmpty()) {
			if (portOut) {
				*portOut = p;
			}
			if (peerOut) {
				*peerOut = peer;
			}
			return true;
		}
		QTest::qWait(50);
	}
	if (errOut) {
		*errOut = QStringLiteral("Таймаут ожидания COLLAB_ROOM_READY: %1").arg(QString::fromUtf8(outBuf.left(500)));
	}
	proc->kill();
	proc->waitForFinished(3000);
	return false;
}

} // namespace

void TestCollabNetwork::testRoomCore_SharedAclChatAndInMemoryStore() {
	MemoryRoomStore store;
	CollabRoomCoreConfig cfg;
	cfg.serverPeerIdHex = QStringLiteral("dddddddddddddddddddddddddddddddd");
	cfg.serverName = QStringLiteral("CoreTest");

	const PeerId peerA = QByteArrayLiteral("11111111111111111111111111111111");
	const PeerId peerB = QByteArrayLiteral("22222222222222222222222222222222");
	const QString hashA = QString(64, QLatin1Char('a'));
	const QString hashB = QString(64, QLatin1Char('b'));

	struct Sent { PeerId to; ChannelId ch; QByteArray data; };
	QVector<Sent> outbox;
	CollabRoomCallbacks cb;
	cb.sendToPeer = [&outbox](const PeerId& to, ChannelId ch, const QByteArray& data) {
		outbox.append(Sent{ to, ch, data });
	};
	cb.isPeerConnected = [](const PeerId&) { return true; };
	cb.userHashForPeer = [=](const PeerId& p) {
		return p == peerA ? hashA : (p == peerB ? hashB : QString());
	};
	cb.subjectForPeer = [=](const PeerId& p) {
		if (p == peerA) return QStringLiteral("user:") + hashA;
		if (p == peerB) return QStringLiteral("user:") + hashB;
		return QString();
	};

	const QJsonObject card0 = makeTestCard(QStringLiteral("c1"), QStringLiteral("initial"));
	const QJsonObject roomObj{
		{ QStringLiteral("id"), QStringLiteral("svc-core") },
		{ QStringLiteral("name"), QStringLiteral("CoreRoom") },
		{ QStringLiteral("trustMode"), QStringLiteral("open") },
		{ QStringLiteral("document"), QJsonObject{ { QStringLiteral("id"), QStringLiteral("board-1") },
			{ QStringLiteral("class"), QStringLiteral("collab-whiteboard") }, { QStringLiteral("title"), QStringLiteral("CoreBoard") } } },
		{ QStringLiteral("policy"), QJsonArray{
			roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.view"), QStringLiteral("allow")),
			roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.read"), QStringLiteral("allow")),
			roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.edit"), QStringLiteral("deny")),
			roomPolicyRule(QStringLiteral("user:") + hashA, QStringLiteral("board.card.content.edit"), QStringLiteral("allow")),
		} },
		{ QStringLiteral("boardState"), boardDocFromCard(card0) },
	};
	const QJsonDocument configDoc(QJsonObject{ { QStringLiteral("rooms"), QJsonArray{ roomObj } } });

	CollabRoomCore core(cfg, &store, cb);
	QString error;
	QVERIFY2(core.initialize(&error), qPrintable(error));
	QVERIFY2(core.applyConfigJson(configDoc, &error), qPrintable(error));

	auto lastPayload = [&](const PeerId& to, const QString& type) -> QByteArray {
		for (int i = outbox.size() - 1; i >= 0; i--) {
			if (outbox.at(i).to != to) {
				continue;
			}
			const QJsonObject obj = QJsonDocument::fromJson(outbox.at(i).data).object();
			if (obj.value(QStringLiteral("type")).toString() == type) {
				return outbox.at(i).data;
			}
		}
		return {};
	};

	core.handleMessage(peerB, 0, CatalogMessages::encodeCatalogRequest(0));
	const QByteArray catResp = lastPayload(peerB, QStringLiteral("catalog-response"));
	QVERIFY(!catResp.isEmpty());
	const auto cat = CatalogMessages::decodeCatalogResponse(
		QJsonDocument::fromJson(catResp).object(), &error);
	QVERIFY(cat.has_value() && cat->service(QStringLiteral("svc-core")).has_value());

	core.handleMessage(peerA, 1, CollabMessages::encodeSyncRequest(QStringLiteral("svc-core"), QStringLiteral("board-1")));
	core.handleMessage(peerB, 1, CollabMessages::encodeSyncRequest(QStringLiteral("svc-core"), QStringLiteral("board-1")));

	const QByteArray accA = lastPayload(peerA, QStringLiteral("access-effective"));
	const QByteArray accB = lastPayload(peerB, QStringLiteral("access-effective"));
	QVERIFY(!accA.isEmpty() && !accB.isEmpty());
	QString sid;
	const auto rightsA = AccessMessages::decodeAccessEffective(
		QJsonDocument::fromJson(accA).object(), &sid, &error);
	const auto rightsB = AccessMessages::decodeAccessEffective(
		QJsonDocument::fromJson(accB).object(), &sid, &error);
	QVERIFY(rightsA.has_value() && rightsB.has_value());
	QVERIFY(rightsA->allowed(QStringLiteral("board.card.content.edit")));
	QVERIFY(!rightsB->allowed(QStringLiteral("board.card.content.edit")));

	const QJsonObject boardToB = BoardMessages::decode(lastPayload(peerB, QStringLiteral("board-state")))->state;
	QCOMPARE(testBoardItemById(boardToB, QStringLiteral("c1")).value(QStringLiteral("text")).toString(),
		QStringLiteral("initial"));

	// B пытается править контент без права: access-denied и серверный снимок не меняется.
	QJsonObject bHack = makeTestCard(QStringLiteral("c1"), QStringLiteral("B-HACK"));
	core.handleMessage(peerB, 1, BoardMessages::encodeState(QStringLiteral("svc-core"),
		QStringLiteral("board-1"), 9, QStringLiteral("peerB"), boardDocFromCard(bHack)));
	const QByteArray denied = lastPayload(peerB, QStringLiteral("access-denied"));
	QVERIFY(!denied.isEmpty());
	const auto deniedObj = AccessMessages::decodeAccessDenied(QJsonDocument::fromJson(denied).object(), &error);
	QVERIFY(deniedObj.has_value() && deniedObj->key == QStringLiteral("board.card.content.edit"));

	// A правит с правом: изменение применяется на сервере и уходит B.
	QJsonObject aOk = makeTestCard(QStringLiteral("c1"), QStringLiteral("A-OK"));
	core.handleMessage(peerA, 1, BoardMessages::encodeState(QStringLiteral("svc-core"),
		QStringLiteral("board-1"), 10, QStringLiteral("peerA"), boardDocFromCard(aOk)));
	QVERIFY2(core.flushDirty(&error), qPrintable(error));
	const auto persisted = store.states.value(QStringLiteral("svc-core")).documentsState
		.value(QStringLiteral("documents")).toObject()
		.value(QStringLiteral("board-1")).toObject()
		.value(QStringLiteral("boardState")).toObject();
	QCOMPARE(testBoardItemById(persisted, QStringLiteral("c1")).value(QStringLiteral("text")).toString(),
		QStringLiteral("A-OK"));
	const QByteArray relayedToB = lastPayload(peerB, QStringLiteral("board-state"));
	QVERIFY(BoardMessages::decode(relayedToB).has_value());
	QCOMPARE(testBoardItemById(BoardMessages::decode(relayedToB)->state,
		QStringLiteral("c1")).value(QStringLiteral("text")).toString(), QStringLiteral("A-OK"));

	// Чат: подписывается автором сессии, а не присланной строкой, пишется синхронно.
	ChatMessage chat;
	chat.id = QStringLiteral("m-1");
	chat.serviceId = QStringLiteral("svc-core");
	chat.author = QStringLiteral("user:spoofed");
	chat.text = QStringLiteral("Привет комната");
	chat.timestampMs = QDateTime::currentMSecsSinceEpoch();
	core.handleMessage(peerA, 0, ChatMessages::encode(chat));
	QCOMPARE(store.chat.size(), 1);
	QVERIFY(store.chat.first().author != QStringLiteral("user:spoofed"));
	QVERIFY(!lastPayload(peerB, QStringLiteral("chat-message")).isEmpty());

	// Устаревшая эпоха в board-state отвергается.
	QJsonObject staleObj = QJsonDocument::fromJson(BoardMessages::encodeState(
		QStringLiteral("svc-core"), QStringLiteral("board-1"), 11, QStringLiteral("peerA"),
		boardDocFromCard(aOk))).object();
	staleObj.insert(QStringLiteral("epoch"), 99999);
	core.handleMessage(peerA, 1, QJsonDocument(staleObj).toJson(QJsonDocument::Compact));
	QCOMPARE(AccessMessages::decodeAccessDenied(QJsonDocument::fromJson(
		lastPayload(peerA, QStringLiteral("access-denied"))).object())->key,
		QStringLiteral("authority.epoch"));
	QCOMPARE(store.chat.size(), 1);

	// Полное пересоздание ядра на том же хранилище: состояние и чат восстанавливаются.
	QVector<Sent> outbox2;
	CollabRoomCallbacks cb2 = cb;
	cb2.sendToPeer = [&outbox2](const PeerId& to, ChannelId ch, const QByteArray& data) {
		outbox2.append(Sent{ to, ch, data });
	};
	CollabRoomCore core2(cfg, &store, cb2);
	QVERIFY2(core2.initialize(&error), qPrintable(error));
	QVERIFY(core2.catalog().service(QStringLiteral("svc-core")).has_value());
	outbox2.clear();
	core2.handleMessage(peerB, 1, CollabMessages::encodeSyncRequest(QStringLiteral("svc-core"), QStringLiteral("board-1")));
	bool foundBoard = false;
	bool foundChat = false;
	for (const auto& s : outbox2) {
		if (s.to != peerB) continue;
		const QJsonObject obj = QJsonDocument::fromJson(s.data).object();
		const QString t = obj.value(QStringLiteral("type")).toString();
		if (t == QLatin1String("board-state")) {
			const auto decoded = BoardMessages::decode(s.data);
			if (decoded && testBoardItemById(decoded->state, QStringLiteral("c1")).value(QStringLiteral("text")).toString() == QStringLiteral("A-OK")) {
				foundBoard = true;
			}
		}
		if (t == QLatin1String("chat-message")) {
			const auto msg = ChatMessage::fromJson(obj);
			if (msg && msg->text == QStringLiteral("Привет комната") && msg->sync) {
				foundChat = true;
			}
		}
	}
	QVERIFY(foundBoard && foundChat);
}

void TestCollabNetwork::testRoomStore_SqlCipherPersistenceAndWrongKey() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString dbPath = dir.filePath(QStringLiteral("room.db"));
	const QString key1 = QString::fromLatin1(CollabE2E::generateRoomKey().toHex());
	const QString key2 = QString::fromLatin1(CollabE2E::generateRoomKey().toHex());
	QString error;

	{
		SqlCipherRoomStore store;
		QVERIFY2(store.open(dbPath, key1, &error), qPrintable(error));
		ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-sql"),
			QStringLiteral("user:owner-sql"));
		descriptor.name = QStringLiteral("SQLCipher Room");
		QVERIFY2(store.saveService(descriptor, &error), qPrintable(error));
		AccessPolicy policy;
		QVERIFY(policy.setRule(makeBoolRule(QStringLiteral("all"), QStringLiteral("service"),
			QStringLiteral("board.view"), true), DocumentRights::whiteboardDeclarations(), &error));
		QVERIFY2(store.saveAccessPolicy(descriptor.id, policy, &error), qPrintable(error));
		CollabRoomPersistedState st;
		st.epoch = 3;
		st.leaderPeerId = QStringLiteral("leader-hex");
		st.documentsState = QJsonObject{ { QStringLiteral("documents"), QJsonObject{
			{ QStringLiteral("board-1"), QJsonObject{
				{ QStringLiteral("boardState"), boardDocFromCard(makeTestCard(QStringLiteral("k1"), QStringLiteral("PERSISTED_CARD"))) },
				{ QStringLiteral("boardRevision"), 5 }
			} }
		} } };
		QVERIFY2(store.saveRoomState(descriptor.id, st, &error), qPrintable(error));
		ChatMessage msg;
		msg.id = QStringLiteral("sql-m1");
		msg.serviceId = descriptor.id;
		msg.author = QStringLiteral("user:owner-sql");
		msg.text = QStringLiteral("persisted chat");
		msg.timestampMs = QDateTime::currentMSecsSinceEpoch();
		QVERIFY2(store.appendChatMessage(msg, &error), qPrintable(error));
		QVERIFY2(store.saveRole(descriptor.id, QStringLiteral("user:u1"), QStringLiteral("admin"), &error), qPrintable(error));
		store.close();
	}

	{
		SqlCipherRoomStore store;
		QVERIFY2(store.open(dbPath, key1, &error), qPrintable(error));
		QVector<ServiceDescriptor> services;
		QVERIFY2(store.loadServices(&services, &error), qPrintable(error));
		QCOMPARE(services.size(), 1);
		QCOMPARE(services.first().name, QStringLiteral("SQLCipher Room"));
		AccessPolicy policy;
		QVERIFY2(store.loadAccessPolicy(services.first().id, &policy, &error), qPrintable(error));
		QCOMPARE(policy.rules().size(), 1);
		CollabRoomPersistedState st;
		QVERIFY2(store.loadRoomState(services.first().id, &st, &error), qPrintable(error));
		const auto bState = st.documentsState.value(QStringLiteral("documents")).toObject()
			.value(QStringLiteral("board-1")).toObject()
			.value(QStringLiteral("boardState")).toObject();
		QCOMPARE(testBoardItemById(bState, QStringLiteral("k1")).value(QStringLiteral("text")).toString(),
			QStringLiteral("PERSISTED_CARD"));
		QVector<ChatMessage> chat;
		QVERIFY2(store.loadRecentChat(services.first().id, 50, &chat, &error), qPrintable(error));
		QCOMPARE(chat.size(), 1);
		QCOMPARE(chat.first().text, QStringLiteral("persisted chat"));
		QHash<QString, QString> roles;
		QVERIFY2(store.loadRoles(services.first().id, &roles, &error), qPrintable(error));
		QCOMPARE(roles.value(QStringLiteral("user:u1")), QStringLiteral("admin"));
		store.close();
	}

	{
		SqlCipherRoomStore badKey;
		QVERIFY2(!badKey.open(dbPath, key2, &error), "Wrong SQLCipher key must be rejected");
	}
}

void TestCollabNetwork::testRoomServer_ProcessEndToEndAndRestart() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString dataDir = dir.filePath(QStringLiteral("room-data"));
	const QString configPath = dir.filePath(QStringLiteral("rooms.json"));

	const QJsonObject card1 = makeTestCard(QStringLiteral("c1"), QStringLiteral("INITIAL_TEXT"));
	const QJsonObject roCard = makeTestCard(QStringLiteral("ro-card"), QStringLiteral("RO_ORIGINAL"));
	const QJsonObject configRoot{
		{ QStringLiteral("rooms"), QJsonArray{
			QJsonObject{
				{ QStringLiteral("id"), QStringLiteral("room-svc") },
				{ QStringLiteral("name"), QStringLiteral("Серверная доска") },
				{ QStringLiteral("trustMode"), QStringLiteral("open") },
				{ QStringLiteral("document"), QJsonObject{ { QStringLiteral("id"), QStringLiteral("board-1") },
					{ QStringLiteral("class"), QStringLiteral("collab-whiteboard") }, { QStringLiteral("title"), QStringLiteral("Доска сервера") } } },
				{ QStringLiteral("policy"), QJsonArray{
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.view"), QStringLiteral("allow")),
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.read"), QStringLiteral("allow")),
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.edit"), QStringLiteral("allow")),
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.title.edit"), QStringLiteral("allow")),
				} },
				{ QStringLiteral("boardState"), boardDocFromCard(card1) },
			},
			QJsonObject{
				{ QStringLiteral("id"), QStringLiteral("room-ro") },
				{ QStringLiteral("name"), QStringLiteral("Доска только чтения") },
				{ QStringLiteral("trustMode"), QStringLiteral("open") },
				{ QStringLiteral("document"), QJsonObject{ { QStringLiteral("id"), QStringLiteral("board-1") },
					{ QStringLiteral("class"), QStringLiteral("collab-whiteboard") }, { QStringLiteral("title"), QStringLiteral("РО") } } },
				{ QStringLiteral("policy"), QJsonArray{
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.view"), QStringLiteral("allow")),
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.read"), QStringLiteral("allow")),
					roomPolicyRule(QStringLiteral("all"), QStringLiteral("board.card.content.edit"), QStringLiteral("deny")),
				} },
				{ QStringLiteral("boardState"), boardDocFromCard(roCard) },
			},
		} },
	};
	{
		QFile f(configPath);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(QJsonDocument(configRoot).toJson(QJsonDocument::Indented));
		f.close();
	}

	QString portStr, peerHex, err;
	std::unique_ptr<QProcess> serverProc;
	struct ProcessCleanupGuard {
		std::unique_ptr<QProcess>* p;
		~ProcessCleanupGuard() {
			if (p && *p && (*p)->state() != QProcess::NotRunning) {
				(*p)->kill();
				(*p)->waitForFinished(3000);
			}
		}
	} guard1{ &serverProc };
	QByteArray serverOut;
	QStringList args1{ QStringLiteral("--port=0"), QStringLiteral("--data-dir=") + dataDir,
		QStringLiteral("--config=") + configPath };
	QVERIFY2(startRoomProcess(serverProc, args1, serverOut, &portStr, &peerHex, &err), qPrintable(err));
	const quint16 port1 = static_cast<quint16>(portStr.toUShort());

	{
		TestController ctrlA, ctrlB;
		auto netA = makeGnsService(ctrlA, 121, QStringLiteral("RoomClientA"));
		auto netB = makeGnsService(ctrlB, 122, QStringLiteral("RoomClientB"));
		QVERIFY(netA && netB);
		CollabHostService hostA(netA.get(), nullptr, std::make_unique<MemoryStorage>());
		CollabHostService hostB(netB.get(), nullptr, std::make_unique<MemoryStorage>());
		QString error;
		QVERIFY(netA->setEnabled(true, &error));
		QVERIFY(netB->setEnabled(true, &error));
		QVERIFY(netA->connectTo(QHostAddress::LocalHost, port1, QString(), &error));
		QVERIFY(netB->connectTo(QHostAddress::LocalHost, port1, QString(), &error));
		QTRY_VERIFY_WITH_TIMEOUT(netA->peers().size() == 1 && netB->peers().size() == 1, 10000);
		const PeerId serverPeer = netA->peers().first().id;
		QCOMPARE(QString::fromLatin1(serverPeer), peerHex);

		QTRY_VERIFY_WITH_TIMEOUT(hostA.remoteCatalog(serverPeer).has_value()
			&& hostA.remoteCatalog(serverPeer)->service(QStringLiteral("room-svc")).has_value()
			&& hostB.remoteCatalog(serverPeer).has_value()
			&& hostB.remoteCatalog(serverPeer)->service(QStringLiteral("room-ro")).has_value(), 10000);

		QVERIFY2(hostA.joinService(serverPeer, QStringLiteral("room-svc"), QStringLiteral("board-1"), &error), qPrintable(error));
		QVERIFY2(hostB.joinService(serverPeer, QStringLiteral("room-svc"), QStringLiteral("board-1"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(hostA.can(QStringLiteral("room-svc"), QStringLiteral("board.card.content.edit"))
			&& hostB.can(QStringLiteral("room-svc"), QStringLiteral("board.card.content.edit")), 10000);

		QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(hostA.boardState(QStringLiteral("room-svc"),
			QStringLiteral("board-1")), QStringLiteral("c1")).value(QStringLiteral("text")).toString()
			== QStringLiteral("INITIAL_TEXT"), 10000);

		QJsonObject edited = card1;
		edited.insert(QStringLiteral("text"), QStringLiteral("BEFORE_RESTART"));
		QVERIFY2(hostA.setBoardState(QStringLiteral("room-svc"), QStringLiteral("board-1"),
			boardDocFromCard(edited), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(hostB.boardState(QStringLiteral("room-svc"),
			QStringLiteral("board-1")), QStringLiteral("c1")).value(QStringLiteral("text")).toString()
			== QStringLiteral("BEFORE_RESTART"), 10000);

		// Правка доски B -> A (обратное направление).
		QJsonObject editedB = card1;
		editedB.insert(QStringLiteral("text"), QStringLiteral("BEFORE_RESTART"));
		editedB.insert(QStringLiteral("title"), QStringLiteral("Заголовок от B"));
		// hostB меняет свой снимок валидно (меняет только разрешённый title).
		QJsonObject currentB = hostB.boardState(QStringLiteral("room-svc"), QStringLiteral("board-1"));
		QJsonArray itemsB = currentB.value(QStringLiteral("items")).toArray();
		QJsonObject itemB = itemsB.first().toObject();
		itemB.insert(QStringLiteral("title"), QStringLiteral("Заголовок от B"));
		itemsB[0] = itemB;
		currentB.insert(QStringLiteral("items"), itemsB);
		QVERIFY2(hostB.setBoardState(QStringLiteral("room-svc"), QStringLiteral("board-1"),
			currentB, &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(hostA.boardState(QStringLiteral("room-svc"),
			QStringLiteral("board-1")), QStringLiteral("c1")).value(QStringLiteral("title")).toString()
			== QStringLiteral("Заголовок от B"), 10000);

		// Чат от A доходит до B.
		QVERIFY2(hostA.sendChat(QStringLiteral("room-svc"), QStringLiteral("hello before restart"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT([&]() {
			for (const auto& m : hostB.chatHistory(QStringLiteral("room-svc"))) {
				if (m.text == QStringLiteral("hello before restart")) return true;
			}
			return false;
		}(), 10000);

		// Прямая сетевая операция на read-only сервис в обход клиентской проверки -> access-denied от сервера.
		QVERIFY2(hostA.joinService(serverPeer, QStringLiteral("room-ro"), QStringLiteral("board-1"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(hostA.can(QStringLiteral("room-ro"), QStringLiteral("board.view")), 10000);
		QVERIFY(!hostA.can(QStringLiteral("room-ro"), QStringLiteral("board.card.content.edit")));
		QSignalSpy deniedSpy(&hostA, &CollabHostService::accessDenied);
		const QByteArray rawHack = BoardMessages::encodeState(QStringLiteral("room-ro"),
			QStringLiteral("board-1"), 77, QStringLiteral("hack"),
			boardDocFromCard(makeTestCard(QStringLiteral("ro-card"), QStringLiteral("RO_HACK"))));
		QVERIFY2(netA->send(serverPeer, kCollabDocumentChannel, rawHack, &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT([&]() {
			for (int i = 0; i < deniedSpy.count(); i++) {
				const auto args = deniedSpy.at(i);
				if (args.value(0).toString() == QStringLiteral("room-ro")
					&& args.value(1).toString() == QStringLiteral("board.card.content.edit")) {
					return true;
				}
			}
			return false;
		}(), 10000);
	}

	// Корректное завершение сервера через stdin `quit` с flush в SQLCipher.
	QVERIFY(serverProc->write("status\n") > 0);
	QTest::qWait(300);
	QVERIFY(serverProc->write("quit\n") > 0);
	serverProc->closeWriteChannel();
	QVERIFY2(serverProc->waitForFinished(15000), "Сервер не завершился по quit");
	QCOMPARE(serverProc->exitStatus(), QProcess::NormalExit);
	QCOMPARE(serverProc->exitCode(), 0);
	serverProc.reset();

	// Второй старт БЕЗ --config на том же порту: всё восстанавливается из SQLCipher.
	QString portStr2, peerHex2, err2;
	std::unique_ptr<QProcess> serverProc2;
	struct ProcessCleanupGuard2 {
		std::unique_ptr<QProcess>* p;
		~ProcessCleanupGuard2() {
			if (p && *p && (*p)->state() != QProcess::NotRunning) {
				(*p)->kill();
				(*p)->waitForFinished(3000);
			}
		}
	} guard2{ &serverProc2 };
	QByteArray serverOut2;
	QStringList args2{ QStringLiteral("--port=") + QString::number(port1),
		QStringLiteral("--data-dir=") + dataDir };
	QVERIFY2(startRoomProcess(serverProc2, args2, serverOut2, &portStr2, &peerHex2, &err2), qPrintable(err2));
	QCOMPARE(portStr2, QString::number(port1));
	QCOMPARE(peerHex2, peerHex);

	{
		TestController ctrlC;
		auto netC = makeGnsService(ctrlC, 123, QStringLiteral("RoomClientAfterRestart"));
		QVERIFY(netC);
		CollabHostService hostC(netC.get(), nullptr, std::make_unique<MemoryStorage>());
		QString error;
		QVERIFY(netC->setEnabled(true, &error));
		QVERIFY(netC->connectTo(QHostAddress::LocalHost, port1, QString(), &error));
		QTRY_VERIFY_WITH_TIMEOUT(netC->peers().size() == 1, 10000);
		const PeerId serverPeer = netC->peers().first().id;
		QTRY_VERIFY_WITH_TIMEOUT(hostC.remoteCatalog(serverPeer).has_value()
			&& hostC.remoteCatalog(serverPeer)->service(QStringLiteral("room-svc")).has_value()
			&& hostC.remoteCatalog(serverPeer)->service(QStringLiteral("room-ro")).has_value(), 10000);

		QVERIFY2(hostC.joinService(serverPeer, QStringLiteral("room-svc"), QStringLiteral("board-1"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(hostC.boardState(QStringLiteral("room-svc"),
			QStringLiteral("board-1")), QStringLiteral("c1")).value(QStringLiteral("text")).toString()
			== QStringLiteral("BEFORE_RESTART"), 10000);
		QTRY_VERIFY_WITH_TIMEOUT([&]() {
			for (const auto& m : hostC.chatHistory(QStringLiteral("room-svc"))) {
				if (m.text == QStringLiteral("hello before restart")) return true;
			}
			return false;
		}(), 10000);

		QVERIFY2(hostC.joinService(serverPeer, QStringLiteral("room-ro"), QStringLiteral("board-1"), &error), qPrintable(error));
		QTRY_VERIFY_WITH_TIMEOUT(testBoardItemById(hostC.boardState(QStringLiteral("room-ro"),
			QStringLiteral("board-1")), QStringLiteral("ro-card")).value(QStringLiteral("text")).toString()
			== QStringLiteral("RO_ORIGINAL"), 10000);
	}

	QVERIFY(serverProc2->write("quit\n") > 0);
	serverProc2->closeWriteChannel();
	QVERIFY2(serverProc2->waitForFinished(15000), "Второй сервер не завершился по quit");
	QCOMPARE(serverProc2->exitCode(), 0);
}

void TestCollabNetwork::testRoomServer_PasswordStatusAndHeadless() {
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	const QString dataDir = dir.filePath(QStringLiteral("secure-room"));
	const QString passwordPath = dir.filePath(QStringLiteral("room.pw"));
	{
		QFile f(passwordPath);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("secret-room-pass\n");
		f.close();
	}
	const QString configPath = dir.filePath(QStringLiteral("one.json"));
	const QJsonObject cfg{
		{ QStringLiteral("rooms"), QJsonArray{ QJsonObject{
			{ QStringLiteral("id"), QStringLiteral("pw-room") },
			{ QStringLiteral("name"), QStringLiteral("Парольная комната") },
			{ QStringLiteral("trustMode"), QStringLiteral("open") },
			{ QStringLiteral("document"), QJsonObject{ { QStringLiteral("id"), QStringLiteral("board-1") },
				{ QStringLiteral("class"), QStringLiteral("collab-whiteboard") } } },
		} } },
	};
	{
		QFile f(configPath);
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write(QJsonDocument(cfg).toJson());
	}

	QString portStr, peerHex, err;
	std::unique_ptr<QProcess> proc;
	QByteArray out;
	QStringList args{ QStringLiteral("--port=0"), QStringLiteral("--data-dir=") + dataDir,
		QStringLiteral("--config=") + configPath,
		QStringLiteral("--room-password-file=") + passwordPath,
		QStringLiteral("--max-peers=32") };
	QVERIFY2(startRoomProcess(proc, args, out, &portStr, &peerHex, &err), qPrintable(err));
	const quint16 port = static_cast<quint16>(portStr.toUShort());

	{
		TestController ctrlWrong;
		auto wrongNet = makeGnsService(ctrlWrong, 124, QStringLiteral("WrongPwClient"));
		QString error;
		QVERIFY(wrongNet->setEnabled(true, &error));
		wrongNet->connectTo(QHostAddress::LocalHost, port, QStringLiteral("wrong-pass"), &error);
		QTest::qWait(1200);
		QCOMPARE(wrongNet->peers().size(), 0);
	}

	{
		TestController ctrlOk;
		auto okNet = makeGnsService(ctrlOk, 125, QStringLiteral("RightPwClient"));
		QString error;
		QVERIFY(okNet->setEnabled(true, &error));
		QVERIFY(okNet->connectTo(QHostAddress::LocalHost, port, QStringLiteral("secret-room-pass"), &error));
		QTRY_COMPARE_WITH_TIMEOUT(okNet->peers().size(), 1, 10000);
	}

	QVERIFY(proc->write("status\n") > 0);
	QByteArray beforeStatus;
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 5000) {
		const QString s = extractStdoutField(out, QByteArrayLiteral("STATUS "), QByteArray());
		Q_UNUSED(s);
		const int pos = out.lastIndexOf("STATUS {");
		if (pos >= 0) {
			int end = out.indexOf('\n', pos);
			if (end > pos) {
				beforeStatus = out.mid(pos + 7, end - pos - 7);
				break;
			}
		}
		QTest::qWait(50);
	}
	QVERIFY(!beforeStatus.isEmpty());
	const QJsonObject summary = QJsonDocument::fromJson(beforeStatus).object();
	QCOMPARE(summary.value(QStringLiteral("rooms")).toArray().size(), 1);
	QVERIFY(!summary.contains(QStringLiteral("dbKey")) && !summary.contains(QStringLiteral("password")));

	QVERIFY(proc->write("quit\n") > 0);
	proc->closeWriteChannel();
	QVERIFY(proc->waitForFinished(15000));
	QCOMPARE(proc->exitCode(), 0);
}

void TestCollabNetwork::testRoomHost_LanIpPinIgnoresSanMismatchAndRejectsWrongPin() {
	QStandardPaths::setTestModeEnabled(true);
	QHostAddress lanIp;
	for (const QHostAddress& a : QNetworkInterface::allAddresses()) {
		if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback()
			&& !a.isInSubnet(QHostAddress(QStringLiteral("169.254.0.0")), 16)) {
			lanIp = a;
			break;
		}
	}
	QVERIFY2(!lanIp.isNull(), "LAN IPv4 address must exist on test host");
	qInfo() << "LAN_IP_FOR_TEST:" << lanIp.toString();

	QTemporaryDir serverDir;
	QVERIFY(serverDir.isValid());
	CollabRoomHostService roomHost(nullptr, nullptr, nullptr);
	CollabRoomHostConfig serverCfg;
	serverCfg.dataDir = serverDir.path();
	serverCfg.bindAddress = QStringLiteral("0.0.0.0");
	serverCfg.lobbyApprovalRequired = false;
	serverCfg.defaultRoomId = QStringLiteral("chat-main");
	serverCfg.port = 0;
	serverCfg.insecurePlainTcp = false;
	QString error;
	QVERIFY2(roomHost.start(serverCfg, &error), qPrintable(error));

	ChatClientSession client;
	QTemporaryDir storeDir;
	QVERIFY(storeDir.isValid());
	ChatClientConfig cfg;
	cfg.serverHost = lanIp.toString();
	cfg.serverPort = roomHost.localPort();
	cfg.expectedServerPeerIdHex = QString::fromLatin1(roomHost.localPeerIdHex());
	cfg.storeDir = storeDir.path();
	cfg.initialServiceId = QStringLiteral("chat-main");
	// Точный формат pin из ChatClientUiController::connectWithParams:
	cfg.tlsOptions.mode = TcpTlsMode::TlsRequired;
	cfg.tlsOptions.pinnedServerCertSha256 = QByteArray::fromHex(
		roomHost.certificatePinSha256Hex().toLatin1());
	QCOMPARE(cfg.tlsOptions.pinnedServerCertSha256.size(), 32);
	cfg.reconnectJitterRatio = 0.0;
	cfg.reconnectBaseDelayMs = 1000;
	cfg.reconnectMaxDelayMs = 2000;
	client.configure(cfg);
	QVERIFY2(client.setIdentity(ChatClientIdentity{
		Identity::fromMasterSeed(QByteArray(32, '7')).value(), QStringLiteral("LanUser"),
		QByteArray(32, '9').toHex()}, &error), qPrintable(error));
	QSignalSpy logSpy(&client, &ChatClientSession::logMessage);
	QVERIFY2(client.connectToServer(&error), qPrintable(error));
	const bool reached = QTest::qWaitFor([&client] {
		return client.state() == ChatSessionState::Online;
	}, 15000);
	if (!reached) {
		for (const auto& a : logSpy) {
			qInfo().noquote() << "LOG:" << a.at(0).toString();
		}
	}
	QVERIFY2(reached, qPrintable(client.lastError()));
	qInfo() << "LAN CONNECT RESULT state=" << int(client.state())
		<< "serverPeerId=" << client.serverPeerIdHex();
	client.logout();

	// Неверный pin (при совпадающем serverPeerId) обязан отклонить чужой сертификат.
	ChatClientSession badPinClient;
	QTemporaryDir badStoreDir;
	QVERIFY(badStoreDir.isValid());
	cfg.storeDir = badStoreDir.path();
	cfg.tlsOptions.pinnedServerCertSha256 = QByteArray(32, char(0x42));
	QCOMPARE(cfg.tlsOptions.pinnedServerCertSha256.size(), 32);
	badPinClient.configure(cfg);
	QVERIFY2(badPinClient.setIdentity(ChatClientIdentity{
		Identity::fromMasterSeed(QByteArray(32, '8')).value(), QStringLiteral("BadPin"),
		QByteArray(32, '6').toHex()}, &error), qPrintable(error));
	QSignalSpy badErrSpy(&badPinClient, &ChatClientSession::errorOccurred);
	QVERIFY2(badPinClient.connectToServer(&error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(!badErrSpy.isEmpty(), 10000);
	QCOMPARE(badPinClient.state(), ChatSessionState::Offline);
	QVERIFY2(badPinClient.lastError().contains(QStringLiteral("pin")),
		qPrintable(badPinClient.lastError()));
	badPinClient.logout();
	roomHost.stop();
}

void TestCollabNetwork::testRoomHost_InProcessTcpTlsClientsSyncAuditAndRestart() {
	QStandardPaths::setTestModeEnabled(true);
	LoopbackNetwork network;
	TestController controller;
	auto networkService = makeService(controller, network, 211,
		QStringLiteral("RoomHostAudit"), false, false);
	QVERIFY(networkService);
	auto storage = std::make_unique<MemoryStorage>();
	MemoryStorage* storagePtr = storage.get();
	auto host = std::make_unique<CollabHostService>(networkService.get(), nullptr,
		std::move(storage));

	CollabRoomHostService roomHost(nullptr, host.get(), nullptr);
	QSignalSpy debugSpy(&roomHost, &CollabRoomHostService::debugEvent);
	QSignalSpy auditSpy(&roomHost, &CollabRoomHostService::auditAppended);
	QTemporaryDir serverDir;
	QVERIFY(serverDir.isValid());
	CollabRoomHostConfig serverCfg;
	serverCfg.dataDir = serverDir.path();
	serverCfg.bindAddress = QStringLiteral("127.0.0.1");
	serverCfg.port = 0;
	serverCfg.insecurePlainTcp = false;
	serverCfg.roomPassword = QStringLiteral("room-pass-secret-77");
	serverCfg.defaultRoomId = QStringLiteral("chat-main");
	serverCfg.defaultRoomName = QStringLiteral("Общий чат");
	serverCfg.lobbyApprovalRequired = false;

	QString error;
	QVERIFY2(roomHost.start(serverCfg, &error), qPrintable(error));
	QVERIFY(roomHost.isRunning());
	QVERIFY(roomHost.localPort() > 0);
	QCOMPARE(roomHost.certificatePinSha256Hex().size(), 64);
	QVERIFY(roomHost.localPeerIdHex().size() == 32);
	QCOMPARE(roomHost.serverEndpointHint(),
		QStringLiteral("127.0.0.1:%1").arg(roomHost.localPort()));
	QCOMPARE(roomHost.serverEndpointHints().size(), 1);
	QVERIFY(!roomHost.addOrUpdateChatRoom(QStringLiteral("bad id"), QStringLiteral("Bad"),
		true, &error));

	auto makeClientIdentity = [](int tag, const QString& name) {
		QByteArray seed(32, '\0');
		for (int i = 0; i < 32; ++i) {
			seed[i] = static_cast<char>((tag * 37 + i * 13 + 1) & 0xFF);
		}
		const auto keys = Identity::fromMasterSeed(seed);
		ChatClientIdentity identity;
		identity.keys = *keys;
		identity.displayName = name;
		identity.storeKeyHex = QCryptographicHash::hash(
			seed + QByteArrayLiteral("-store"), QCryptographicHash::Sha256).toHex();
		return identity;
	};

	ChatClientSession clientA;
	ChatClientSession clientB;
	QTemporaryDir storeDirA;
	QTemporaryDir storeDirB;
	QVERIFY(storeDirA.isValid() && storeDirB.isValid());
	auto makeClientCfg = [&](const QString& storeDir) {
		ChatClientConfig cfg;
		cfg.serverHost = QStringLiteral("127.0.0.1");
		cfg.serverPort = roomHost.localPort();
		cfg.roomPassword = QStringLiteral("room-pass-secret-77");
		cfg.initialServiceId = QStringLiteral("chat-main");
		cfg.expectedServerPeerIdHex = QString::fromLatin1(roomHost.localPeerIdHex());
		cfg.storeDir = storeDir;
		cfg.tlsOptions.mode = TcpTlsMode::TlsRequired;
		cfg.tlsOptions.pinnedServerCertSha256 = roomHost.certificatePinSha256Hex().toLatin1();
		cfg.reconnectJitterRatio = 0.0;
		cfg.reconnectBaseDelayMs = 1000;
		cfg.reconnectMaxDelayMs = 2000;
		return cfg;
	};
	const auto cfgA = makeClientCfg(storeDirA.path());
	const auto cfgB = makeClientCfg(storeDirB.path());
	clientA.configure(cfgA);
	clientB.configure(cfgB);
	QVERIFY2(clientA.setIdentity(makeClientIdentity(301, QStringLiteral("ClientA")), &error),
		qPrintable(error));
	QVERIFY2(clientB.setIdentity(makeClientIdentity(302, QStringLiteral("ClientB")), &error),
		qPrintable(error));
	QVERIFY2(clientA.connectToServer(&error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(clientA.state(), ChatSessionState::Online, 20000);
	QVERIFY2(clientB.connectToServer(&error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(clientB.state(), ChatSessionState::Online, 20000);
	QTRY_COMPARE_WITH_TIMEOUT(roomHost.connectedClientCount(), 2, 5000);
	QVERIFY2(roomHost.addOrUpdateChatRoom(QStringLiteral("second-room"),
		QStringLiteral("Вторая комната"), true, &error), qPrintable(error));
	QCOMPARE(roomHost.roomsSummary().size(), 2);

	CollabDevToolsWidget devTools(host.get(), nullptr, nullptr, nullptr, nullptr, &roomHost);
	CollabAuditWidget auditWidget(host.get(), QString(), nullptr);
	auto* devTable = devTools.findChild<QTableWidget*>(QStringLiteral("CollabDevToolsEvents"));
	auto* auditTable = auditWidget.findChild<QTableWidget*>(QStringLiteral("CollabAuditTable"));
	QVERIFY(devTable && auditTable);
	QTRY_VERIFY_WITH_TIMEOUT(auditTable->rowCount() >= 3, 5000);

	auto countText = [](ChatClientSession& session, const QString& room,
		const QString& text) {
		QVector<ChatMessage> history;
		if (!session.store() || !session.store()->loadHistory(room, 0, &history, nullptr)) {
			return -1;
		}
		int count = 0;
		for (const auto& msg : history) {
			if (msg.text == text) {
				++count;
			}
		}
		return count;
	};

	const int devRowsBefore = devTable->rowCount();
	QVERIFY2(clientA.sendText(QStringLiteral("hello-from-A"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(countText(clientB, QStringLiteral("chat-main"),
		QStringLiteral("hello-from-A")), 1, 15000);
	QTRY_COMPARE_WITH_TIMEOUT(countText(clientA, QStringLiteral("chat-main"),
		QStringLiteral("hello-from-A")), 1, 15000);
	QTRY_COMPARE_WITH_TIMEOUT(clientA.pendingOutboxCount(), 0, 10000);
	QVERIFY2(clientB.sendText(QStringLiteral("hello-from-B"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(countText(clientA, QStringLiteral("chat-main"),
		QStringLiteral("hello-from-B")), 1, 15000);
	QTRY_VERIFY_WITH_TIMEOUT(devTable->rowCount() > devRowsBefore, 10000);

	QSet<QString> actions;
	for (const auto& entry : storagePtr->auditLog) {
		actions.insert(entry.action);
		QVERIFY(!entry.details.contains(QStringLiteral("room-pass-secret-77")));
	}
	QVERIFY(actions.contains(QStringLiteral("roomhost.start")));
	QVERIFY(actions.contains(QStringLiteral("roomhost.client.connect")));
	QVERIFY(actions.contains(QStringLiteral("roomhost.chat.join")));
	QVERIFY(actions.contains(QStringLiteral("roomhost.room.save")));
	QVERIFY(host->auditServer(200).size() >= 5);
	QVERIFY(!debugSpy.isEmpty());
	for (const auto& args : debugSpy) {
		const auto event = qvariant_cast<CollabDebugEvent>(args.at(0));
		QVERIFY(!event.payload.contains(QByteArrayLiteral("room-pass-secret-77")));
	}
	QVERIFY(!auditSpy.isEmpty());

	const QByteArray firstServerPeerId = roomHost.localPeerIdHex();
	clientA.logout();
	clientB.logout();
	QTRY_COMPARE_WITH_TIMEOUT(roomHost.connectedClientCount(), 0, 5000);
	roomHost.stop();
	QVERIFY(!roomHost.isRunning());
	QCOMPARE(roomHost.localPort(), quint16(0));

	QVERIFY2(roomHost.start(serverCfg, &error), qPrintable(error));
	QCOMPARE(roomHost.localPeerIdHex(), firstServerPeerId);
	QCOMPARE(roomHost.certificatePinSha256Hex().size(), 64);

	ChatClientSession clientAfter;
	clientAfter.configure(makeClientCfg(storeDirA.path()));
	QVERIFY2(clientAfter.setIdentity(makeClientIdentity(301, QStringLiteral("ClientA")), &error),
		qPrintable(error));
	QVERIFY2(clientAfter.connectToServer(&error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(clientAfter.state(), ChatSessionState::Online, 20000);
	QTRY_COMPARE_WITH_TIMEOUT(countText(clientAfter, QStringLiteral("chat-main"),
		QStringLiteral("hello-from-A")), 1, 10000);
	QTRY_COMPARE_WITH_TIMEOUT(countText(clientAfter, QStringLiteral("chat-main"),
		QStringLiteral("hello-from-B")), 1, 10000);
	clientAfter.logout();
	roomHost.stop();
}

void TestCollabNetwork::testNetwork_GnsServiceDiscoveryAndNearbyList() {
#if defined(REDCOMPLEX_WITH_GNS)
	// Реальные GNS-транспорты, но НЕ дефолтный порт маяков? Используем штатный 48610.
	const auto aKeys = Identity::fromMasterSeed(QByteArray(32, char(91))).value();
	const auto bKeys = Identity::fromMasterSeed(QByteArray(32, char(92))).value();
	// Не используем makeNet с context variable — startTransport читает globalContext сервиса!
	// Создаём контексты и передаём в конструктор сервиса явно.
	auto ctxA = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("ctxA"), nullptr);
	ctxA->setVariable(QStringLiteral("collab.discovery"), true);
	auto ctxB = std::make_shared<CommandContext>(nullptr, nullptr, QStringLiteral("ctxB"), nullptr);
	ctxB->setVariable(QStringLiteral("collab.discovery"), false);

	auto factoryFor = [](bool announce) {
		return [announce]() -> std::unique_ptr<IPeerTransport> {
			return std::make_unique<GnsPeerTransport>();
		};
	};
	auto configFor = [](const IdentityKeys& keys) {
		return [keys](TransportConfig& cfg, QString*) {
			cfg.appId = QByteArrayLiteral("redcomplex.tools");
			cfg.displayName = QStringLiteral("GnsNode");
			cfg.identity = Identity::createCard(keys, QStringLiteral("GnsNode"));
			auto k = keys;
			cfg.signTranscript = [k](const QByteArray& t) { return Identity::sign(k, t); };
			cfg.features = CollabDefaults::defaultCollabFeatures();
			cfg.channels = CollabDefaults::defaultChannelSpecs();
			cfg.lanDiscovery = true;
			cfg.discoveryAnnounce = true;
			cfg.discoveryIntervalMs = 200;
			cfg.discoveryTimeoutMs = 3000;
			return true;
		};
	};
	// Упрощаем: одна фабрика конфига, а discovery берётся из globalContext сервиса (startTransport).
	CollabNetworkService svcA(ctxA, factoryFor(true), configFor(aKeys),
		std::make_shared<IdentityCollabCrypto>(aKeys), nullptr);
	CollabNetworkService svcB(ctxB, factoryFor(false), configFor(bKeys),
		std::make_shared<IdentityCollabCrypto>(bKeys), nullptr);

	QString err;
	QVERIFY2(svcA.setEnabled(true, &err), qPrintable(err));
	QVERIFY2(svcB.setEnabled(true, &err), qPrintable(err));
	qInfo() << "svcA running=" << svcA.isRunning() << "port=" << svcA.localPort()
		<< "transportKind=" << svcA.transportKind() << "B discEnabled=" << svcB.isDiscoveryEnabled();

	const bool bSeesA = QTest::qWaitFor([&] {
		for (const auto& p : svcB.discoveredPeers()) {
			if (p.id == svcA.localPeerId()) return true;
		}
		return false;
	}, 8000);
	qInfo() << "B discovered count=" << svcB.discoveredPeers().size()
		<< "B sees A=" << bSeesA << "A discovered count=" << svcA.discoveredPeers().size();

	CollabNetworkWidget widget(&svcB, nullptr);
	auto* peersList = widget.findChildren<QListWidget*>().value(0);
	QVERIFY(peersList != nullptr);
	widget.refresh();
	QStringList texts;
	for (int i = 0; i < peersList->count(); ++i) texts.append(peersList->item(i)->text());
	qInfo() << "Nearby list items:" << texts;

	QVERIFY2(bSeesA, qPrintable(QStringLiteral("B should discover A over GNS LAN beacons; widget list=%1").arg(texts.join("|"))));

	// Подключаемся к найденному пиру B -> A: соединение должно попасть в список «Рядом».
	PeerInfo foundA;
	for (const auto& p : svcB.discoveredPeers()) {
		if (p.id == svcA.localPeerId()) foundA = p;
	}
	QVERIFY(!foundA.id.isEmpty());
	QVERIFY2(svcB.connectTo(foundA.address, foundA.port, QString(), &err), qPrintable(err));
	QVERIFY2(QTest::qWaitFor([&] { return !svcB.peers().isEmpty() && !svcA.peers().isEmpty(); }, 10000),
		qPrintable(QStringLiteral("GNS peers failed to connect; B err=%1").arg(err)));
	widget.refresh();
	texts.clear();
	for (int i = 0; i < peersList->count(); ++i) texts.append(peersList->item(i)->text());
	qInfo() << "Nearby list after connect:" << texts;
	QVERIFY(!svcB.peers().isEmpty());
	svcB.setEnabled(false, nullptr);
	svcA.setEnabled(false, nullptr);
#endif
}

void TestCollabNetwork::testRoomHost_LobbyGuestApproveAndPerServiceAcl() {
	QStandardPaths::setTestModeEnabled(true);
	LoopbackNetwork network;
	TestController controller;
	auto netService = makeService(controller, network, 221,
		QStringLiteral("LobbyOwner"), false, false);
	QVERIFY(netService);
	auto storage = std::make_unique<MemoryStorage>();
	MemoryStorage* storagePtr = storage.get();
	auto host = std::make_unique<CollabHostService>(netService.get(), nullptr,
		std::move(storage));

	QString error;
	auto makeChatSvc = [](const QString& id, const QString& name) {
		ServiceDescriptor desc;
		desc.id = id;
		desc.name = name;
		desc.kind = QStringLiteral("document-room");
		desc.enabled = true;
		desc.owner = QStringLiteral("user:node-owner-hash");
		desc.authority.owner = desc.owner;
		desc.trustMode = ServiceTrustMode::Open;
		desc.document.id = id + QStringLiteral("-chat");
		desc.document.documentClass = QStringLiteral("collab-chat");
		desc.document.title = name;
		desc.document.storageKind = QStringLiteral("buffer");
		desc.document.storageRef = QStringLiteral("room:") + id;
		return desc;
	};
	QVERIFY2(host->createService(makeChatSvc(QStringLiteral("chat-alpha"),
		QStringLiteral("Чат Альфа")), &error), qPrintable(error));
	QVERIFY2(host->createService(makeChatSvc(QStringLiteral("chat-private"),
		QStringLiteral("Закрытый чат")), &error), qPrintable(error));
	auto boardDesc = makeServiceDescriptor(QStringLiteral("board-beta"),
		QStringLiteral("user:node-owner-hash"), true);
	QVERIFY2(host->createService(boardDesc, &error), qPrintable(error));
	for (const QString& key : { QStringLiteral("chat.read"), QStringLiteral("chat.send") }) {
		AccessRule deny;
		deny.subject = QStringLiteral("all");
		deny.scope = QStringLiteral("service");
		deny.key = key;
		deny.value = QStringLiteral("deny");
		QVERIFY2(host->setAccessRule(QStringLiteral("chat-private"), deny, &error),
			qPrintable(error));
	}

	CollabRoomHostService roomHost(nullptr, host.get(), nullptr);
	QTemporaryDir serverDir;
	QVERIFY(serverDir.isValid());
	CollabRoomHostConfig serverCfg;
	serverCfg.dataDir = serverDir.path();
	serverCfg.bindAddress = QStringLiteral("127.0.0.1");
	serverCfg.port = 0;
	serverCfg.insecurePlainTcp = false;
	serverCfg.roomPassword = QStringLiteral("net-key-42");
	// defaultRoomId и lobbyApprovalRequired не меняем — проверяем настройки по умолчанию!
	QVERIFY2(roomHost.start(serverCfg, &error), qPrintable(error));

	bool hasGuestRoom = false;
	bool hasAlpha = false;
	for (const auto& room : roomHost.roomsSummary()) {
		if (room.id == QLatin1String("guest-lobby")) hasGuestRoom = true;
		if (room.id == QLatin1String("chat-alpha")) hasAlpha = true;
		QVERIFY(room.id != QLatin1String("board-beta"));
		QVERIFY(room.id != QLatin1String("chat-main"));
	}
	QVERIFY(hasGuestRoom && hasAlpha);

	const auto guestKeys = Identity::fromMasterSeed(QByteArray(32, char(44))).value();
	ChatClientIdentity guestIdentity;
	guestIdentity.keys = guestKeys;
	guestIdentity.displayName = QStringLiteral("FirstTimeGuest");
	guestIdentity.storeKeyHex = QCryptographicHash::hash(
		QByteArrayLiteral("guest-store-key"), QCryptographicHash::Sha256).toHex();

	QTemporaryDir storeDir;
	QVERIFY(storeDir.isValid());
	auto makeClientCfg = [&](const QString& dir) {
		ChatClientConfig cfg;
		cfg.serverHost = QStringLiteral("127.0.0.1");
		cfg.serverPort = roomHost.localPort();
		cfg.roomPassword = QStringLiteral("net-key-42");
		cfg.initialServiceId.clear();
		cfg.expectedServerPeerIdHex.clear(); // достаточно адреса и ключа сети + pin сертификата
		cfg.storeDir = dir;
		cfg.tlsOptions.mode = TcpTlsMode::TlsRequired;
		cfg.tlsOptions.pinnedServerCertSha256 = roomHost.certificatePinSha256Hex().toLatin1();
		cfg.reconnectJitterRatio = 0.0;
		cfg.reconnectBaseDelayMs = 1000;
		cfg.reconnectMaxDelayMs = 2000;
		return cfg;
	};

	ChatClientSession guest;
	guest.configure(makeClientCfg(storeDir.path()));
	QVERIFY2(guest.setIdentity(guestIdentity, &error), qPrintable(error));
	QVERIFY2(guest.connectToServer(&error), qPrintable(error));
	// Гость автоматически попадает в гостевую комнату и видит в каталоге только её.
	QTRY_COMPARE_WITH_TIMEOUT(guest.activeServiceId(), QStringLiteral("guest-lobby"), 20000);
	QTRY_COMPARE_WITH_TIMEOUT(guest.state(), ChatSessionState::Online, 15000);
	QVERIFY(!guest.isLobbyApproved());
	QCOMPARE(guest.availableRooms().size(), 1);
	QCOMPARE(guest.availableRooms().first().serviceId, QStringLiteral("guest-lobby"));

	// В гостевой комнате гость реально может переписываться (с историей и ACK).
	QVERIFY2(guest.sendText(QStringLiteral("привет из гостевой"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(guest.pendingOutboxCount(), 0, 10000);

	// В обход гостевой войти в сервисный чат до одобрения нельзя, но сокет не рвётся.
	QVERIFY(guest.openRoom(QStringLiteral("chat-alpha")));
	QTRY_VERIFY_WITH_TIMEOUT(guest.state() == ChatSessionState::Online
		&& guest.activeServiceId() != QLatin1String("chat-alpha"), 10000);
	QVERIFY(!guest.isLobbyApproved());
	QCOMPARE(roomHost.pendingLobbyGuests().size(), 1);
	const QString peerHex = roomHost.pendingLobbyGuests().first().peerIdHex;

	// Не-модератор/не-админ не может одобрить гостя.
	QVERIFY(!roomHost.approveLobbyGuest(peerHex, QStringLiteral("user:stranger"), &error));
	QVERIFY(!error.isEmpty());
	QVERIFY(!guest.isLobbyApproved());

	// Одобрение сервером (владелец/админ машины сервера): клиент получает лобби-каталог по ACL.
	QVERIFY2(roomHost.approveLobbyGuest(peerHex, QString(), &error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(guest.isLobbyApproved(), 10000);
	QTRY_COMPARE_WITH_TIMEOUT(guest.activeServiceId(), QString(), 10000);
	QTRY_COMPARE_WITH_TIMEOUT(guest.state(), ChatSessionState::Online, 10000);

	auto roomIds = [&guest]() {
		QStringList ids;
		for (const auto& info : guest.availableRooms()) ids.append(info.serviceId);
		return ids;
	};
	QTRY_VERIFY_WITH_TIMEOUT(roomIds().contains(QStringLiteral("chat-alpha")), 5000);
	QVERIFY(!roomIds().contains(QStringLiteral("chat-private")));
	QVERIFY(!roomIds().contains(QStringLiteral("guest-lobby")));
	QVERIFY(!roomIds().contains(QStringLiteral("board-beta")));

	QVERIFY(guest.openRoom(QStringLiteral("chat-alpha")));
	QTRY_COMPARE_WITH_TIMEOUT(guest.activeServiceId(), QStringLiteral("chat-alpha"), 5000);
	QTRY_COMPARE_WITH_TIMEOUT(guest.state(), ChatSessionState::Online, 10000);
	QVERIFY(guest.canSendInActiveRoom());
	QVERIFY2(guest.sendText(QStringLiteral("сообщение после лобби"), &error), qPrintable(error));
	QTRY_COMPARE_WITH_TIMEOUT(guest.pendingOutboxCount(), 0, 10000);

	// Право chat.read = deny на конкретный сервис не обходится после одобрения в лобби.
	QVERIFY(guest.openRoom(QStringLiteral("chat-private")));
	QTRY_VERIFY_WITH_TIMEOUT(guest.state() == ChatSessionState::Online
		&& guest.activeServiceId() != QLatin1String("chat-private"), 10000);

	// Персистентность одобрения и истории через перезапуск сервера.
	guest.logout();
	QTRY_COMPARE_WITH_TIMEOUT(roomHost.connectedClientCount(), 0, 5000);
	roomHost.stop();

	QFile keyFile(QDir(serverDir.path()).filePath(QStringLiteral("db.key")));
	QVERIFY(keyFile.open(QIODevice::ReadOnly));
	const QString dbKeyHex = QString::fromUtf8(keyFile.readAll().trimmed());
	SqlCipherRoomStore verifyStore;
	QVERIFY2(verifyStore.open(QDir(serverDir.path()).filePath(QStringLiteral("room.db")),
		dbKeyHex, &error), qPrintable(error));
	QVERIFY(verifyStore.saveRole(QStringLiteral("chat-alpha"), QStringLiteral("user:temp"), QStringLiteral("member"), &error));
	QVERIFY(verifyStore.removeRole(QStringLiteral("chat-alpha"), QStringLiteral("user:temp"), &error));
	QHash<QString, QString> savedRoles;
	QVERIFY(verifyStore.loadRoles(QStringLiteral("chat-alpha"), &savedRoles, &error));
	QVERIFY(!savedRoles.contains(QStringLiteral("user:temp")));
	ChatSyncStorePage persistedPage;
	QVERIFY(verifyStore.loadChatPage(QStringLiteral("guest-lobby"), 0, 50, &persistedPage, &error));
	QCOMPARE(persistedPage.messages.size(), 1);
	QVERIFY(verifyStore.loadChatPage(QStringLiteral("chat-alpha"), 0, 50, &persistedPage, &error));
	QCOMPARE(persistedPage.messages.size(), 1);
	verifyStore.close();

	QVERIFY2(roomHost.start(serverCfg, &error), qPrintable(error));
	ChatClientSession guestAfterRestart;
	guestAfterRestart.configure(makeClientCfg(storeDir.path()));
	QVERIFY2(guestAfterRestart.setIdentity(guestIdentity, &error), qPrintable(error));
	QVERIFY2(guestAfterRestart.connectToServer(&error), qPrintable(error));
	QTRY_VERIFY_WITH_TIMEOUT(guestAfterRestart.isLobbyApproved(), 20000);
	QTRY_COMPARE_WITH_TIMEOUT(guestAfterRestart.state(), ChatSessionState::Online, 10000);
	auto idsAfter = [&guestAfterRestart]() {
		QStringList ids;
		for (const auto& info : guestAfterRestart.availableRooms()) ids.append(info.serviceId);
		return ids;
	};
	QTRY_VERIFY_WITH_TIMEOUT(idsAfter().contains(QStringLiteral("chat-alpha")), 5000);
	QVERIFY(!idsAfter().contains(QStringLiteral("guest-lobby")));
	guestAfterRestart.logout();
	roomHost.stop();
}

void TestCollabNetwork::testRoomHost_NetworkWidgetTabLayoutAndControls() {
	QStandardPaths::setTestModeEnabled(true);
	LoopbackNetwork network;
	TestController controller;
	auto service = makeService(controller, network, 212,
		QStringLiteral("RoomHostUi"), false, false);
	QVERIFY(service);

	CollabRoomHostService roomHost(nullptr, nullptr, nullptr);
	CollabNetworkWidget widget(service.get(), nullptr, nullptr, &roomHost);

	const char* requiredNames[] = {
		"CollabNetworkEnabledToggle", "CollabNetworkDiscoveryCheck",
		"CollabNetworkTransport", "CollabNetworkAddressEdit",
		"CollabNetworkConnectAddress", "CollabNetworkNatGroup", "CollabNetworkNatMode",
		"CollabNetworkNatStatus", "CollabNetworkManualCode",
		"CollabManualExternalAddress", "CollabManualExternalApply",
		"CollabNetworkNatCopyEndpoint", "CollabNetworkNatRefresh",
		"CollabNetworkTcpModeInfo", "CollabNetworkDevTools",
		"CollabNetworkSectionsGroup", "CollabNetworkModeTabs",
		"CollabRoomHostToggleButton", "CollabRoomHostStatusLabel",
		"CollabRoomHostPortSpin", "CollabRoomHostBindEdit", "CollabRoomHostTlsModeCombo",
		"CollabRoomHostCertEdit", "CollabRoomHostKeyEdit", "CollabRoomHostPasswordEdit",
		"CollabRoomHostInsecureLabel", "CollabRoomHostEndpointLabel",
		"CollabRoomHostBindScopeLabel", "CollabRoomHostPeerIdLabel",
		"CollabRoomHostCertPinLabel", "CollabRoomHostRoomsList",
		"CollabRoomHostNewRoomIdEdit", "CollabRoomHostNewRoomNameEdit",
		"CollabRoomHostOpenAccessCheck", "CollabRoomHostAddRoomButton",
		"CollabRoomHostRemoveRoomButton", "CollabRoomHostGuestsList",
		"CollabRoomHostApproveGuestButton", "CollabRoomHostDenyGuestButton",
		"CollabRoomHostLogView", "CollabGnsGuestsList",
		"CollabGnsGuestChatButton", "CollabGnsGuestApproveButton",
		"CollabGnsGuestDenyButton", "CollabGnsScrollArea"
	};
	for (const char* name : requiredNames) {
		QVERIFY2(widget.findChild<QWidget*>(QString::fromLatin1(name)) != nullptr, name);
	}
	// Внутри вкладки TCP/TLS Room своих кнопок Аудит/DevTools больше нет — они общие снизу.
	QVERIFY(widget.findChild<QWidget*>(QStringLiteral("CollabRoomHostOpenAuditButton")) == nullptr);
	QVERIFY(widget.findChild<QWidget*>(QStringLiteral("CollabRoomHostOpenDevToolsButton")) == nullptr);

	auto* enabledToggle = widget.findChild<QToolButton*>(QStringLiteral("CollabNetworkEnabledToggle"));
	auto* toggleButton = widget.findChild<QToolButton*>(QStringLiteral("CollabRoomHostToggleButton"));
	QVERIFY(enabledToggle && enabledToggle->isCheckable());
	QVERIFY(toggleButton && toggleButton->isCheckable());

	auto* outerTabs = widget.findChild<QTabWidget*>();
	QVERIFY(outerTabs != nullptr);
	QCOMPARE(outerTabs->tabText(0), QStringLiteral("Сеть"));
	QCOMPARE(outerTabs->tabText(1), QStringLiteral("Рядом"));
	QCOMPARE(outerTabs->count(), 2);

	auto* modeTabs = widget.findChild<QTabWidget*>(QStringLiteral("CollabNetworkModeTabs"));
	QVERIFY(modeTabs != nullptr);
	QCOMPARE(modeTabs->count(), 2);
	QCOMPARE(modeTabs->tabText(0), QStringLiteral("GNS Node"));
	QCOMPARE(modeTabs->tabText(1), QStringLiteral("TCP/TLS Room"));
	QVERIFY(widget.minimumSizeHint().width() < 700);

	auto* sectionsGroup = widget.findChild<QGroupBox*>(QStringLiteral("CollabNetworkSectionsGroup"));
	auto* networkPage = outerTabs->widget(0);
	QVERIFY(sectionsGroup && networkPage);
	QVERIFY(sectionsGroup->parentWidget() == networkPage);
	QVERIFY(modeTabs->parentWidget() == networkPage);

	auto* tlsCombo = widget.findChild<QComboBox*>(QStringLiteral("CollabRoomHostTlsModeCombo"));
	auto* insecureLabel = widget.findChild<QLabel*>(QStringLiteral("CollabRoomHostInsecureLabel"));
	QVERIFY(insecureLabel->isHidden());
	tlsCombo->setCurrentIndex(tlsCombo->findData(QStringLiteral("plain")));
	QVERIFY(!insecureLabel->isHidden());
	tlsCombo->setCurrentIndex(tlsCombo->findData(QStringLiteral("tls")));
	QVERIFY(insecureLabel->isHidden());

	auto* bindEdit = widget.findChild<QLineEdit*>(QStringLiteral("CollabRoomHostBindEdit"));
	auto* portSpin = widget.findChild<QSpinBox*>(QStringLiteral("CollabRoomHostPortSpin"));
	auto* pinLabel = widget.findChild<QLabel*>(QStringLiteral("CollabRoomHostCertPinLabel"));
	auto* peerIdLabel = widget.findChild<QLabel*>(QStringLiteral("CollabRoomHostPeerIdLabel"));
	auto* endpointLabel = widget.findChild<QLabel*>(QStringLiteral("CollabRoomHostEndpointLabel"));
	QVERIFY(bindEdit && portSpin && pinLabel && peerIdLabel && endpointLabel);

	bindEdit->setText(QStringLiteral("127.0.0.1"));
	portSpin->setValue(0);
	widget.resize(900, 700);
	widget.show();
	QTest::qWait(30);

	// Общая группа «Разделы и отладка» находится ниже вложенных вкладок.
	QVERIFY(sectionsGroup->mapTo(networkPage, QPoint(0, 0)).y()
		>= modeTabs->mapTo(networkPage, QPoint(0, 0)).y() + modeTabs->height() - 4);

	const QStringList navNames = { QStringLiteral("Сервисы"), QStringLiteral("Лобби"),
		QStringLiteral("Гостевая комната") };
	QVector<QRect> rects;
	for (const QString& navName : navNames) {
		for (auto* button : widget.findChildren<QPushButton*>()) {
			if (button->accessibleName() == navName) {
				rects.append(QRect(button->mapTo(&widget, QPoint(0, 0)), button->size()));
			}
		}
	}
	QCOMPARE(rects.size(), 3);
	QVERIFY(rects.at(0).right() <= rects.at(1).left());
	QVERIFY(rects.at(1).right() <= rects.at(2).left());

	toggleButton->click();
	QTRY_VERIFY_WITH_TIMEOUT(roomHost.isRunning(), 10000);
	QVERIFY(toggleButton->isChecked());
	QCOMPARE(pinLabel->text(), roomHost.certificatePinSha256Hex());
	QCOMPARE(peerIdLabel->text(), QString::fromLatin1(roomHost.localPeerIdHex()));
	QVERIFY(endpointLabel->text().contains(QString::number(roomHost.localPort())));

	widget.findChild<QLineEdit*>(QStringLiteral("CollabRoomHostNewRoomIdEdit"))
		->setText(QStringLiteral("ui-room"));
	widget.findChild<QLineEdit*>(QStringLiteral("CollabRoomHostNewRoomNameEdit"))
		->setText(QStringLiteral("Комната UI"));
	widget.findChild<QPushButton*>(QStringLiteral("CollabRoomHostAddRoomButton"))->click();
	bool foundUiRoom = false;
	for (const auto& room : roomHost.roomsSummary()) {
		if (room.id == QLatin1String("ui-room")) {
			foundUiRoom = true;
		}
	}
	QVERIFY(foundUiRoom);

	// Удаляем созданную комнату кнопкой «Удалить выбранную».
	auto* roomsList = widget.findChild<QListWidget*>(QStringLiteral("CollabRoomHostRoomsList"));
	for (int i = 0; i < roomsList->count(); ++i) {
		if (roomsList->item(i)->data(Qt::UserRole).toString() == QLatin1String("ui-room")) {
			roomsList->setCurrentItem(roomsList->item(i));
			break;
		}
	}
	QTRY_VERIFY_WITH_TIMEOUT(
		widget.findChild<QPushButton*>(QStringLiteral("CollabRoomHostRemoveRoomButton"))->isEnabled(),
		2000);
	widget.findChild<QPushButton*>(QStringLiteral("CollabRoomHostRemoveRoomButton"))->click();
	bool removedUiRoom = true;
	for (const auto& room : roomHost.roomsSummary()) {
		if (room.id == QLatin1String("ui-room")) {
			removedUiRoom = false;
		}
	}
	QVERIFY(removedUiRoom);

	// Перезапуск на wildcard bind 0.0.0.0: UI перестаёт показывать предупреждение о LAN.
	toggleButton->click();
	QTRY_VERIFY_WITH_TIMEOUT(!roomHost.isRunning(), 10000);
	QVERIFY(!toggleButton->isChecked());
	bindEdit->setText(QStringLiteral("0.0.0.0"));
	toggleButton->click();
	QTRY_VERIFY_WITH_TIMEOUT(roomHost.isRunning(), 10000);
	auto* scopeLabel = widget.findChild<QLabel*>(QStringLiteral("CollabRoomHostBindScopeLabel"));
	QVERIFY(!scopeLabel->text().contains(QStringLiteral("НЕДОСТУПЕН")));
	toggleButton->click();
	QTRY_VERIFY_WITH_TIMEOUT(!roomHost.isRunning(), 10000);
}

void TestCollabNetwork::testServiceJoinCommandByAddressAndPeerHex() {
	LoopbackNetwork network;
	auto leader = makeAuthorityNode(network, 131, QStringLiteral("JoinCmdLeader"), false);
	auto guestNet = makeService(leader->controller, network, 132,
		QStringLiteral("JoinCmdGuestNet"), false, false);
	QVERIFY(guestNet);
	QString error;
	QVERIFY(leader->network->setEnabled(true, &error));
	QVERIFY(guestNet->setEnabled(true, &error));

	const QString serviceId = QStringLiteral("svc-join-cmd");
	ServiceDescriptor descriptor = makeServiceDescriptor(serviceId, QStringLiteral("user:owner"));
	QVERIFY2(setupAuthorityServiceOnHost(*leader, descriptor, { QStringLiteral("board.view") }, &error),
		qPrintable(error));

	NetworkCommandRegistry registry;
	NetworkCommandController cmdController(&registry);
	auto cmdHost = std::make_unique<CollabHostService>(guestNet.get(), nullptr,
		std::make_unique<MemoryStorage>());
	CollabHostService* host = cmdHost.get();
	registry.put(std::move(cmdHost));

	QVERIFY(guestNet->connectTo(QHostAddress::LocalHost,
		leader->network->localPort(), QString(), &error));
	QTRY_VERIFY_WITH_TIMEOUT(guestNet->peers().size() == 1, 5000);
	const PeerId leaderPeer = guestNet->peers().first().id;
	host->requestCatalog(leaderPeer);
	QTRY_VERIFY_WITH_TIMEOUT(host->remoteCatalog(leaderPeer).has_value()
		&& host->remoteCatalog(leaderPeer)->service(serviceId).has_value(), 5000);

	CollabServiceCommand command;
	auto runJoin = [&](const QString& key, const QString& value) {
		auto ctx = std::make_shared<CommandContext>(&cmdController,
			cmdController.globalContext(), QStringLiteral("test-join"));
		ctx->setVariable(QStringLiteral("action"), QStringLiteral("join"));
		ctx->setVariable(key, value);
		ctx->setVariable(QStringLiteral("service"), serviceId);
		ctx->setVariable(QStringLiteral("document"), QStringLiteral("board-1"));
		return command.execute(ctx);
	};

	// По peer с каноническим hex (не fromHex в 16 байт).
	QVERIFY(runJoin(QStringLiteral("peer"), QString::fromLatin1(leaderPeer)));
	QTRY_VERIFY_WITH_TIMEOUT(host->isServiceJoined(serviceId), 5000);
	QVERIFY(host->leaveService(serviceId));
	QVERIFY(!host->isServiceJoined(serviceId));

	// По address=<host:port> — команда сама находит сессию и каталог и входит.
	QVERIFY(runJoin(QStringLiteral("address"),
		QStringLiteral("127.0.0.1:%1").arg(leader->network->localPort())));
	QTRY_VERIFY_WITH_TIMEOUT(host->isServiceJoined(serviceId), 5000);
	QVERIFY(host->leaveService(serviceId));
}

namespace {

bool jsonObjectHasKeyRecursive(const QJsonValue& value, const QString& key) {
	if (value.isObject()) {
		const QJsonObject obj = value.toObject();
		if (obj.contains(key)) {
			return true;
		}
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			if (jsonObjectHasKeyRecursive(it.value(), key)) {
				return true;
			}
		}
	}
	else if (value.isArray()) {
		for (const auto& item : value.toArray()) {
			if (jsonObjectHasKeyRecursive(item, key)) {
				return true;
			}
		}
	}
	return false;
}

} // namespace

void TestCollabNetwork::testDiagnostics_CollabSummaryJsonAndMetrics() {
	MetricsService metrics;
	MetricsOptions metricsOptions;
	QVERIFY(metrics.start(metricsOptions));

	LoopbackNetwork network;
	auto a = makeAuthorityNode(network, 141, QStringLiteral("DiagLeader"), false, 32);
	QString error;
	QVERIFY(a->network->setEnabled(true, &error));
	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-diag"),
		QStringLiteral("user:owner-diag"));
	descriptor.name = QStringLiteral("Diag Board");
	QVERIFY2(setupAuthorityServiceOnHost(*a, descriptor,
		{ QStringLiteral("board.view"), QStringLiteral("board.card.content.read") }, &error), qPrintable(error));
	a->host->sendPresence(QStringLiteral("svc-diag"), QStringLiteral("board-1"), [] { CollabPresence p; p.boardCursor = QPointF(5, 6); p.visible = true; return p; }(), nullptr);

	// Ждём срабатывания периодического refreshMetricGauges (gauge метрик).
	QTRY_VERIFY_WITH_TIMEOUT(([&]() {
		bool hasFanoutGauge = false, hasNatGauge = false;
		for (const auto& p : metrics.snapshot().points) {
			if (p.name == QLatin1String("redcomplex.collab.fanout.relays")) hasFanoutGauge = true;
			if (p.name == QLatin1String("redcomplex.collab.nat.mapped")) hasNatGauge = true;
		}
		return hasFanoutGauge && hasNatGauge;
	})(), 5000);

	const QJsonObject summary = a->host->diagnosticSummary();
	QVERIFY(summary.contains(QStringLiteral("network"))
		&& summary.contains(QStringLiteral("nat"))
		&& summary.contains(QStringLiteral("services"))
		&& summary.contains(QStringLiteral("metrics")));
	const QJsonArray services = summary.value(QStringLiteral("services")).toArray();
	QCOMPARE(services.size(), 1);
	QVERIFY(services.first().toObject().contains(QStringLiteral("authority")));
	// Никакого содержимого карточек/сообщений, матриц прав, токенов или ключей в снимке.
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("text")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("content")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("payload")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("rules")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("policy")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("token")));
	QVERIFY(!jsonObjectHasKeyRecursive(summary, QStringLiteral("signature")));

	// Команда collab-diagnostics format=json выводит один компактный JSON через print(QString).
	NetworkCommandRegistry registry;
	NetworkCommandController cmdController(&registry);
	auto cmdNetwork = makeService(cmdController, network, 143, QStringLiteral("DiagCmdNet"), false, false);
	QVERIFY(cmdNetwork);
	CollabNetworkService* rawNet = cmdNetwork.get();
	auto cmdHost = std::make_unique<CollabHostService>(rawNet, nullptr,
		std::make_unique<MemoryStorage>());
	registry.put(std::move(cmdNetwork));
	registry.put(std::move(cmdHost));
	QVERIFY(rawNet->setEnabled(true, &error));

	CollabDiagnosticsCommand command;
	QVERIFY(command.help().contains(QStringLiteral("format=json")));
	auto ctx = std::make_shared<CommandContext>(&cmdController,
		cmdController.globalContext(), QStringLiteral("diag-json"));
	ctx->setVariable(QStringLiteral("format"), QStringLiteral("json"));
	QSignalSpy outputSpy(&cmdController, &CommandController::outputRequested);
	QVERIFY(command.execute(ctx));
	QTRY_VERIFY_WITH_TIMEOUT(outputSpy.count() >= 1, 3000);
	QString printed;
	for (int i = 0; i < outputSpy.count(); i++) {
		printed += outputSpy.at(i).at(0).toString();
	}
	printed = printed.trimmed();
	const auto doc = QJsonDocument::fromJson(printed.toUtf8());
	QVERIFY2(doc.isObject(), qPrintable(printed.left(300)));
	QVERIFY(doc.object().contains(QStringLiteral("network")));
	QVERIFY(doc.object().contains(QStringLiteral("metrics")));

	// Табличный формат по умолчанию тоже продолжает работать.
	auto ctxTable = std::make_shared<CommandContext>(&cmdController,
		cmdController.globalContext(), QStringLiteral("diag-table"));
	QVERIFY(command.execute(ctxTable));

	metrics.stop();
}

void TestCollabNetwork::testPresence_Load16NodesLiveLoopback() {
	MetricsService metrics;
	MetricsOptions metricsOptions;
	QVERIFY(metrics.start(metricsOptions));

	LoopbackNetwork network;
	auto leader = makeAuthorityNode(network, 151, QStringLiteral("LoadLeader"), false, 64);
	QString error;
	QVERIFY(leader->network->setEnabled(true, &error));
	ServiceDescriptor descriptor = makeServiceDescriptor(QStringLiteral("svc-load"),
		QStringLiteral("user:owner-load"));
	descriptor.maxParticipants = 64;
	QVERIFY2(setupAuthorityServiceOnHost(*leader, descriptor, { QStringLiteral("board.view") }, &error),
		qPrintable(error));
	leader->controller.globalContext()->setVariable(QStringLiteral("collab.presence.aoi"), false);

	constexpr int kClients = 16;
	std::vector<std::unique_ptr<AuthorityTestNode>> clients;
	for (int i = 0; i < kClients; i++) {
		auto node = makeAuthorityNode(network, static_cast<quint8>(160 + i),
			QStringLiteral("LoadClient%1").arg(i), false, 64);
		node->controller.globalContext()->setVariable(QStringLiteral("collab.presence.aoi"), false);
		QVERIFY(node->network->setEnabled(true, &error));
		clients.push_back(std::move(node));
	}
	for (int i = 0; i < kClients; i++) {
		QVERIFY2(connectGuestToLeader(*clients.at(i), *leader, QStringLiteral("svc-load"),
			QStringLiteral("board-1"), &error), qPrintable(error));
	}
	QTRY_COMPARE_WITH_TIMEOUT(leader->network->peers().size(), kClients, 10000);

	// Реальные QTimer по 10 Гц (~100 мс) на 16 клиентов — тест проверяет event loop и очереди.
	QVector<QPointer<QTimer>> timers;
	for (int i = 0; i < kClients; i++) {
		auto* timer = new QTimer(clients.at(i)->host.get());
		timer->setInterval(100);
		auto* host = clients.at(i)->host.get();
		QObject::connect(timer, &QTimer::timeout, host, [this, host, i]() {
			Q_UNUSED(this);
			CollabPresence p;
			p.boardCursor = QPointF(10.0 * i, 20.0 + i);
			p.visible = true;
			QString err;
			host->sendPresence(QStringLiteral("svc-load"), QStringLiteral("board-1"), p, &err);
		});
		timer->start();
		timers.append(timer);
	}

	const bool delivered = [&]() {
		QElapsedTimer timer;
		timer.start();
		while (timer.elapsed() < 12000) {
			QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
			int reached = 0;
			for (int i = 0; i < kClients; i++) {
				if (clients.at(i)->host->presence(QStringLiteral("svc-load"),
					QStringLiteral("board-1")).size() >= 10) {
					reached++;
				}
			}
			if (reached >= 12 && leader->host->presence(QStringLiteral("svc-load"),
				QStringLiteral("board-1")).size() >= kClients) {
				return true;
			}
			QTest::qWait(50);
		}
		return false;
	}();
	for (const auto& t : timers) {
		if (t) t->stop();
	}
if (!delivered) {
		QStringList sizes;
		for (int i = 0; i < kClients; i++) sizes << QString::number(clients.at(i)->host->presence(QStringLiteral("svc-load"), QStringLiteral("board-1")).size());
		qWarning().noquote() << "LOAD_FAIL leader=" << leader->host->presence(QStringLiteral("svc-load"), QStringLiteral("board-1")).size() << "clients=" << sizes.join(QLatin1Char(','));
	}
	QVERIFY(delivered);
	QTRY_VERIFY_WITH_TIMEOUT(leader->host->presence(QStringLiteral("svc-load"),
		QStringLiteral("board-1")).size() >= kClients, 5000);

	qint64 presenceMessages = 0;
	qint64 droppedFirst = 0;
	for (const auto& p : metrics.snapshot().points) {
		if (p.name == QLatin1String("redcomplex.collab.presence.messages")) presenceMessages = p.intValue;
		if (p.name == QLatin1String("redcomplex.collab.presence.dropped")) droppedFirst = p.intValue;
	}
	QVERIFY(presenceMessages > 0);
	QTest::qWait(200);
	for (const auto& p : metrics.snapshot().points) {
		if (p.name == QLatin1String("redcomplex.collab.presence.dropped")) {
			QVERIFY(p.intValue >= droppedFirst);
		}
	}

	// Отключение двух узлов удаляет их курсоры у ведущего через peerDisconnected.
	const int beforeDisconnect = leader->host->presence(QStringLiteral("svc-load"),
		QStringLiteral("board-1")).size();
	QVERIFY(clients.at(0)->network->setEnabled(false, &error));
	QVERIFY(clients.at(1)->network->setEnabled(false, &error));
	QTRY_VERIFY_WITH_TIMEOUT(leader->host->presence(QStringLiteral("svc-load"),
		QStringLiteral("board-1")).size() <= beforeDisconnect - 2, 5000);

	metrics.stop();
}

QTEST_MAIN(TestCollabNetwork)

#include "test_collab_network.moc"
