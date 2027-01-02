#include "Content/SystemRouter/models/system_router_script.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_processor.h"
#include "Libs/EngineAbstractions/scripting/documents_active_context.h"

#include <QObject>
#include <QStringList>
#include <QUuid>

#include <optional>

namespace {

bool hasMimeType(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

/// Значение переменной-источника: свойство хранит имя переменной контекста
/// (например, `documents.active.context`). У дескрипторов контекста полное имя
/// лежит в поле `namespace` (см. DocumentsActiveContext), у остальных значение
/// берётся как есть. Пустое значение считается отсутствующим.
std::optional<QVariant> resolveContextVariable(const std::shared_ptr<CommandContext>& context,
	const QString& name) {
	if (!context || name.isEmpty() || !context->hasVariable(name)) {
		return std::nullopt;
	}

	const auto value = context->variable(name);
	if (value.metaType().id() == QMetaType::QVariantMap) {
		const auto nameSpace = value.toMap()
			.value(DocumentsActiveContext::namespaceKey()).toString().trimmed();
		if (nameSpace.isEmpty()) {
			return std::nullopt;
		}

		return QVariant(nameSpace);
	}

	if (value.toString().trimmed().isEmpty()) {
		return std::nullopt;
	}

	return value;
}

/// Переносит параметры узла в контекст выполнения: `CommandProcessor`
/// подставляет их значения в блоки `{{имя}}` скрипта.
bool applyNodeProperties(const TreeNodePtr& node,
	const std::shared_ptr<CommandContext>& sourceContext,
	const std::shared_ptr<CommandContext>& executionContext,
	CommandController* controller) {
	if (!node) {
		return true;
	}

	const auto properties = node->properties();
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		const auto mimeTypes = node->propertyMimeTypes(it.key());
		if (hasMimeType(mimeTypes, SystemRouterMime::kCommand)) {
			continue;
		}

		if (hasMimeType(mimeTypes, SystemRouterMime::kContextVariableSource)) {
			// Значение свойства — имя переменной контекста; в контекст
			// выполнения попадает её значение.
			const auto sourceName = it.value().toString().trimmed();
			const auto sourceValue = resolveContextVariable(sourceContext, sourceName);
			if (!sourceValue.has_value()) {
				controller->printError(QObject::tr("В контексте нет переменной: %1")
					.arg(sourceName));
				return false;
			}

			executionContext->setVariable(it.key(), *sourceValue);
			executionContext->setVariableMimeTypes(it.key(),
				sourceContext->variableMimeTypes(sourceName));
			continue;
		}

		if (hasMimeType(mimeTypes, SystemRouterMime::kCommandParameter)
			|| hasMimeType(mimeTypes, SystemRouterMime::kContextVariable)) {
			executionContext->setVariable(it.key(), it.value());
			executionContext->setVariableMimeTypes(it.key(), mimeTypes);
		}
	}

	return true;
}

} // namespace

namespace SystemRouterScript {

QList<SystemRouterScriptPreview> forNode(const TreeNodePtr& node) {
	QList<SystemRouterScriptPreview> result;
	if (!node) {
		return result;
	}

	const auto properties = node->properties();
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		const auto mimeTypes = node->propertyMimeTypes(it.key());
		if (!hasMimeType(mimeTypes, SystemRouterMime::kCommand)) {
			continue;
		}

		SystemRouterScriptPreview preview;
		preview.propertyName = it.key();

		// Скрипт — это само значение свойства; отдельной записи команды нет.
		preview.script = it.value().toString();
		if (preview.script.trimmed().isEmpty()) {
			preview.error = QObject::tr("Скрипт не задан");
		}

		result.append(preview);
	}

	return result;
}

bool execute(const TreeNodePtr& node, const SystemRouterScriptPreview& preview,
	const std::shared_ptr<CommandContext>& context, CommandController* controller) {
	if (!controller) {
		return false;
	}

	if (!context) {
		controller->printError(QStringLiteral("Не удалось выполнить скрипт: контекст недоступен"));
		return false;
	}

	if (!preview.error.isEmpty()) {
		controller->printError(preview.error);
		return false;
	}

	auto* processor = controller->commandProcessor();
	if (!processor) {
		controller->printError(QStringLiteral("Процессор команд недоступен"));
		return false;
	}

	// Контекст выполнения — дочерний к глобальному контексту, а не к
	// документу, из которого открыт узел. Команды SystemRouter запускаются
	// от приложения: созданный ими документ должен получить контекст
	// `.documents.{id}`, а не `.documents.{просмотр}.documents.{id}`.
	// Параметры узла переносятся в этот контекст отдельно
	// (applyNodeProperties), поэтому их видимость не теряется.
	auto root = controller->globalContext();
	if (!root) {
		controller->printError(QStringLiteral(
			"Не удалось выполнить скрипт: глобальный контекст недоступен"));
		return false;
	}

	auto executionContext = root->createScopedContext(
		QStringLiteral("system-router-command-%1")
			.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

	if (!applyNodeProperties(node, context, executionContext, controller)) {
		return false;
	}

	if (!processor->execute(preview.script, executionContext)) {
		controller->printError(QStringLiteral("Не удалось выполнить скрипт «%1»")
			.arg(preview.propertyName));
		return false;
	}

	return true;
}

} // namespace SystemRouterScript
