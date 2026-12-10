#include "Launcher/app_controller.h"
#include "Launcher/services.h"
#include "Launcher/widgets_builder.h"
#include "Libs/Engine/scripting/i_command.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/services/services_registry.h"

#include "Libs/DocumentsUI/commands/widget_zone_command.h"
#include "Libs/Engine/commands/system_command.h"

#include "Content/ConsoleModule/commands/help_cmd.h"
#include "Content/ConsoleModule/commands/variables_command.h"
#include "Content/ConsoleModule/commands/variable_command.h"
#include "Content/ConsoleModule/commands/buffers_command.h"
#include "Content/DirectoryExplorerModule/commands/directory_explorer_command.h"
#include "Content/FetchApiModule/commands/fetch_api_cmd.h"
#include "Content/UsersModule/commands/users_cmd.h"
#include "Content/ConsoleModule/commands/echo_cmd.h"
#include "Content/DiagnosticsModule/commands/diag_command.h"
#include "Content/CollabModule/commands/collab_command.h"
#include "Content/SystemRouter/commands/system_router_routes_command.h"
#include "Content/SystemRouter/commands/system_router_save_node_command.h"
#include "Content/TextEditorModule/commands/buffer_command.h"
#include "Content/TextEditorModule/commands/buffer_cursor_command.h"
#include "Content/TextEditorModule/commands/buffer_edit_command.h"
#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/services/text_cache_service.h"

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
	commands->registerCommand(std::make_unique<DiagCommand>(this));
	commands->registerCommand(std::make_unique<CollabCommand>(this));

	// Восстановление несохранённых редакторов — после того, как оболочка
	// построена: команда создания документа найдёт главное окно.
	QTimer::singleShot(0, this, [this] {
		auto* registry = services();
		auto* cache = registry ? registry->get<TextCacheService>() : nullptr;
		if (!cache) {
			return;
		}

		QVector<TextCacheSession> sessions;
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
			sessions.append(*session);
		}

		// Сохранённый порядок вкладок важнее времени последнего изменения.
		std::stable_sort(sessions.begin(), sessions.end(),
			[](const TextCacheSession& left, const TextCacheSession& right) {
				if (left.order >= 0 && right.order >= 0) {
					return left.order < right.order;
				}
				return left.order >= 0 && right.order < 0;
			});

		for (const TextCacheSession& session : sessions) {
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
