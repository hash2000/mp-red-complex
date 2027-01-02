#include "Libs/DocumentsUI/commands/widget_zone_command.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QThread>
#include <QUuid>

#include <exception>

namespace {

constexpr const char* kActionList = "list";
constexpr const char* kActionCreate = "create";
constexpr const char* kActionClose = "close";
constexpr const char* kActionShow = "show";

bool hasMimeToken(const QString& mimeTypes, const char* token) {
	for (const auto& part : mimeTypes.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
		if (part.trimmed().compare(QLatin1String(token), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

} // namespace

WidgetZoneCommand::WidgetZoneCommand(const QString& name, MainWindow::WidgetKind kind, QObject* parent)
	: ICommand(parent)
	, _name(name)
	, _kind(kind) {
}

QString WidgetZoneCommand::name() const {
	return _name;
}

QString WidgetZoneCommand::description() const {
	return QString("Управление областью интерфейса: %1").arg(_name);
}

QString WidgetZoneCommand::help() const {
	return QString(
		"%1 action=create, target=<xtype или класс>[, id=<id>][, name=<name>]"
		"[, title=<title>][, glyph=<glyph>][, tooltip=<tooltip>][, <параметры виджета>...]\n"
		"%1 action=show, id=<id>\n"
		"%1 action=close, id=<id>\n"
		"%1 action=list\n"
		"Без id генерируется UUID. Повторный id в этой же области активирует виджет,"
		" в другой области — ошибка. Для типа-синглтона id всегда равен его xtype,"
		" поэтому повторное создание активирует уже открытый документ.")
		.arg(_name);
}

bool WidgetZoneCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = DocumentsUiController::from(context);
	if (!controller) {
		return false;
	}

	auto* window = controller->mainWindow();
	if (!window) {
		controller->printError(QStringLiteral("Главное окно недоступно"));
		return false;
	}

	if (window->thread() != QThread::currentThread()) {
		controller->printError(QStringLiteral("Команды интерфейса выполняются только в GUI-потоке"));
		return false;
	}

	const auto action = context->variable("action").toString();
	if (action == kActionList) {
		return executeList(context);
	}
	if (action == kActionCreate) {
		return executeCreate(context);
	}
	if (action == kActionClose) {
		return executeClose(context);
	}
	if (action == kActionShow) {
		return executeShow(context);
	}

	controller->printError(QString("Использование:\n%1").arg(help()));
	return false;
}

bool WidgetZoneCommand::executeCreate(const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	auto* window = controller->mainWindow();
	const auto target = context->variable("target").toString();
	if (target.isEmpty()) {
		controller->printError(QString("%1: не задан target").arg(_name));
		return false;
	}

	auto* registry = controller->widgets();
	if (!registry) {
		controller->printError(QStringLiteral("Реестр виджетов недоступен"));
		return false;
	}

	// Описание типа: значения по умолчанию и признак singletone.
	const auto typeInfo = registry->typeInfo(target);

	auto id = context->variable("id").toString();
	if (id.isEmpty()) {
		id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	}
	// Для singletone имя всегда равно xtype: повторный вызов активирует
	// уже открытый документ, даже если в команде передан другой id.
	id = registry->documentId(target, id);

	const auto existingKind = window->widgetKind(id);
	if (existingKind && *existingKind != _kind) {
		controller->printError(QString("%1: id занят другой областью: %2").arg(_name, id));
		return false;
	}

	const auto name = context->variable("name", id).toString();
	auto title = context->variable("title").toString();
	// Глиф задаётся явно (параметр команды или yaml); стандартный глиф
	// типа берётся из темы при создании вкладки.
	const auto glyph = context->variable("glyph").toString();
	if (typeInfo && title.isEmpty()) {
		title = typeInfo->title;
	}
	if (title.isEmpty()) {
		title = target;
	}
	const auto tooltip = context->variable("tooltip").toString();

	// Остальные параметры команды становятся начальными переменными
	// контекста документа (например, path=...).
	QVariantMap documentVariables;
	const auto commandVariables = context->ownVariables();
	const QStringList reserved = { "action", "target", "id", "name", "title", "glyph", "tooltip" };
	for (auto it = commandVariables.cbegin(); it != commandVariables.cend(); it++) {
		if (!reserved.contains(it.key())) {
			documentVariables.insert(it.key(), it.value());
		}
	}

	// Переменные, помеченные application/x-mp-context-variable (параметры
	// узла SystemRouter), тоже становятся переменными документа: так узел
	// с командой `documents action=create` восстанавливает сохранённое
	// состояние при повторном открытии виджета.
	const auto visibleVariables = context->variables();
	for (auto it = visibleVariables.cbegin(); it != visibleVariables.cend(); it++) {
		if (reserved.contains(it.key()) || documentVariables.contains(it.key())) {
			continue;
		}
		if (!hasMimeToken(context->variableMimeType(it.key()),
			DocumentVariableMime::kContextVariable)) {
			continue;
		}
		documentVariables.insert(it.key(), it.value());
	}

	WidgetBuildHandler handler;
	handler.className = typeInfo ? typeInfo->className : target;
	handler.xtype = typeInfo ? typeInfo->xtype : target;
	handler.name = name;
	handler.title = title;
	handler.singletone = typeInfo ? typeInfo->singletone : false;
	handler.parent = window;
	// Параметры запуска (action/target/...) виджет получает из контекста команды.
	handler.context = context;

	// Новый документ всегда создаётся в контексте `.documents.{id}`:
	// если команду выполнил документ (например, file explorer), родителем
	// становится его контекст, иначе — глобальный контекст приложения,
	// независимо от выбранного в консоли пространства имён.
	auto creator = context->owningDocumentContext();
	if (!creator) {
		creator = context->globalContext();
	}

	// Переменные, помеченные application/x-mp-shared, передаются в контекст
	// создателя документа. Так text-editor и другие документы видят данные,
	// которые не должны попадать в JSON/командную строку.
	if (creator) {
		const auto visibleVariables = context->variables();
		for (auto it = visibleVariables.cbegin(); it != visibleVariables.cend(); it++) {
			const auto mimeType = context->variableMimeType(it.key());
			if (!hasMimeToken(mimeType, DocumentVariableMime::kShared)) {
				continue;
			}

			creator->setVariable(it.key(), it.value());
			creator->setVariableMimeType(it.key(), mimeType);
		}
	}

	auto* widget = window->createWidget(id, _kind, title, glyph,
		[registry, target, handler]() { return registry->build(target, handler); },
		tooltip, handler.xtype, creator, documentVariables);
	if (!widget) {
		controller->printError(QString("%1: не удалось создать %2").arg(_name, target));
		return false;
	}

	controller->printSuccess(QString("%1: %2 [%3]")
		.arg(_name, existingKind ? QStringLiteral("активирован") : QStringLiteral("создан"), id));
	return true;
}

bool WidgetZoneCommand::executeClose(const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	auto* window = controller->mainWindow();
	const auto id = context->variable("id").toString();
	if (id.isEmpty() || window->widgetKind(id) != _kind) {
		controller->printError(QString("%1: id не найден: %2").arg(_name, id));
		return false;
	}
	if (!window->closeWidget(id)) {
		controller->printError(QString("%1: не удалось закрыть: %2").arg(_name, id));
		return false;
	}
	controller->printSuccess(QString("%1: закрыт %2").arg(_name, id));
	return true;
}

bool WidgetZoneCommand::executeShow(const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	auto* window = controller->mainWindow();
	const auto id = context->variable("id").toString();
	if (id.isEmpty() || window->widgetKind(id) != _kind || !window->showWidget(id)) {
		controller->printError(QString("%1: id не найден: %2").arg(_name, id));
		return false;
	}
	controller->printSuccess(QString("%1: активирован %2").arg(_name, id));
	return true;
}

bool WidgetZoneCommand::executeList(const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	auto* window = controller->mainWindow();

	ConsoleTable table({ "Id", "Title", "Type" });
	for (const auto& id : window->widgetIds(_kind)) {
		auto* widget = window->widget(id);
		if (!widget) {
			continue;
		}
		table.addRow(QList<QVariant>{ id, window->widgetTitle(id), window->widgetType(id) });
	}

	if (table.isEmpty()) {
		controller->print(QString("%1: пусто").arg(_name));
	}
	else {
		printConsole(controller, table);
	}
	return true;
}
