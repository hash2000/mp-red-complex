#include "Executable/RedComplexLauncher/services.h"
#include "Libs/EngineAbstractions/services/i_services_factory.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/Resources/resources.h"

// FetchApiModule
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"

// SystemRouter
#include "Content/SystemRouter/services/system_router_document_state_clipboard.h"
#include "Content/SystemRouter/services/system_router_service.h"

// IDocumentStateClipboard — интерфейс Engine, реализуется модулем SystemRouter.
#include "Libs/EngineAbstractions/scripting/documents/i_document_state_clipboard.h"

// DatabasesService
#include "Content/DatabaseModule/services/database_backup_service.h"
#include "Content/DatabaseModule/services/databases_service.h"

// CollabModule
#include "Content/CollabModule/services/board_recent_files_service.h"

// DocumentsModule
#include "Content/DocumentsModule/services/document_sessions_service.h"
#include "Content/DocumentsModule/services/document_tags_service.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_sessions.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"

// DiagnosticsModule
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include <QPointer>

// DirectoryExplorerModule
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

// UsersModule
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/data_providers/users_registry/users_registry_data_provider_db.h"

// CollabModule
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"
#if defined(REDCOMPLEX_WITH_GNS)
#include "Libs/Net/gns/gns_peer_transport.h"
#endif
#include "Content/CollabModule/services/users_collab_crypto.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/storage/collab_storage.h"
#include "Content/CollabModule/storage/collab_media_store.h"

// LanguageService
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/TextEditorModule/services/block_link_registry.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"

// Кеш текстовых буферов: интерфейс Engine, реализуется TextEditorModule.
#include "Libs/EngineAbstractions/scripting/i_text_buffer_storage.h"

#include <mutex>
#include <utility>

namespace {
class ServicesFactory : public ServicesRegistry, public IServicesFactory {
public:
	~ServicesFactory() = default;
	ServicesFactory(Resources* res, std::shared_ptr<CommandContext> context)
		// Data Providers
		: resources(res)
		, globalContext(std::move(context))
		, usersRegistryDataProvider([this] {	return std::make_unique<UsersRegistryDataProviderDb>(databases()); })
	{}

private:
	Resources* resources;
	std::shared_ptr<CommandContext> globalContext;

private:
	// Data Providers (остаются для обратной совместимости и writer'ов)
	LazyPtr<IUsersRegistryDataProvider> usersRegistryDataProvider;

