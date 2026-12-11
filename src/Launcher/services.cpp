#include "Launcher/services.h"
#include "Libs/Engine/services/i_services_factory.h"
#include "Libs/Engine/services/services_registry.h"
#include "Libs/Resources/resources.h"

// FetchApiModule
#include "Content/FetchApiModule/services/fetch_api_headers_service.h"
#include "Content/FetchApiModule/services/fetch_service.h"

// SystemRouter
#include "Content/SystemRouter/services/system_router_document_state_clipboard.h"
#include "Content/SystemRouter/services/system_router_service.h"

// IDocumentStateClipboard — интерфейс Engine, реализуется модулем SystemRouter.
#include "Libs/Engine/scripting/documents/i_document_state_clipboard.h"

// DatabasesService
#include "Content/DatabaseModule/services/database_backup_service.h"
#include "Content/DatabaseModule/services/databases_service.h"

// DocumentsModule
#include "Content/DocumentsModule/services/document_sessions_service.h"
#include "Content/DocumentsModule/services/document_tags_service.h"
#include "Libs/Engine/scripting/documents/i_document_sessions.h"
#include "Libs/Engine/scripting/documents/i_document_tags.h"

// DiagnosticsModule
#include "Content/DiagnosticsModule/services/diagnostics_service.h"

// DirectoryExplorerModule
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

// UsersModule
#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/data_providers/users_registry/users_registry_data_provider_db.h"

// CollabModule
#include "Content/CollabModule/services/collab_service.h"

// LanguageService
#include "Content/TextEditorModule/data_providers/language_db_provider.h"
#include "Content/TextEditorModule/services/block_link_registry.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"

// Кеш текстовых буферов: интерфейс Engine, реализуется TextEditorModule.
#include "Libs/Engine/scripting/i_text_buffer_storage.h"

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
		, usersRegistryDataProvider([this] {	return std::make_unique<UsersRegistryDataProviderDb>(databasesService.get()); })


		// Services
		, databasesService([this] {
			return std::make_unique<DatabasesService>(
				resources,
				globalContext);
		})
	{}

private:
	Resources* resources;
	std::shared_ptr<CommandContext> globalContext;

private:
	// Data Providers (остаются для обратной совместимости и writer'ов)
	LazyPtr<IUsersRegistryDataProvider> usersRegistryDataProvider;



	// Services
	LazyPtr<DatabasesService> databasesService;

public:
	void registerServices() {

		// Резервное копирование файлов баз: использует DatabasesService для
		// открытия/закрытия соединений и проверки копий.
		registerFactory<DatabaseBackupService>([this] {
			return std::make_unique<DatabaseBackupService>(
				resources,
				globalContext,
				databasesService.get());
		});

		registerFactory<UsersService>([this] {
			return std::make_unique<UsersService>(
				resources,
				databasesService.get(),
				usersRegistryDataProvider.get());
		});

		registerFactory<CollabService>([this] {
			return std::make_unique<CollabService>(get<UsersService>());
		});

		registerFactory<UsersRegistryService>([this] {
			return std::make_unique<UsersRegistryService>(
				resources,
				usersRegistryDataProvider.get());
		});

		registerFactory<FetchApiService>([this]() {
			return std::make_unique<FetchApiService>(resources);
		});

		// Справочник известных заголовков FetchApi живёт в базе fetch_api.
		registerFactory<FetchApiHeadersService>([this]() {
			return std::make_unique<FetchApiHeadersService>(databasesService.get());
		});

		registerFactory<DirectoryExplorerService>([]() {
			return std::make_unique<DirectoryExplorerService>();
		});

		registerFactory<SystemRouterService>([this]() {
			return std::make_unique<SystemRouterService>(databasesService.get());
		});

		// Общие сведения о документах живут в базе documents: теги классов
		// и набор открытых документов для восстановления после перезапуска.
		registerFactory<IDocumentTags>([this]() {
			return std::make_unique<DocumentTagsService>(databasesService.get());
		});
		registerFactory<IDocumentSessions>([this]() {
			return std::make_unique<DocumentSessionsService>(databasesService.get());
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
				std::make_unique<LanguageDbProvider>(databasesService.get()));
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
				databasesService.get(),
				globalContext);
		});
		registerFactory<ITextBufferStorage>([this] {
			return std::make_unique<TextCacheService>(
				databasesService.get(),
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
