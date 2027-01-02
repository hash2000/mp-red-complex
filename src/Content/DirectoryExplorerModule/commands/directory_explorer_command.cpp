#include "Content/DirectoryExplorerModule/commands/directory_explorer_command.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"

#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

#include <optional>

namespace {

constexpr const char* kActionOpen = "open";
constexpr const char* kActionList = "list";
constexpr const char* kActionResolve = "resolve";
constexpr const char* kActionCopy = "copy";
constexpr const char* kActionMove = "move";
constexpr const char* kActionMkdir = "mkdir";
constexpr const char* kActionRemove = "remove";
constexpr const char* kActionRename = "rename";
constexpr const char* kActionNavigate = "navigate";
constexpr const char* kActionSchemes = "schemes";
constexpr const char* kActionColumns = "columns";

bool parseBool(const QVariant& value) {
	const auto text = value.toString().trimmed().toLower();
	return text == QLatin1String("true") || text == QLatin1String("1")
		|| text == QLatin1String("yes") || text == QLatin1String("on");
}

QString modifiedText(const QDateTime& modified) {
	return modified.isValid() ? modified.toString(QStringLiteral("dd.MM.yyyy HH:mm"))
		: QString();
}

QString nodeNarrative(const DirectoryAddress& address) {
	return QStringLiteral("%1 (%2)").arg(address.displayPath(), address.toString());
}

} // namespace

class DirectoryExplorerCommand::Private {
public:
	explicit Private(DirectoryExplorerCommand* parent)
		: q(parent) {
	}

	DirectoryExplorerCommand* q;

	DirectoryExplorerService* service(const std::shared_ptr<CommandContext>& context) const {
		auto* controller = context ? context->commandController() : nullptr;
		auto* services = controller ? controller->services() : nullptr;
		return services ? services->get<DirectoryExplorerService>() : nullptr;
	}

	std::optional<DirectoryAddress> base(const std::shared_ptr<CommandContext>& context) const {
		const auto text = context->variable(QStringLiteral("base")).toString().trimmed();
		if (text.isEmpty()) {
			return std::nullopt;
		}
		return DirectoryAddress::parse(text);
	}

	std::optional<DirectoryAddress> resolve(
		const std::shared_ptr<CommandContext>& context,
		const QString& text,
		QString& error) const {
		auto* explorer = service(context);
		if (!explorer) {
			error = QStringLiteral("сервис проводника недоступен");
			return std::nullopt;
		}

		const auto baseAddress = base(context);
		return explorer->resolve(text, baseAddress.value_or(DirectoryAddress()), &error);
	}

	bool open(const std::shared_ptr<CommandContext>& context);
	bool list(const std::shared_ptr<CommandContext>& context);
	bool resolveAddress(const std::shared_ptr<CommandContext>& context);
	bool copy(const std::shared_ptr<CommandContext>& context, bool move);
	bool makeDirectory(const std::shared_ptr<CommandContext>& context);
	bool remove(const std::shared_ptr<CommandContext>& context);
	bool rename(const std::shared_ptr<CommandContext>& context);
	bool navigate(const std::shared_ptr<CommandContext>& context);
	bool columns(const std::shared_ptr<CommandContext>& context);
	bool schemes(const std::shared_ptr<CommandContext>& context);
};

DirectoryExplorerCommand::DirectoryExplorerCommand(QObject* parent)
	: ICommand(parent)
	, d(std::make_unique<Private>(this)) {
}

DirectoryExplorerCommand::~DirectoryExplorerCommand() = default;

QString DirectoryExplorerCommand::help() const {
	return QStringLiteral(
		"directory-explorer [action=open][, id=<id>][, type=dual|single]"
		"[, left=<адрес>][, right=<адрес>][, active=left|right][, title=<заголовок>]\n"
		"directory-explorer action=list, path=<адрес>[, base=<адрес>]\n"
		"directory-explorer action=resolve, path=<адрес>[, base=<адрес>]\n"
		"directory-explorer action=copy, source=<адрес>, target=<каталог>[, overwrite=true]\n"
		"directory-explorer action=move, source=<адрес>, target=<каталог>[, overwrite=true]\n"
		"directory-explorer action=mkdir, path=<каталог>\n"
		"directory-explorer action=remove, path=<адрес>\n"
		"directory-explorer action=rename, path=<адрес>, name=<новое имя>\n"
		"directory-explorer action=navigate, id=<документ>, panel=left|right|main|active, path=<адрес>\n"
		"directory-explorer action=columns[, id=<документ>]\n"
		"directory-explorer action=schemes\n"
		"Адреса: file:///C:/dir, file://server/share, lan://server/share,"
		" zip://C:/a.zip!/dir, http://host/dir. Относительный путь разрешается"
		" от base или от текущего каталога процесса.");
}