	/// DatabasesService принадлежит реестру: документы и команды получают его
	/// через services()->get<DatabasesService>().
	DatabasesService* databases() {
		return get<DatabasesService>();
	}

public:
	void registerServices() {

		registerFactory<DatabasesService>([this] {
			return std::make_unique<DatabasesService>(resources, globalContext);
		});

		// Резервное копирование файлов баз: использует DatabasesService для
		// открытия/закрытия соединений и проверки копий.
		registerFactory<DatabaseBackupService>([this] {
			return std::make_unique<DatabaseBackupService>(
				resources,
				globalContext,
				databases());
		});

		// Список недавних досок живёт в базе по умолчанию типа board.
		registerFactory<BoardRecentFilesService>([this] {
			return std::make_unique<BoardRecentFilesService>(
				databases());
		});

		registerFactory<UsersService>([this] {
			return std::make_unique<UsersService>(
				resources,
				databases(),
				usersRegistryDataProvider.get());
		});

		registerFactory<CollabNetworkService>([this] {
			auto* users = get<UsersService>();
			const QPointer<UsersService> usersGuard(users);
			auto context = globalContext;
			// Транспорт, TransportConfig и E2E собираются здесь, в точке композиции:
			// сам CollabNetworkService не знает ни о UsersModule, ни о профилях.
			auto transportFactory = [context]() -> std::unique_ptr<IPeerTransport> {
				QString kind = CollabNetworkService::defaultTransportKind();
				if (context) {
					kind = context->variable(
						QString::fromLatin1(SystemOptions::kCollabTransport), kind)
						.toString().trimmed().toLower();
				}
				if (kind == QLatin1String("tcp")) {
					return std::make_unique<TcpPeerTransport>(false);
				}
#if defined(REDCOMPLEX_WITH_GNS)
				return std::make_unique<GnsPeerTransport>();
#else
				return std::make_unique<TcpPeerTransport>(false);
#endif
			};
			auto configFactory = [usersGuard, context](TransportConfig& config,
				QString* error) -> bool {
				auto* u = usersGuard.data();
				if (!u || !u->isAuthenticated() || u->currentUserHash().isEmpty()
					|| !u->identityCard()) {
					if (error) {
						*error = QStringLiteral(
							"Сетевой режим доступен только в профиле пользователя; "
							"профиль default и анонимный запуск запрещены.");
					}
					return false;
				}
				config = TransportConfig{};
				config.appId = QByteArrayLiteral("redcomplex.tools");
				config.displayName = u->currentDisplayName();
				config.features = CollabDefaults::defaultCollabFeatures();
				config.channels = CollabDefaults::defaultChannelSpecs();
				if (const auto card = u->identityCard()) {
					config.identity = *card;
					QPointer<UsersService> guard(u);
					config.signTranscript = [guard](const QByteArray& transcript) {
						return guard ? guard->signMessage(transcript) : QByteArray();
					};
				}
				config.capabilities.insert(QStringLiteral("collab.server"),
					context ? context->variable(QStringLiteral("collab.server"), false)
						.toBool() : false);
				config.discoveryAnnounce = true;
				return true;
			};
			return std::make_unique<CollabNetworkService>(globalContext,
				transportFactory, configFactory,
				std::make_shared<UsersCollabCrypto>(users), nullptr);
		});

		registerFactory<CollabService>([this] {
			return std::make_unique<CollabService>(
				get<UsersService>(), get<CollabNetworkService>());
		});

		registerFactory<CollabMediaStore>([this] {
			return std::make_unique<CollabMediaStore>(databases(), globalContext);
		});

		registerFactory<StickerPackService>([this] {
			return std::make_unique<StickerPackService>(databases(),
				get<CollabMediaStore>());
		});

		registerFactory<CollabHostService>([this] {
			auto host = std::make_unique<CollabHostService>(
				get<CollabNetworkService>(), get<UsersService>(),
				std::make_unique<CollabStorage>(databases()),
				get<CollabNamesService>(), databases());
			host->setMediaStore(get<CollabMediaStore>());
		host->setStickerPackService(get<StickerPackService>());
		if (auto* diag = get<DiagnosticsService>()) {
			const QPointer<CollabHostService> guard = host.get();
			QObject::connect(host.get(), &QObject::destroyed, diag, [diag]() {
				diag->unregisterBundleContributor(QStringLiteral("collab"));
			});
			diag->registerBundleContributor(QStringLiteral("collab"),
				[guard]() -> QJsonObject {
					return guard ? guard->diagnosticSummary() : QJsonObject();
				});
		}
		return host;

		});

		// Встроенный сервер комнат (TCP/TLS) для документа «Сеть»: живёт в
		// ServicesRegistry, не открывает сеть до явного start() и переживает
		// закрытие вкладки. Родитель QObject не назначается — владелец реестр.
		registerFactory<CollabRoomHostService>([this] {
			return std::make_unique<CollabRoomHostService>(
				resources, get<CollabHostService>(), nullptr);
		});

		registerFactory<CollabNamesService>([this] {
			return std::make_unique<CollabNamesService>(
				std::make_unique<CollabStorage>(databases()));
		});

		registerFactory<UsersRegistryService>([this] {
			return std::make_unique<UsersRegistryService>(
				resources,
				usersRegistryDataProvider.get(),
				globalContext);
		});

		registerFactory<FetchApiService>([this]() {
			return std::make_unique<FetchApiService>(resources);
		});

		// Справочник известных заголовков FetchApi живёт в базе fetch_api.
		registerFactory<FetchApiHeadersService>([this]() {
			return std::make_unique<FetchApiHeadersService>(databases());
		});

		registerFactory<DirectoryExplorerService>([]() {
			return std::make_unique<DirectoryExplorerService>();
		});

		registerFactory<SystemRouterService>([this]() {
			return std::make_unique<SystemRouterService>(databases());
		});

		// Общие сведения о документах живут в базе documents: теги классов
		// и набор открытых документов для восстановления после перезапуска.
		registerFactory<IDocumentTags>([this]() {
			return std::make_unique<DocumentTagsService>(databases());
		});
		registerFactory<IDocumentSessions>([this]() {
			return std::make_unique<DocumentSessionsService>(databases());
		});

		// Диагностика: журнал и аварийные отчёты создаются приложением до
		// команд, поэтому служба обращается к активным экземплярам Libs/Diag.
		registerFactory<DiagnosticsService>([this]() {
			return std::make_unique<DiagnosticsService>(resources);
		});




		// Сохранение состояния документа в узле маршрутизатора: команда
		// восстановления переменных контекста живёт в хранилище SystemRouter.
		registerFactory<IDocumentStateClipboard>([this]() {
			return std::make_unique<SystemRouterDocumentStateClipboard>();
		});

		registerFactory<LanguageService>([this] {
			auto service = std::make_unique<LanguageService>(resources);
			// Единственный источник правил языков — база данных `highlighting`.
			service->setDefinitionProvider(
				std::make_unique<LanguageDbProvider>(databases()));
			return service;
		});

		registerFactory<FormatterPluginManager>([this] {
			return std::make_unique<FormatterPluginManager>(
				resources);
		});

		// Кеш текстовых редакторов: одна база text_editor на все открытые
		// файлы (несохранённые страницы и история отмены). Документ работает
		// с конкретным сервисом (сессии восстановления), а CommandContext —
		// через интерфейс Engine. Оба получают один и тот же тип базы, а
		// соединение кэширует DatabasesService.
		registerFactory<TextCacheService>([this] {
			return std::make_unique<TextCacheService>(
				databases(),
				globalContext);
		});
		registerFactory<ITextBufferStorage>([this] {
			return std::make_unique<TextCacheService>(
				databases(),
				globalContext);
		});
		registerFactory<BlockLinkRegistry>([] {
			return std::make_unique<BlockLinkRegistry>();
		});
	}
};
}

class Services::Private {
public:
	Private(Services* parent) : q(parent) {}
	Services* q;
	Resources* resources;
	std::shared_ptr<CommandContext> globalContext;
};

Services::Services(Resources* resources, std::shared_ptr<CommandContext> globalContext)
	: d(std::make_unique<Private>(this)) {
	d->resources = resources;
	d->globalContext = std::move(globalContext);
}

Services::~Services() = default;

std::unique_ptr<ServicesRegistry> Services::create() {
	auto factory = std::make_unique<ServicesFactory>(d->resources, d->globalContext);
	factory->registerServices();
	return factory;
}
