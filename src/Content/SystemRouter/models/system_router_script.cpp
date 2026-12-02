#include "Content/SystemRouter/models/system_router_script.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/scripting/documents_active_context.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <optional>

namespace {

QString formatMimeType(const QStringList& mimeTypes) {
	for (const auto& raw : mimeTypes) {
		const auto mime = raw.trimmed().toLower();
		if (mime.isEmpty()
			|| mime == QLatin1String(SystemRouterMime::kCommand)
			|| mime == QLatin1String(SystemRouterMime::kCommandParameter)
			|| mime == QLatin1String(SystemRouterMime::kShared)
			|| mime == QLatin1String(SystemRouterMime::kContextVariable)
			|| mime == QLatin1String(SystemRouterMime::kContextVariableSource)) {
			continue;
		}

		return mime;
	}

	return QString::fromLatin1(PropertyMimeType::kText);
}

bool hasMimeType(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

QString quotedValue(const QString& value) {
	QString escaped = value;
	escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
	escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
	escaped.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
	escaped.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
	escaped.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
	return QStringLiteral("\"%1\"").arg(escaped);
}

QString textValue(const QVariant& value) {
	const auto type = value.metaType().id();
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		return QString::fromUtf8(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
	}
	if (type == QMetaType::QByteArray) {
		return QString::fromUtf8(value.toByteArray());
	}

	return value.toString();
}

QString jsonValue(const QVariant& value) {
	const auto type = value.metaType().id();
	QString result;
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		result = QString::fromUtf8(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
	}
	else if (type == QMetaType::QString) {
		result = value.toString();
	}
	else {
		const auto json = QJsonValue::fromVariant(value);
		if (json.isObject()) {
			result = QString::fromUtf8(QJsonDocument(json.toObject()).toJson(QJsonDocument::Compact));
		}
		else if (json.isArray()) {
			result = QString::fromUtf8(QJsonDocument(json.toArray()).toJson(QJsonDocument::Compact));
		}
		else {
			result = value.toString();
		}
	}

	return result.isEmpty() ? QStringLiteral("\"\"") : result;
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

} // namespace

namespace SystemRouterScript {

QList<SystemRouterScriptPreview> forNode(const TreeNodePtr& node,
	const std::shared_ptr<CommandContext>& context) {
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
		const auto script = it.value().toString();
		if (script.trimmed().isEmpty()) {
			preview.error = QObject::tr("Скрипт не задан");
			result.append(preview);
			continue;
		}

		preview.renderedScript = render(script, node, context,
			&preview.missingParameters, &preview.unresolvedContextVariables);
		if (!preview.unresolvedContextVariables.isEmpty()) {
			preview.error = QObject::tr("В контексте нет переменной: %1")
				.arg(preview.unresolvedContextVariables.join(QStringLiteral(", ")));
		}
		result.append(preview);
	}

	return result;
}

QString render(const QString& script, const TreeNodePtr& node,
	const std::shared_ptr<CommandContext>& context,
	QStringList* missingParameters, QStringList* unresolvedContextVariables) {
	static const QRegularExpression expression(QStringLiteral(R"(\{\{\s*([^{}]+?)\s*\}\})"));

	QString result;
	int last = 0;
	QSet<QString> missing;
	QSet<QString> unresolved;

	auto iterator = expression.globalMatch(script);
	while (iterator.hasNext()) {
		const auto match = iterator.next();
		result += script.mid(last, match.capturedStart() - last);

		const auto name = match.captured(1).trimmed();
		bool found = false;
		bool unresolvedSource = false;
		if (node) {
			const auto properties = node->properties();
			const auto property = properties.constFind(name);
			if (property != properties.constEnd()) {
				const auto mimeTypes = node->propertyMimeTypes(name);
				if (hasMimeType(mimeTypes, SystemRouterMime::kCommandParameter)) {
					result += formatParameterValue(mimeTypes, property.value());
					found = true;
				}
				else if (hasMimeType(mimeTypes, SystemRouterMime::kContextVariableSource)) {
					// Значение свойства — имя переменной контекста; вместо
					// параметра подставляется значение этой переменной.
					unresolvedSource = true;
					const auto sourceName = property.value().toString().trimmed();
					const auto sourceValue = resolveContextVariable(context, sourceName);
					if (sourceValue.has_value()) {
						const auto sourceMimeTypes = context->variableMimeTypes(sourceName);
						result += formatParameterValue(sourceMimeTypes, *sourceValue);
						found = true;
					}
					else if (!unresolved.contains(sourceName)) {
						unresolved.insert(sourceName);
						if (unresolvedContextVariables) {
							unresolvedContextVariables->append(sourceName);
						}
					}
				}
			}
		}

		if (!found) {
			result += QStringLiteral("<<undefined>>");
			if (!unresolvedSource && !missing.contains(name)) {
				missing.insert(name);
				if (missingParameters) {
					missingParameters->append(name);
				}
			}
		}

		last = match.capturedEnd();
	}

	result += script.mid(last);
	return result;
}

QString formatParameterValue(const QStringList& mimeTypes, const QVariant& value) {
	const auto mime = formatMimeType(mimeTypes);

	if (mime == QLatin1String(PropertyMimeType::kBoolean)) {
		return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	}

	if (mime == QLatin1String(PropertyMimeType::kInteger)) {
		return QString::number(value.toLongLong());
	}

	if (mime == QLatin1String(PropertyMimeType::kNumber)) {
		return QString::number(value.toDouble(), 'g', 15);
	}

	if (mime == QLatin1String(PropertyMimeType::kMultiline)) {
		return QStringLiteral("<<text>>%1<</text>>").arg(textValue(value));
	}

	if (mime == QLatin1String(PropertyMimeType::kJson)) {
		return QStringLiteral("<<json>>%1<</json>>").arg(jsonValue(value));
	}

	if (mime == QLatin1String(PropertyMimeType::kXml) || mime == QLatin1String("text/xml")) {
		return QStringLiteral("<<xml>>%1<</xml>>").arg(textValue(value));
	}

	if (mime == QLatin1String("text/x-ini")) {
		return QStringLiteral("<<ini>>%1<</ini>>").arg(textValue(value));
	}

	if (mime == QLatin1String(PropertyMimeType::kColor)) {
		if (value.metaType().id() == QMetaType::QColor) {
			return quotedValue(value.value<QColor>().name(QColor::HexArgb));
		}
		return quotedValue(value.toString());
	}

	return quotedValue(textValue(value));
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

	// Параметры с application/x-mp-context-variable передаются в контекст
	// команды как переменные, а не подставляются в текст скрипта.
	auto executionContext = context->createScopedContext(
		QStringLiteral("system-router-command-%1")
			.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
	if (node) {
		const auto properties = node->properties();
		for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
			const auto mimeTypes = node->propertyMimeTypes(it.key());
			if (!hasMimeType(mimeTypes, SystemRouterMime::kContextVariable)) {
				continue;
			}

			executionContext->setVariable(it.key(), it.value());
			executionContext->setVariableMimeTypes(it.key(), mimeTypes);
		}
	}

	if (!preview.missingParameters.isEmpty()) {
		controller->printWarning(QStringLiteral("Не найдены параметры: %1")
			.arg(preview.missingParameters.join(QStringLiteral(", "))));
	}

	if (!processor->execute(preview.renderedScript, executionContext)) {
		controller->printError(QStringLiteral("Не удалось выполнить скрипт «%1»")
			.arg(preview.propertyName));
		return false;
	}

	return true;
}

} // namespace SystemRouterScript