bool DirectoryExplorerCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	auto* controller = context->commandController();
	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();

	if (action.isEmpty() || action == QLatin1String(kActionOpen)) {
		return d->open(context);
	}
	if (action == QLatin1String(kActionList)) {
		return d->list(context);
	}
	if (action == QLatin1String(kActionResolve)) {
		return d->resolveAddress(context);
	}
	if (action == QLatin1String(kActionCopy)) {
		return d->copy(context, false);
	}
	if (action == QLatin1String(kActionMove)) {
		return d->copy(context, true);
	}
	if (action == QLatin1String(kActionMkdir)) {
		return d->makeDirectory(context);
	}
	if (action == QLatin1String(kActionRemove)) {
		return d->remove(context);
	}
	if (action == QLatin1String(kActionRename)) {
		return d->rename(context);
	}
	if (action == QLatin1String(kActionNavigate)) {
		return d->navigate(context);
	}
	if (action == QLatin1String(kActionColumns)) {
		return d->columns(context);
	}
	if (action == QLatin1String(kActionSchemes)) {
		return d->schemes(context);
	}

	controller->printError(QStringLiteral("directory-explorer: неизвестное действие «%1»\n%2")
		.arg(action, help()));
	return false;
}

bool DirectoryExplorerCommand::Private::open(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	if (!controller) {
		return false;
	}
	auto* window = controller->mainWindow();
	if (!window) {
		controller->printError(QStringLiteral(
			"directory-explorer: главное окно недоступно"));
		return false;
	}

	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	QString error;
	auto leftText = context->variable(QStringLiteral("left")).toString().trimmed();
	auto rightText = context->variable(QStringLiteral("right")).toString().trimmed();
	if (!leftText.isEmpty()) {
		const auto address = resolve(context, leftText, error);
		if (!address) {
			controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
			return false;
		}
		leftText = address->toString();
	}
	if (!rightText.isEmpty()) {
		const auto address = resolve(context, rightText, error);
		if (!address) {
			controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
			return false;
		}
		rightText = address->toString();
	}

	auto id = context->variable(QStringLiteral("id")).toString().trimmed();
	const auto kind = context->variable(QStringLiteral("type")).toString()
		.trimmed().toLower();
	const bool single = kind == QLatin1String("single")
		|| kind == QLatin1String("single-explorer");
	if (id.isEmpty()) {
		id = single ? QStringLiteral("single-explorer")
			: QStringLiteral("dual-explorer");
	}

	const auto active = context->variable(QStringLiteral("active"))
		.toString().trimmed().toLower();

	QMap<QString, QString> arguments = {
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), single
			? QStringLiteral("single-explorer") : QStringLiteral("dual-explorer") },
		{ QStringLiteral("id"), id },
	};

	const auto title = context->variable(QStringLiteral("title")).toString();
	if (!title.isEmpty()) {
		arguments.insert(QStringLiteral("title"), title);
	}
	if (single) {
		if (!leftText.isEmpty()) {
			arguments.insert(QStringLiteral("location"), leftText);
		}
	}
	else {
		if (!leftText.isEmpty()) {
			arguments.insert(QStringLiteral("location.left"), leftText);
		}
		if (!rightText.isEmpty()) {
			arguments.insert(QStringLiteral("location.right"), rightText);
		}
		if (active == QLatin1String("left") || active == QLatin1String("right")) {
			arguments.insert(QStringLiteral("panel.active"), active);
		}
	}

	if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
		controller->printError(QStringLiteral(
			"directory-explorer: не удалось открыть документ"));
		return false;
	}

	controller->printSuccess(QStringLiteral("directory-explorer: открыт [%1]").arg(id));
	return true;
}

