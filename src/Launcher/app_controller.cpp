#include "Launcher/app_controller.h"
#include "Launcher/services.h"
#include "Launcher/widgets_builder.h"
#include "Libs/Engine/scripting/i_command.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/services/services_registry.h"

#include "Libs/Engine/commands/widget_zone_command.h"
#include "Libs/Engine/commands/system_command.h"

#include "Content/ConsoleModule/commands/help_cmd.h"
#include "Content/ConsoleModule/commands/variables_command.h"
#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/buffers_command.h"
#include "Content/DirectoryExplorerModule/commands/directory_explorer_command.h"
#include "Content/FetchApiModule/commands/fetch_api_cmd.h"
#include "Content/UsersModule/commands/users_cmd.h"
#include "Content/ConsoleModule/commands/echo_cmd.h"
#include "Content/SystemRouter/commands/system_router_routes_command.h"
#include "Content/SystemRouter/commands/system_router_save_node_command.h"
#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/services/text_cache_service.h"

#include <QTimer>
#include <QUuid>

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
	: CommandController(resources, parent)
	, d(std::make_unique<Private>(this)) {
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
	commands->registerCommand(std::make_unique<BufferCommand>(this));
	commands->registerCommand(std::make_unique<BufferCursorCommand>(this));
	commands->registerCommand(std::make_unique<BufferEditCommand>(this));
	commands->registerCommand(std::make_unique<BufferReadCommand>(this));

	// Восстановление несохранённых редакторов — после того, как оболочка
	// построена: команда создания документа найдёт главное окно.
	QTimer::singleShot(0, this, [this] {
		auto* registry = services();
		auto* cache = registry ? registry->get<TextCacheService>() : nullptr;
		if (!cache) {
			return;
		}

		for (const QString& sessionId : cache->sessionIds()) {
			const auto session = cache->loadSession(sessionId);
			if (!session) {
				continue;
			}

			QMap<QString, QString> arguments = {
				{ QStringLiteral("action"), QStringLiteral("create") },
				{ QStringLiteral("target"), QStringLiteral("text-editor") },
				{ QStringLiteral("id"), QStringLiteral("restored-%1")
					.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)) },
				{ QStringLiteral("text.session"), sessionId },
			};
			if (!session->path.isEmpty()) {
				arguments.insert(QStringLiteral("path"), session->path);
			}
			if (!session->title.isEmpty()) {
				arguments.insert(QStringLiteral("title"), session->title);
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
