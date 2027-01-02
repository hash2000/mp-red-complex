#include "Executable/RedComplexLauncher/app_controller.h"
#include "Executable/RedComplexLauncher/services.h"
#include "Executable/RedComplexLauncher/widgets_builder.h"
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_sessions.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include "Libs/DocumentsUI/commands/widget_zone_command.h"
#include "Libs/Engine/commands/system_command.h"

#include "Content/ConsoleModule/commands/help_cmd.h"
#include "Content/ConsoleModule/commands/variables_command.h"
#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/buffers_command.h"
#include "Content/DocumentsModule/commands/document_tags_command.h"
#include "Content/DirectoryExplorerModule/commands/directory_explorer_command.h"
#include "Content/FetchApiModule/commands/fetch_api_cmd.h"
#include "Content/UsersModule/commands/users_cmd.h"
#include "Content/ConsoleModule/commands/echo_cmd.h"
#include "Content/DiagnosticsModule/commands/diag_command.h"
#include "Content/CollabModule/commands/collab_command.h"
#include "Content/CollabModule/commands/collab_access_command.h"
#include "Content/CollabModule/commands/collab_authority_command.h"
#include "Content/CollabModule/commands/collab_diagnostics_command.h"
#include "Content/CollabModule/commands/collab_invite_command.h"
#include "Content/CollabModule/commands/collab_network_command.h"
#include "Content/CollabModule/commands/collab_service_command.h"
#include "Libs/CollabNet/collab_options.h"
#include "Content/SystemRouter/commands/system_router_routes_command.h"
#include "Content/SystemRouter/commands/system_router_save_node_command.h"
#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Content/UsersModule/services/users_options.h"

#include <QTimer>
#include <QUuid>
#include <QVector>

#include <algorithm>

class ApplicationController::Private {
public:
	Private(ApplicationController* parent) : q(parent) {}
	ApplicationController* q;

	std::unique_ptr<CommandProcessor> commandProcessor;
	std::unique_ptr<Services> servicesBuilder;
	std::unique_ptr<WidgetsBuilder> widgetsBuilder;
	std::unique_ptr<ServicesRegistry> services;
};

ApplicationController::ApplicationController(Resources* resources, QObject* parent)
	: DocumentsUiController(resources, parent)
	, d(std::make_unique<Private>(this)) {
	if (auto* registry = systemOptions()) {
		registerCollabSystemOptions(*registry);
		UsersOptions::registerUsersSystemOptions(*registry);
	}
}

ApplicationController::~ApplicationController() {
	d->services.reset();
	d->servicesBuilder.reset();
	d->widgetsBuilder.reset();
	d->commandProcessor.reset();
}