bool DirectoryExplorerCommand::Private::list(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	if (path.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: не задан path\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto address = resolve(context, path, error);
	if (!address) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	const auto entries = explorer->list(*address, error);
	if (!error.isEmpty()) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	ConsoleTable table({ QStringLiteral("Имя"), QStringLiteral("Размер"),
		QStringLiteral("Изменён"), QStringLiteral("Тип"), QStringLiteral("Адрес") });
	for (const auto& entry : entries) {
		table.addRow({
			entry.name,
			directorySizeText(entry),
			modifiedText(entry.modified),
			entry.type,
			entry.address.toString(),
		});
	}

	controller->print(QStringLiteral("directory-explorer: %1 — %2")
		.arg(nodeNarrative(*address))
		.arg(entries.size()));
	if (!table.isEmpty()) {
		printConsole(controller, table);
	}
	return true;
}

bool DirectoryExplorerCommand::Private::resolveAddress(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	if (path.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: не задан path\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto address = resolve(context, path, error);
	if (!address) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	ConsoleTable table({ QStringLiteral("Поле"), QStringLiteral("Значение") });
	table.addRow({ QStringLiteral("Scheme"), address->schemeName() });
	table.addRow({ QStringLiteral("Address"), address->toString() });
	table.addRow({ QStringLiteral("Display"), address->displayPath() });
	table.addRow({ QStringLiteral("Authority"), address->authority() });
	table.addRow({ QStringLiteral("Path"), address->path() });
	if (address->scheme() == DirectoryAddress::Scheme::Zip) {
		table.addRow({ QStringLiteral("Archive"), address->archivePath() });
		table.addRow({ QStringLiteral("Inner"), address->innerPath() });
	}
	if (const auto parent = address->parent()) {
		table.addRow({ QStringLiteral("Parent"), parent->toString() });
	}

	printConsole(controller, table);
	return true;
}

bool DirectoryExplorerCommand::Private::copy(
	const std::shared_ptr<CommandContext>& context, bool move) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	const auto sourceText = context->variable(QStringLiteral("source"))
		.toString().trimmed();
	const auto targetText = context->variable(QStringLiteral("target"))
		.toString().trimmed();
	if (sourceText.isEmpty() || targetText.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: нужны source и target\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto source = resolve(context, sourceText, error);
	if (!source) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}
	const auto target = resolve(context, targetText, error);
	if (!target) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	const bool overwrite = parseBool(context->variable(QStringLiteral("overwrite")));
	const bool ok = move
		? explorer->move(*source, *target, overwrite, error)
		: explorer->copy(*source, *target, overwrite, error);

	if (!ok) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	controller->printSuccess(QStringLiteral("directory-explorer: %1 %2 → %3")
		.arg(move ? QStringLiteral("перемещено") : QStringLiteral("скопировано"),
			source->displayPath(), target->displayPath()));
	return true;
}

bool DirectoryExplorerCommand::Private::makeDirectory(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	if (path.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: не задан path\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto address = resolve(context, path, error);
	if (!address) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	if (!explorer->createDirectory(*address, error)) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	controller->printSuccess(QStringLiteral("directory-explorer: создан каталог %1")
		.arg(address->displayPath()));
	return true;
}

bool DirectoryExplorerCommand::Private::remove(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	if (path.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: не задан path\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto address = resolve(context, path, error);
	if (!address) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	if (!explorer->remove(*address, error)) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	controller->printSuccess(QStringLiteral("directory-explorer: удалено %1")
		.arg(address->displayPath()));
	return true;
}

bool DirectoryExplorerCommand::Private::rename(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	const auto name = context->variable(QStringLiteral("name")).toString().trimmed();
	if (path.isEmpty() || name.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: нужны path и name\n%1").arg(q->help()));
		return false;
	}

	QString error;
	const auto address = resolve(context, path, error);
	if (!address) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	if (!explorer->rename(*address, name, error)) {
		controller->printError(QStringLiteral("directory-explorer: %1").arg(error));
		return false;
	}

	controller->printSuccess(QStringLiteral("directory-explorer: переименовано %1 → %2")
		.arg(address->displayPath(), name));
	return true;
}

bool DirectoryExplorerCommand::Private::navigate(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	if (!controller) {
		return false;
	}
	auto* window = controller->mainWindow();
	if (!window) {
		controller->printError(QStringLiteral(
			"directory-explorer: главное окно недоступно"));
		return false;
	}

	auto id = context->variable(QStringLiteral("id")).toString().trimmed();
	if (id.isEmpty()) {
		id = window->activeDocumentId();
	}
	if (id.isEmpty() || window->widgetKind(id) != MainWindow::WidgetKind::Document) {
		controller->printError(QStringLiteral(
			"directory-explorer: документ не найден: %1").arg(id));
		return false;
	}

	auto documentContext = window->documentContext(id);
	if (!documentContext) {
		controller->printError(QStringLiteral(
			"directory-explorer: контекст документа недоступен: %1").arg(id));
		return false;
	}

	const auto path = context->variable(QStringLiteral("path")).toString().trimmed();
	if (path.isEmpty()) {
		controller->printError(QStringLiteral(
			"directory-explorer: не задан path\n%1").arg(q->help()));
		return false;
	}

	auto panel = context->variable(QStringLiteral("panel")).toString().trimmed().toLower();
	if (panel.isEmpty() || panel == QLatin1String("active")) {
		panel = documentContext->variable(QStringLiteral("panel.active")).toString()
			.trimmed().toLower();
		if (panel.isEmpty()) {
			panel = QStringLiteral("left");
		}
	}

	QString addressVariable;
	if (panel == QLatin1String("left")) {
		addressVariable = QStringLiteral("location.left");
	}
	else if (panel == QLatin1String("right")) {
		addressVariable = QStringLiteral("location.right");
	}
	else if (panel == QLatin1String("main")) {
		addressVariable = QStringLiteral("location");
	}
	else {
		controller->printError(QStringLiteral(
			"directory-explorer: panel должен быть left, right, main или active"));
		return false;
	}

	// Документ разрешит относительный путь от текущего адреса панели.
	documentContext->setVariable(addressVariable, path);

	controller->printSuccess(QStringLiteral("directory-explorer: панель %1 → %2")
		.arg(panel, path));
	return true;
}

bool DirectoryExplorerCommand::Private::columns(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = DocumentsUiController::from(context);
	if (!controller) {
		return false;
	}
	auto* window = controller->mainWindow();
	if (!window) {
		controller->printError(QStringLiteral(
			"directory-explorer: главное окно недоступно"));
		return false;
	}

	auto id = context->variable(QStringLiteral("id")).toString().trimmed();
	if (id.isEmpty()) {
		id = window->activeDocumentId();
	}
	auto documentContext = window->documentContext(id);
	if (!documentContext || !documentContext->hasVariable(QStringLiteral("columns"))) {
		controller->printError(QStringLiteral(
			"directory-explorer: у документа нет конфигурации колонок: %1").arg(id));
		return false;
	}

	const auto document = QJsonDocument::fromJson(
		documentContext->variable(QStringLiteral("columns")).toString().toUtf8());
	if (!document.isArray()) {
		controller->printError(QStringLiteral(
			"directory-explorer: некорректная конфигурация колонок: %1").arg(id));
		return false;
	}

	ConsoleTable table({ QStringLiteral("#"), QStringLiteral("Alias"),
		QStringLiteral("Название"), QStringLiteral("Видима") });
	int order = 0;
	for (const auto& value : document.array()) {
		const auto object = value.toObject();
		const auto alias = object.value(QStringLiteral("alias")).toString();
		if (alias.isEmpty()) {
			continue;
		}
		table.addRow({
			QString::number(++order),
			alias,
			object.value(QStringLiteral("title")).toString(),
			object.value(QStringLiteral("visible")).toBool(true)
				? QStringLiteral("да") : QStringLiteral("нет"),
		});
	}

	controller->print(QStringLiteral("directory-explorer: колонки [%1]").arg(id));
	printConsole(controller, table);
	return true;
}

bool DirectoryExplorerCommand::Private::schemes(
	const std::shared_ptr<CommandContext>& context) {
	auto* controller = context->commandController();
	auto* explorer = service(context);
	if (!explorer) {
		controller->printError(QStringLiteral(
			"directory-explorer: сервис проводника недоступен"));
		return false;
	}

	ConsoleTable table({ QStringLiteral("Scheme"), QStringLiteral("Описание"),
		QStringLiteral("Пример") });
	table.addRow({ QStringLiteral("file"),
		QStringLiteral("Локальный диск (UNC — file://server/share)"),
		QStringLiteral("file:///C:/Windows") });
	table.addRow({ QStringLiteral("lan"),
		QStringLiteral("Сетевая папка, синоним net://"),
		QStringLiteral("lan://server/share/docs") });
	table.addRow({ QStringLiteral("zip"),
		QStringLiteral("Каталог внутри zip-архива (чтение)"),
		QStringLiteral("zip://C:/archives/data.zip!/docs") });
	table.addRow({ QStringLiteral("http"),
		QStringLiteral("Каталог на web-сервере (чтение)"),
		QStringLiteral("http://host/dir/") });
	table.addRow({ QStringLiteral("https"),
		QStringLiteral("То же по HTTPS"),
		QStringLiteral("https://host/dir/") });

	printConsole(controller, table);
	controller->print(QStringLiteral("directory-explorer: схемы: %1")
		.arg(explorer->schemes().join(QStringLiteral(", "))));
	return true;
}
