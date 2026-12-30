#include "Executable/RedComplexLauncher/widgets_builder.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Content/CollabModule/services/board_recent_files_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/TextEditorModule/documents/highlighting_rules_document.h"
#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Content/TextEditorModule/documents/recent_files_document.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Content/DatabaseModule/documents/database_backup_document.h"
#include "Content/DatabaseModule/documents/database_backup_document_metadata.h"
#include "Content/DatabaseModule/documents/database_query_document.h"
#include "Content/DocumentsModule/documents/document_tags_document.h"
#include "Content/DatabaseModule/services/database_backup_service.h"
#include "Content/CollabModule/documents/collab_text_document.h"
#include "Content/CollabModule/documents/collab_whiteboard_document.h"
#include "Content/CollabModule/documents/collab_network_document.h"
#include "Content/CollabModule/documents/collab_services_document.h"
#include "Content/CollabModule/documents/collab_service_document.h"
#include "Content/CollabModule/documents/collab_invites_document.h"
#include "Content/CollabModule/documents/collab_guest_room_document.h"
#include "Content/CollabModule/documents/collab_chat_document.h"
#include "Content/CollabModule/documents/sticker_pack_document.h"
#include "Content/CollabModule/services/sticker_pack_service.h"
#include "Content/CollabModule/documents/collab_audit_document.h"
#include "Content/CollabModule/documents/collab_lobby_document.h"
#include "Content/CollabModule/documents/collab_devtools_document.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
#include "Content/DiagnosticsModule/documents/diagnostics_document.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document_metadata.h"
#include "Content/DirectoryExplorerModule/documents/single_explorer_document.h"
#include "Content/DirectoryExplorerModule/documents/single_explorer_document_metadata.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/FetchApiModule/documents/fetch_api_document.h"
#include "Content/FetchApiModule/documents/fetch_api_document_metadata.h"
#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/SystemRouter/documents/system_router_databases_document.h"
#include "Content/SystemRouter/documents/system_router_node_view_document.h"
#include "Content/SystemRouter/documents/system_router_tree_document.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/UsersModule/documents/login_document.h"
#include "Content/UsersModule/documents/register_document.h"
#include "Content/UsersModule/documents/user_document.h"
#include "Content/UsersModule/documents/users_manager_document.h"
#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/services/users_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Libs/Engine/services/services_registry.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/DocumentsUI/ui/command_console.h"
#include "Libs/DocumentsUI/ui/doc_area.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/main_window/system_options_document.h"
#include "Libs/DocumentsUI/ui/properties_panel.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"

#include <QDebug>
#include <QLabel>

namespace {

constexpr const char* kMainViewportClass = "System.Viewport.MainForm";
constexpr const char* kMainViewportXtype = "mainform";

MainWindow* findMainWindow(QWidget* widget) {
	for (auto* current = widget; current; current = current->parentWidget()) {
		if (auto* window = qobject_cast<MainWindow*>(current)) {
			return window;
		}
	}
	return nullptr;
}

ServicesRegistry* servicesFor(const QString& type, const WidgetBuildHandler& handler) {
	if (!handler.context || !handler.context->commandController() ||
		!handler.context->commandController()->services()) {
		qWarning() << "WidgetsBuilder: command context or services unavailable for" << type;
		return nullptr;
	}
	return handler.context->commandController()->services();
}

template<typename T>
T* requiredService(ServicesRegistry* services, const QString& type, const char* name) {
	auto* service = services ? services->get<T>() : nullptr;
	if (!service && services) {
		qWarning() << "WidgetsBuilder: service" << name << "unavailable for" << type;
	}
	return service;
}

/// Заглушка для панелей, у которых пока нет собственного виджета.
QWidget* makePlaceholderPanel(const WidgetBuildHandler& handler) {
	const auto text = handler.title.isEmpty() ? handler.xtype : handler.title;

	auto* label = new QLabel(text, handler.parent);
	label->setObjectName(QStringLiteral("EmptyHint"));
	label->setAlignment(Qt::AlignCenter);
	label->setWordWrap(true);
	return label;
}

} // namespace

class WidgetsBuilder::Private {
public:
	Private(WidgetsBuilder* parent, DocumentsUiController* commandController)
		: q(parent)
		, commandController(commandController) {
	}

	WidgetsBuilder* q;
	DocumentsUiController* commandController;

	void registerAll();
};

WidgetsBuilder::WidgetsBuilder(DocumentsUiController* commandController)
	: d(std::make_unique<Private>(this, commandController)) {
	d->registerAll();
}