void ApplicationController::initContext() {
	d->commandProcessor = std::make_unique<CommandProcessor>(resources());
	d->servicesBuilder = std::make_unique<Services>(resources(), globalContext());
	d->widgetsBuilder = std::make_unique<WidgetsBuilder>(this);

	auto commands = commandProcessor();

	commands->registerCommand(std::make_unique<HelpCommand>(this));
	commands->registerCommand(std::make_unique<EchoCommand>(this));
	commands->registerCommand(std::make_unique<VariablesCommand>(this));
	commands->registerCommand(std::make_unique<VariableCommand>(this));
	commands->registerCommand(std::make_unique<BuffersCommand>(this));
	commands->registerCommand(std::make_unique<WidgetZoneCommand>("documents", MainWindow::WidgetKind::Document, this));
	commands->registerCommand(std::make_unique<WidgetZoneCommand>("info-panels", MainWindow::WidgetKind::BottomPanel, this));
	commands->registerCommand(std::make_unique<WidgetZoneCommand>("side-panels", MainWindow::WidgetKind::SidePanel, this));
	commands->registerCommand(std::make_unique<SystemCommand>(this));
	commands->registerCommand(std::make_unique<UsersCommand>(this));
	commands->registerCommand(std::make_unique<DirectoryExplorerCommand>(this));
	commands->registerCommand(std::make_unique<FetchApiCommand>(this));
	commands->registerCommand(std::make_unique<SystemRouterRoutesCommand>(this));
	commands->registerCommand(std::make_unique<SystemRouterSaveNodeCommand>(this));
	commands->registerCommand(std::make_unique<DocumentTagsCommand>(this));
	commands->registerCommand(std::make_unique<BufferCommand>(this));
	commands->registerCommand(std::make_unique<BufferCursorCommand>(this));
	commands->registerCommand(std::make_unique<BufferEditCommand>(this));
	commands->registerCommand(std::make_unique<BufferReadCommand>(this));
	commands->registerCommand(std::make_unique<DiagCommand>(this));
	commands->registerCommand(std::make_unique<CollabCommand>(this));
	commands->registerCommand(std::make_unique<CollabNetworkCommand>(this));
	commands->registerCommand(std::make_unique<CollabServiceCommand>(this));
	commands->registerCommand(std::make_unique<CollabAccessCommand>(this));
	commands->registerCommand(std::make_unique<CollabAuthorityCommand>(this));
	commands->registerCommand(std::make_unique<CollabDiagnosticsCommand>(this));
	commands->registerCommand(std::make_unique<CollabInviteCommand>(this));

	// Восстановление открытых документов — после того, как оболочка
	// построена: команда создания документа найдёт главное окно.
	QTimer::singleShot(0, this, [this] {
		auto* registry = services();
		if (!registry) {
			return;
		}

		// Основной путь: набор документов из базы documents. Он знает тип,
		// заголовок и переменные каждого документа, поэтому восстанавливаются
		// не только text-editor, но и остальные документы.
		auto* sessionsService = registry->get<IDocumentSessions>();
		if (sessionsService) {
			QString error;
			const auto sessions = sessionsService->loadSessions(&error);
			if (!error.isEmpty()) {
				qWarning() << "ApplicationController: cannot load document sessions:" << error;
			}

			if (!sessions.isEmpty()) {
				auto* window = mainWindow();
				auto* widgetRegistry = widgets();
				auto* cache = registry->get<TextCacheService>();
				int restoredCount = 0;
				for (const auto& session : sessions) {
					if (session.xtype.isEmpty() && session.className.isEmpty()) {
						continue;
					}

					// Сессии, сохранённые до появления признака
					// `session.restore`, могли содержать порождённый
					// внешний редактор тела FetchApi. Он открывался с
					// заголовком «Тело запроса» и после перезапуска терял
					// связь с запросом — не воскрешаем его.
					if (session.xtype == QStringLiteral("text-editor")
						&& session.title == QStringLiteral("Тело запроса")) {
						if (cache) {
							const auto cacheId = session.variables.value(
								QStringLiteral("text.session")).toString();
							if (!cacheId.isEmpty()) {
								cache->removeSession(cacheId);
							}
						}
						continue;
					}

					if (!window || !widgetRegistry) {
						qWarning() << "ApplicationController: cannot restore document"
							<< session.xtype << "- shell is unavailable";
						continue;
					}

					const auto type = session.xtype.isEmpty()
						? session.className : session.xtype;
					const auto info = widgetRegistry->typeInfo(type);
					if (!info) {
						qWarning() << "ApplicationController: unknown document type"
							<< type;
						continue;
					}

					auto id = session.documentId.isEmpty()
						? QUuid::createUuid().toString(QUuid::WithoutBraces)
						: session.documentId;
					id = widgetRegistry->documentId(type, id);

					// Начальные переменные передаются типизированными, а не
					// строкой команды: nodeId, флаги и JSON-структуры должны
					// сохранить свой тип после восстановления.
					WidgetBuildHandler handler;
					handler.className = info->className;
					handler.xtype = info->xtype;
					handler.name = id;
					handler.title = session.title.isEmpty()
						? info->title : session.title;
					handler.singletone = info->singletone;
					handler.parent = window;
					handler.context = globalContext();

					const auto title = handler.title;
					const auto glyph = session.glyph;
					const auto variables = session.variables;
					const auto mimeTypes = session.variableMimeTypes;
					if (!window->createWidget(id,
						MainWindow::WidgetKind::Document, title, glyph,
						[widgetRegistry, type, handler]() {
							return widgetRegistry->build(type, handler);
						},
						QString(), type, globalContext(), variables, mimeTypes)) {
						qWarning() << "ApplicationController: cannot restore document"
							<< type << session.documentId;
					}
					else {
						restoredCount++;
					}
				}

				// Сессии восстановлены; кеш text_editor больше не нужен как
				// отдельный источник — он остаётся хранилищем несохранённых
				// страниц конкретных редакторов.
				if (restoredCount > 0) {
					return;
				}
			}
		}

		// Совместимость: до появления базы documents набор редакторов хранился
		// только в кеше text_editor. Восстанавливаем его, пока новых сессий нет.
		auto* cache = registry->get<TextCacheService>();
		if (!cache) {
			return;
		}

		QVector<TextCacheSession> textSessions;
		for (const QString& sessionId : cache->sessionIds()) {
			auto session = cache->loadSession(sessionId);
			if (!session) {
				continue;
			}
			// Старые сессии блоков, сохранённые до появления связи с
			// родителем, не должны открываться после ручного закрытия.
			if (!session->modified && session->path.isEmpty()
				&& session->blockParent.isEmpty()
				&& session->title.startsWith(QStringLiteral("Блок "))) {
				cache->removeSession(sessionId);
				continue;
			}
			textSessions.append(*session);
		}

		// Сохранённый порядок вкладок важнее времени последнего изменения.
		std::stable_sort(textSessions.begin(), textSessions.end(),
			[](const TextCacheSession& left, const TextCacheSession& right) {
				if (left.order >= 0 && right.order >= 0) {
					return left.order < right.order;
				}
				return left.order >= 0 && right.order < 0;
			});

		for (const TextCacheSession& session : textSessions) {
			QMap<QString, QString> arguments = {
				{ QStringLiteral("action"), QStringLiteral("create") },
				{ QStringLiteral("target"), QStringLiteral("text-editor") },
				{ QStringLiteral("id"), QStringLiteral("restored-%1")
					.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)) },
				{ QStringLiteral("text.session"), session.id },
			};
			if (!session.path.isEmpty()) {
				arguments.insert(QStringLiteral("path"), session.path);
			}
			if (!session.title.isEmpty()) {
				arguments.insert(QStringLiteral("title"), session.title);
			}
			if (!session.blockParent.isEmpty()) {
				arguments.insert(QStringLiteral("block.parent"), session.blockParent);
				arguments.insert(QStringLiteral("block.start"),
					QString::number(session.blockStart));
				arguments.insert(QStringLiteral("block.end"),
					QString::number(session.blockEnd));
				arguments.insert(QStringLiteral("block.markers"),
					session.blockMarkers ? QStringLiteral("1") : QStringLiteral("0"));
				arguments.insert(QStringLiteral("block.hash"), session.blockHash);
			}

			executeCommand(QStringLiteral("documents"), arguments);
		}
	});
}

CommandProcessor* ApplicationController::commandProcessor() const {
	return d->commandProcessor.get();
}

ServicesRegistry* ApplicationController::services() const {
	if (!d->services) {
		d->services = d->servicesBuilder->create();
	}
	return d->services.get();
}
