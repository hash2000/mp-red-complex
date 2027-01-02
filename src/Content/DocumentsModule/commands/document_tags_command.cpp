#include "Content/DocumentsModule/commands/document_tags_command.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QRegularExpression>
#include <QUuid>

#include <algorithm>

namespace {

const char* kActionOpen = "open";
const char* kActionList = "list";
const char* kActionSet = "set";

QStringList splitTags(const QString& text) {
	QStringList result;
	const auto parts = text.split(
		QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
	for (const auto& raw : parts) {
		const auto tag = raw.trimmed().toLower();
		if (!tag.isEmpty() && !result.contains(tag)) {
			result.append(tag);
		}
	}

	return result;
}

QString tagText(const QStringList& tags) {
	return tags.isEmpty() ? QStringLiteral("—") : tags.join(QStringLiteral(", "));
}

} // namespace

DocumentTagsCommand::DocumentTagsCommand(QObject* parent)
	: ICommand(parent) {
}

DocumentTagsCommand::~DocumentTagsCommand() = default;

QString DocumentTagsCommand::name() const {
	return QStringLiteral("document-tags");
}

QString DocumentTagsCommand::description() const {
	return QStringLiteral("Теги классов документов: просмотр, изменение и редактор");
}

QString DocumentTagsCommand::help() const {
	return QStringLiteral(
		"document-tags action=open[, class=<полное имя класса>]\n"
		"document-tags action=list[, class=<класс>]\n"
		"document-tags action=set, class=<класс>, tags=\"tag1, tag2\"\n"
		"open — открыть документ «Теги документов» (без class — первый тип).\n"
		"list — таблица классов и их тегов; class ограничивает вывод одним типом.\n"
		"set — заменить набор тегов класса.\n"
		"Теги хранятся в базе documents и привязаны к полному имени класса.\n"
		"Тег buffer-editor помечает редакторы текстового буфера: по нему "
		"fetch-api фильтрует список документов для правки тела запроса.");
}

bool DocumentTagsCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	auto* controller = context->commandController();
	auto* services = controller->services();
	auto* tagsService = services ? services->get<IDocumentTags>() : nullptr;
	if (!tagsService) {
		controller->printError(QStringLiteral(
			"document-tags: сервис тегов недоступен"));
		return false;
	}

	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();
	const auto className = context->variable(QStringLiteral("class"))
		.toString().trimmed();

	if (action == QLatin1String(kActionSet)) {
		if (className.isEmpty()) {
			controller->printError(QStringLiteral(
				"document-tags: для action=set нужен class"));
			return false;
		}

		const auto tags = splitTags(context->variable(QStringLiteral("tags")).toString());
		QString error;
		if (!tagsService->setTagsForClass(className, tags, &error)) {
			controller->printError(QStringLiteral("document-tags: %1").arg(error));
			return false;
		}

		controller->printSuccess(QStringLiteral("document-tags: %1 — %2")
			.arg(className, tagText(tags)));
		return true;
	}

	if (action.isEmpty() || action == QLatin1String(kActionOpen)) {
		auto* ui = DocumentsUiController::from(controller);
		auto* registry = ui ? ui->widgets() : nullptr;
		if (!registry) {
			controller->printError(QStringLiteral(
				"document-tags: реестр документов недоступен"));
			return false;
		}

		const auto arguments = QMap<QString, QString>{
			{ QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("target"), QStringLiteral("document-tags") },
			{ QStringLiteral("id"),
				QUuid::createUuid().toString(QUuid::WithoutBraces) },
			{ QStringLiteral("class"), className },
			{ QStringLiteral("title"), QStringLiteral("Теги документов") },
		};
		if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
			controller->printError(QStringLiteral(
				"document-tags: не удалось открыть редактор тегов"));
			return false;
		}

		return true;
	}

	if (action != QLatin1String(kActionList)) {
		controller->printError(QStringLiteral(
			"document-tags: неизвестное действие «%1»\n%2").arg(action, help()));
		return false;
	}

	ConsoleTable table({ QStringLiteral("Class"), QStringLiteral("xtype"),
		QStringLiteral("Tags") });
	auto* ui = DocumentsUiController::from(controller);
	auto* registry = ui ? ui->widgets() : nullptr;
	if (registry) {
		auto types = registry->types();
		std::sort(types.begin(), types.end(), [](const auto& left, const auto& right) {
			return QString::localeAwareCompare(left.className, right.className) < 0;
		});
		for (const auto& type : types) {
			if (!className.isEmpty()
				&& type.className.compare(className, Qt::CaseInsensitive) != 0) {
				continue;
			}
			table.addRow({ type.className, type.xtype,
				tagText(tagsService->tagsForClass(type.className)) });
		}
	}

	if (table.isEmpty()) {
		controller->print(QStringLiteral("document-tags: нет классов"));
	}
	else {
		printConsole(controller, table);
	}

	return true;
}
