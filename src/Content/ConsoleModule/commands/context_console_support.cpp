#include "Content/ConsoleModule/commands/context_console_support.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QDomDocument>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>

namespace ConsoleContextCommands {

namespace {
bool containsMimeType(const QStringList& mimeTypes, const QString& mimeType) {
	return mimeTypes.contains(mimeType, Qt::CaseInsensitive);
}
} // namespace

QVariant parameterValue(const std::shared_ptr<CommandContext>& context,
	const QString& name) {
	if (!context) {
		return QVariant();
	}

	return context->ownVariables().value(name);
}

std::shared_ptr<CommandContext> workingContext(
	const std::shared_ptr<CommandContext>& commandContext) {
	if (!commandContext) {
		return nullptr;
	}

	const QString requested = stringParameter(commandContext,
		QStringLiteral("context")).trimmed();
	if (requested.isEmpty()) {
		const auto parent = commandContext->parentContext();
		return parent ? parent : commandContext;
	}

	QString nameSpace = requested;
	if (!nameSpace.startsWith(QLatin1Char('.'))) {
		nameSpace.prepend(QLatin1Char('.'));
	}

	return commandContext->context(nameSpace);
}

bool hasParameter(const std::shared_ptr<CommandContext>& context, const QString& name) {
	return context && context->ownVariables().contains(name);
}

QString stringParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, const QString& defaultValue) {
	if (!hasParameter(context, name)) {
		return defaultValue;
	}

	return parameterValue(context, name).toString();
}

bool boolParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, bool defaultValue) {
	if (!hasParameter(context, name)) {
		return defaultValue;
	}

	const QVariant value = parameterValue(context, name);
	if (value.typeId() == QMetaType::Bool) {
		return value.toBool();
	}

	const QString text = value.toString().trimmed().toLower();
	if (text.isEmpty()) {
		return true;
	}

	return text == QLatin1String("true") || text == QLatin1String("1")
		|| text == QLatin1String("yes") || text == QLatin1String("on")
		|| text == QLatin1String("да");
}

QStringList mimeTypesParameter(const std::shared_ptr<CommandContext>& context,
	const QStringList& defaultValue) {
	if (!hasParameter(context, QStringLiteral("mime"))) {
		return defaultValue;
	}

	const QString raw = stringParameter(context, QStringLiteral("mime"));
	QStringList result;
	const auto parts = raw.split(QRegularExpression(QStringLiteral("[\\s,;|]+")),
		Qt::SkipEmptyParts);
	for (const QString& part : parts) {
		const QString mime = part.trimmed();
		if (mime.isEmpty() || result.contains(mime, Qt::CaseInsensitive)) {
			continue;
		}
		result.append(mime);
	}

	return result;
}

QVariant parseValue(const QString& text, const QStringList& mimeTypes) {
	if (containsMimeType(mimeTypes, QStringLiteral("application/x-boolean"))) {
		const QString normalized = text.trimmed().toLower();
		return normalized == QLatin1String("true") || normalized == QLatin1String("1")
			|| normalized == QLatin1String("yes") || normalized == QLatin1String("on")
			|| normalized == QLatin1String("да");
	}

	if (containsMimeType(mimeTypes, QStringLiteral("application/x-integer"))) {
		return text.trimmed().toLongLong();
	}

	if (containsMimeType(mimeTypes, QStringLiteral("application/x-number"))) {
		return text.trimmed().toDouble();
	}

	if (containsMimeType(mimeTypes, QStringLiteral("application/json"))) {
		QJsonParseError error;
		const auto document = QJsonDocument::fromJson(text.toUtf8(), &error);
		if (error.error == QJsonParseError::NoError && !document.isNull()) {
			return QVariant::fromValue(document);
		}
	}

	return text;
}

QString valueText(const QVariant& value, const QStringList& mimeTypes) {
	if (containsMimeType(mimeTypes, QStringLiteral("application/json"))) {
		const auto document = value.toJsonDocument();
		if (!document.isNull()) {
			return QString::fromUtf8(document.toJson(QJsonDocument::Indented));
		}
	}

	if (containsMimeType(mimeTypes, QStringLiteral("application/xml"))) {
		const auto document = value.value<QDomDocument>();
		if (!document.isNull()) {
			return document.toString();
		}
	}

	if (containsMimeType(mimeTypes, QStringLiteral("text/x-ini"))) {
		const auto values = value.value<QMap<QString, QVariant>>();
		QStringList lines;
		for (auto it = values.cbegin(); it != values.cend(); ++it) {
			lines.append(QStringLiteral("%1 = %2")
				.arg(it.key(), it.value().toString()));
		}
		return lines.join(QLatin1Char('\n'));
	}

	// Объект (например, `documents.active.context`) — это QVariantMap, у него
	// нет текстового представления: выводим данные компактным JSON, как при
	// подстановке структур в параметры команд.
	if (value.typeId() == QMetaType::QVariantMap) {
		const auto document = QJsonDocument::fromVariant(value);
		if (!document.isNull()) {
			return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
		}
	}

	if (value.typeId() == QMetaType::Bool) {
		return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	}

	if (value.typeId() == QMetaType::QStringList) {
		return value.toStringList().join(QLatin1Char('\n'));
	}

	if (value.typeId() == QMetaType::QVariantList) {
		QStringList parts;
		for (const auto& item : value.toList()) {
			parts.append(item.toString());
		}
		return parts.join(QStringLiteral(", "));
	}

	return value.toString();
}

QString mimeTypeText(const QStringList& mimeTypes) {
	return mimeTypes.join(QStringLiteral(", "));
}

bool fail(const std::shared_ptr<CommandContext>& context, const QString& message) {
	if (context && context->commandController()) {
		context->commandController()->printError(message);
	}
	return false;
}

} // namespace ConsoleContextCommands