WidgetsBuilder::~WidgetsBuilder() = default;

void WidgetsBuilder::Private::registerAll() {
	if (!commandController || !commandController->widgets()) {
		qWarning() << "WidgetsBuilder: widget registry is not available";
		return;
	}

	auto* registry = commandController->widgets();

	// Регистрация описывает тип: класс, xtype, признак синглтона и подпись.
	// Оформление вкладок по умолчанию (стандартный глиф и цвет) задаёт тема —
	// assets/themes/{theme}/documents.yaml.

	// Главное окно приложения. Панели создаются декларативно из yaml-описания,
	// поэтому встроенные панели по умолчанию не собираются.
	// Зоны, удалённые описанием (bottombar/sidebar delete: true), не создаются;
	// начальное состояние зон (collapsed/collapsable/closable) применяет MainWindow.
	registry->registerFactory({ kMainViewportClass, kMainViewportXtype, /*singletone*/ true,
		QStringLiteral("Оболочка") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new MainWindow(handler.context, handler.parent,
				/*buildDefaultPanels*/ false,
				MainWindow::Options::fromBuildOptions(handler.options));
		});

	// Консоль команд: для неё нужен CommandController.
	registry->registerFactory({ "System.Panels.ConsolePanel", "console", /*singletone*/ false,
		QStringLiteral("Консоль") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			if (!handler.context) {
				return nullptr;
			}

			auto* controller = handler.context->commandController();
			if (!controller) {
				return nullptr;
			}

			return new CommandConsole(controller, handler.parent);
		});

	// Каждый вызов создаёт отдельную панель, следящую за активным документом окна.
	// Документ-синглтон: в приложении только одна панель свойств.
	registry->registerFactory({ "System.Panels.Properties", "properties", /*singletone*/ true,
		QStringLiteral("Свойства") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			auto* properties = new PropertiesPanel(handler.parent);
			if (auto* window = findMainWindow(handler.parent)) {
				auto* area = window->documentArea();
				properties->setDocument(area->currentDocument());
				QObject::connect(area, &DocumentArea::currentDocumentChanged,
					properties, &PropertiesPanel::setDocument);
				QObject::connect(area, &DocumentArea::documentAboutToClose, properties,
					[properties](DocumentWidget* doc) {
						if (properties->document() == doc) {
							properties->setDocument(nullptr);
						}
					});
			}
			return properties;
		});

	registry->registerFactory({ "Content.Users.Login", "user-login", /*singletone*/ true,
		QStringLiteral("Вход") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* users = requiredService<UsersService>(services, type, "UsersService");
			auto* registry = requiredService<UsersRegistryService>(
				services, type, "UsersRegistryService");
			return users && registry
				? new LoginDocument(users, registry, handler.parent) : nullptr;
		});

	registry->registerFactory({ "Content.Users.Register", "user-register", /*singletone*/ true,
		QStringLiteral("Регистрация") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<UsersRegistryService>(servicesFor(type, handler), type, "UsersRegistryService");
			return service ? new RegisterDocument(service, handler.parent) : nullptr;
		});

	registry->registerFactory({ "Content.Users.User", "user-profile", /*singletone*/ true,
		QStringLiteral("Профиль") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<UsersService>(servicesFor(type, handler), type, "UsersService");
			return service ? new UserDocument(service, handler.parent) : nullptr;
		});
	registry->registerFactory({ "Content.Users.Manager", "users-manager", /*singletone*/ true,
		QStringLiteral("Пользователи") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* registry = requiredService<UsersRegistryService>(
				services, type, "UsersRegistryService");
			auto* users = requiredService<UsersService>(
				services, type, "UsersService");
			auto* names = services ? services->get<CollabNamesService>() : nullptr;
			auto* host = services ? services->get<CollabHostService>() : nullptr;
			return registry
				? new UsersManagerDocument(registry, users, names, host,
					handler.parent)
				: nullptr;
		});

	registry->registerFactory({ "Content.FetchApi.FetchApi", "fetch-api", /*singletone*/ false,
		QStringLiteral("Fetch API") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* fetchService = requiredService<FetchApiService>(services, type, "FetchApiService");
			if (!fetchService) {
				return nullptr;
			}
			// FetchApi не зависит от редактора кода: ответ — текстовое поле.
			return new FetchApiDocument(fetchService, handler.parent);
		});

	// Переменные, из которых документ восстанавливает запрос после открытия.
	registry->registerDocumentMetadata(QStringLiteral("Content.FetchApi.FetchApi"),
		std::make_unique<FetchApiDocumentMetadata>());

	// Проводник: две панели с адресными строками и пошаговыми списками.
	// Обычный документ — одновременно можно открыть несколько проводников,
	// например для разных источников (диск, архив, сеть).
	registry->registerFactory({ "Content.DirectoryExplorer.DualExplorer", "dual-explorer",
		/*singletone*/ false, QStringLiteral("Проводник") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<DirectoryExplorerService>(
				servicesFor(type, handler), type, "DirectoryExplorerService");
			return service ? new DualExplorerDocument(service, handler.parent) : nullptr;
		});

	registry->registerDocumentMetadata(QStringLiteral("Content.DirectoryExplorer.DualExplorer"),
		std::make_unique<DualExplorerDocumentMetadata>());

	registry->registerFactory({ "Content.DirectoryExplorer.SingleExplorer",
		"single-explorer", /*singletone*/ false, QStringLiteral("Проводник (одна панель)") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<DirectoryExplorerService>(
				servicesFor(type, handler), type, "DirectoryExplorerService");
			return service ? new SingleExplorerDocument(service, handler.parent) : nullptr;
		});

	registry->registerDocumentMetadata(
		QStringLiteral("Content.DirectoryExplorer.SingleExplorer"),
		std::make_unique<SingleExplorerDocumentMetadata>());

	registry->registerFactory({ "Content.SystemRouter.SystemRouterTree", "system-router",
		/*singletone*/ true, QStringLiteral("Системный маршрутизатор") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* service = requiredService<SystemRouterService>(services, type, "SystemRouterService");
			return service ? new SystemRouterTreeDocument(service, handler.parent) : nullptr;
		});

	// Просмотр узла: один документ на узел; режим редактирования включается
	// кнопкой в заголовке или открытием из пункта «Свойства».
	registry->registerFactory({ "Content.SystemRouter.SystemRouterNodeView",
		"system-router-node-view", /*singletone*/ false,
		QStringLiteral("Просмотр узла") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* service = requiredService<SystemRouterService>(services, type, "SystemRouterService");
			return service ? new SystemRouterNodeViewDocument(service, {},
				handler.parent) : nullptr;
		});

	// Управление базами маршрутизации: список баз типа system_router,
	// создание, копирование и удаление. Документ-синглтон.
	registry->registerFactory({ "Content.SystemRouter.SystemRouterDatabases",
		"system-router-databases", /*singletone*/ true,
		QStringLiteral("Управление базами маршрутизации") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* service = requiredService<SystemRouterService>(services, type,
				"SystemRouterService");
			return service && service->databasesService()
				? new SystemRouterDatabasesDocument(service->databasesService(), handler.parent)
				: nullptr;
		});

	// Резервное копирование баз данных, зарегистрированных в
	// `DatabasesService`. Документ-синглтон: одновременно открыт один менеджер
	// копий, повторное создание активирует его.
	registry->registerFactory({ "Content.Database.DatabaseBackup", "database-backup",
		/*singletone*/ true, QStringLiteral("Резервное копирование баз данных") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<DatabaseBackupService>(servicesFor(type, handler), type,
				"DatabaseBackupService");
			return service ? new DatabaseBackupDocument(service, handler.parent) : nullptr;
		});

	// Диалог создания документа показывает обязательную переменную `store`:
	// по ней документ восстанавливает выбранную базу.
	registry->registerDocumentMetadata(QStringLiteral("Content.Database.DatabaseBackup"),
		std::make_unique<DatabaseBackupDocumentMetadata>());

	// Просмотр и отладка баз данных: SQL-редактор и таблица результата.
	// Документ не синглтон: одновременно можно открыть несколько запросов к
	// разным базам. Базы для комбо — открытые соединения `DatabasesService`.
	registry->registerFactory({ "Content.Database.DatabaseQuery", "database-query",
		/*singletone*/ false, QStringLiteral("Запрос к базе данных") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* databases = requiredService<DatabasesService>(services, type,
				"DatabasesService");
			auto* languages = requiredService<LanguageService>(services, type,
				"LanguageService");
			auto* formatter = requiredService<FormatterPluginManager>(services, type,
				"FormatterPluginManager");
			return databases && languages && formatter
				? new DatabaseQueryDocument(databases, languages, formatter,
					handler.parent) : nullptr;
		});
	registry->registerDocumentMetadata(QStringLiteral("Content.Database.DatabaseQuery"),
		std::make_unique<DatabaseQueryDocumentMetadata>());

	// Совместная работа: текст и доска поверх CollabService.
	registry->registerFactory({ "Content.Collab.CollabTextDocument", "collab-text",
		/*singletone*/ false, QStringLiteral("Совместный текст") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<CollabService>(servicesFor(type, handler),
				type, "CollabService");
			return service ? new CollabTextDocument(service, handler.parent) : nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabWhiteboardDocument",
		"collab-whiteboard", /*singletone*/ false, QStringLiteral("Доска") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* service = requiredService<CollabService>(services, type,
				"CollabService");
			auto* databases = requiredService<DatabasesService>(services, type,
				"DatabasesService");
			auto* recent = services ? services->get<BoardRecentFilesService>() : nullptr;
			auto* host = services ? services->get<CollabHostService>() : nullptr;
			QString collabServiceId;
			QString collabDocumentId;
			if (handler.context) {
				collabServiceId = handler.context->variable(
					QStringLiteral("collab.service")).toString();
				collabDocumentId = handler.context->variable(
					QStringLiteral("collab.document")).toString();
			}
			return service && databases
				? new CollabWhiteboardDocument(service, databases, recent,
					handler.parent, host, collabServiceId, collabDocumentId) : nullptr;
		});
	registry->registerDocumentMetadata(
		QStringLiteral("Content.Collab.CollabWhiteboardDocument"),
		std::make_unique<CollabWhiteboardDocumentMetadata>());

	// «Сеть»: выключатель сетевого режима узла, соседи и подключения.
	registry->registerFactory({ "Content.Collab.CollabNetworkDocument",
		"collab-network", /*singletone*/ true, QStringLiteral("Сеть") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<CollabNetworkService>(
				servicesFor(type, handler), type, "CollabNetworkService");
			auto* host = servicesFor(type, handler)
				? servicesFor(type, handler)->get<CollabHostService>() : nullptr;
			auto* roomHost = servicesFor(type, handler)
				? servicesFor(type, handler)->get<CollabRoomHostService>() : nullptr;
			return service
				? new CollabNetworkDocument(service, host, handler.parent,
					roomHost) : nullptr;
		});

	// «Сервисы»: список сервисов узла; «Сервис» — редактор одного сервиса.
	registry->registerFactory({ "Content.Collab.CollabServicesDocument",
		"collab-services", /*singletone*/ true, QStringLiteral("Сервисы") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			return host
				? new CollabServicesDocument(host, handler.parent) : nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabServiceDocument",
		"collab-service", /*singletone*/ false, QStringLiteral("Сервис") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			return host
				? new CollabServiceDocument(host, handler.name, handler.parent)
				: nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabInvitesDocument",
		"collab-invites", /*singletone*/ true, QStringLiteral("Приглашения") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			return host
				? new CollabInvitesDocument(host, handler.parent) : nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabGuestRoomDocument",
		"collab-guest-room", /*singletone*/ true,
		QStringLiteral("Гостевая комната") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			return host
				? new CollabGuestRoomDocument(host, handler.parent)
				: nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabChatDocument",
		"collab-chat", /*singletone*/ false, QStringLiteral("Чат") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* host = requiredService<CollabHostService>(services, type,
				"CollabHostService");
			auto* languages = services ? services->get<LanguageService>() : nullptr;
			const QString serviceId = handler.context
				? handler.context->variable(QStringLiteral("collab.service")).toString()
				: handler.name;
			const QString chatId = handler.context
				? handler.context->variable(QStringLiteral("chat.id"),
					handler.name).toString()
				: handler.name;
			auto* doc = host
				? new CollabChatDocument(host, chatId, serviceId, languages,
					handler.parent)
				: nullptr;
			if (doc && services) {
				doc->setStickerService(services->get<StickerPackService>());
			}
			return doc;
		});
	registry->registerFactory({ "Content.Collab.StickerPackDocument",
		"collab-sticker-pack", /*singletone*/ false, QStringLiteral("Стикер-пак") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<StickerPackService>(
				servicesFor(type, handler), type, "StickerPackService");
			return service ? new StickerPackDocument(service, handler.parent)
				: nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabAuditDocument",
		"collab-audit", /*singletone*/ false, QStringLiteral("Аудит") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			const QString serviceId = handler.context
				? handler.context->variable(QStringLiteral("collab.service")).toString()
				: handler.name;
			return host
				? new CollabAuditDocument(host, serviceId, handler.parent)
				: nullptr;
		});
	registry->registerFactory({ "Content.Collab.CollabLobbyDocument",
		"collab-lobby", /*singletone*/ true, QStringLiteral("Лобби") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* host = requiredService<CollabHostService>(
				servicesFor(type, handler), type, "CollabHostService");
			return host ? new CollabLobbyDocument(host, handler.parent) : nullptr;
		});

	// Отладка Collab: сетевые события сервера и клиента.
	registry->registerFactory({ "Content.Collab.CollabDevToolsDocument",
		"collab-devtools", /*singletone*/ true, QStringLiteral("Отладка Collab") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* host = services ? services->get<CollabHostService>() : nullptr;
			auto* network = services
				? services->get<CollabNetworkService>() : nullptr;
			auto* languages = services
				? services->get<LanguageService>() : nullptr;
			auto* formatters = services
				? services->get<FormatterPluginManager>() : nullptr;
			auto* roomHost = services
				? services->get<CollabRoomHostService>() : nullptr;
			return host
				? new CollabDevToolsDocument(host, network, languages,
					formatters, handler.parent, roomHost) : nullptr;
		});

	// Диагностика: журнал, отчёты о падениях, сборка архива и отправка.
	// Документ-синглтон: состояние одно на приложение.
	registry->registerFactory({ "Content.Diagnostics.Diagnostics", "diagnostics",
		/*singletone*/ true, QStringLiteral("Диагностика") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<DiagnosticsService>(servicesFor(type, handler),
				type, "DiagnosticsService");
			return service ? new DiagnosticsDocument(service, handler.parent) : nullptr;
		});

	// Текстовый редактор (text-editor): виртуальный редактор для больших
	// файлов, страницы читаются с диска, в памяти только индекс строк и кэш.
	registry->registerFactory({ "Content.TextEditor.PagedText", "text-editor",
		/*singletone*/ false, QStringLiteral("Текстовый редактор") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* services = servicesFor(type, handler);
			auto* languages = requiredService<LanguageService>(
				services, type, "LanguageService");
			auto* formatter = requiredService<FormatterPluginManager>(
				services, type, "FormatterPluginManager");
			return languages && formatter
				? new PagedTextDocument(languages, formatter, handler.parent) : nullptr;
		});
	registry->registerDocumentMetadata(QStringLiteral("Content.TextEditor.PagedText"),
		std::make_unique<PagedTextDocumentMetadata>());

	// Документ «Недавние файлы»: редактирует список путей и названий,
	// который хранится в базе text_editor.
	registry->registerFactory({ "Content.TextEditor.RecentFiles",
		"text-recent-files", /*singletone*/ false,
		QStringLiteral("Недавние файлы") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new RecentFilesDocument(handler.parent);
		});

	// Правила подсветки: документ добавляет, изменяет и удаляет языки в базе,
	// эталонная конфигурация остаётся неизменной. Синглтон: одновременно
	// открыт один редактор правил.
	registry->registerFactory({ "Content.TextEditor.HighlightingRules",
		"text-chunks", /*singletone*/ true,
		QStringLiteral("Правила частей текста") },
		[](const QString& type, const WidgetBuildHandler& handler) -> QWidget* {
			auto* service = requiredService<LanguageService>(servicesFor(type, handler), type,
				"LanguageService");
			return service ? new HighlightingRulesDocument(service, handler.parent) : nullptr;
		});

	//registry->registerFactory({ "Launcher.WarmupWidget", "warmup" },
	//	[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
	//		return new WarmupWidget(handler.parent);
	//	});

	// Документ системных настроек. Роль DocumentRule::SystemOptions даёт ему
	// контекст `.options` в режиме Mutable: только он может менять системные
	// параметры глобального контекста.
	registry->registerFactory({ SystemOptionsDocument::className(), SystemOptionsDocument::xtype(),
		/*singletone*/ true, QStringLiteral("Системные настройки"),
		DocumentRule::SystemOptions },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new SystemOptionsDocument(handler.parent);
		});

	// Редактор тегов классов документов: теги хранятся в базе documents.
	registry->registerFactory({ DocumentTagsDocument::className(),
		DocumentTagsDocument::xtype(), /*singletone*/ false,
		QStringLiteral("Теги документов") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return new DocumentTagsDocument(handler.parent);
		});

	// Универсальная панель-заглушка (вывод, ошибки, поиск, git и т.п.).
	registry->registerFactory({ "System.Panels.Panel", "panel", /*singletone*/ false,
		QStringLiteral("Панель") },
		[](const QString&, const WidgetBuildHandler& handler) -> QWidget* {
			return makePlaceholderPanel(handler);
		});
}
