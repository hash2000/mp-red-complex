#include "Content/TextEditorModule/commands/context_buffer_command_support.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QRegularExpression>

namespace ContextBufferCommands {

namespace {
/// Параметры команды — собственные переменные её контекста.
QVariant parameterValue(const std::shared_ptr<CommandContext>& context,
	const QString& name) {
	if (!context) {
		return QVariant();
	}

	return context->ownVariables().value(name);
}
} // namespace

std::shared_ptr<CommandContext> workingContext(
	const std::shared_ptr<CommandContext>& commandContext) {
	if (!commandContext) {
		return nullptr;
	}

	const QString requested = stringParameter(commandContext, QStringLiteral("context"));
	if (requested.trimmed().isEmpty()) {
		const auto parent = commandContext->parentContext();
		return parent ? parent : commandContext;
	}

	QString nameSpace = requested.trimmed();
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

int intParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, int defaultValue) {
	if (!hasParameter(context, name)) {
		return defaultValue;
	}

	return parameterValue(context, name).toInt();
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

QString defaultEncoding(const std::shared_ptr<CommandContext>& context) {
	if (!context) {
		return QStringLiteral("UTF-8");
	}

	const QString configured = context->variable(
		QStringLiteral("documents.text.encoding")).toString().trimmed();
	return configured.isEmpty() ? QStringLiteral("UTF-8") : configured;
}

bool textArgument(const std::shared_ptr<CommandContext>& context,
	QString& text, QString& error) {
	if (hasParameter(context, QStringLiteral("text"))) {
		text = stringParameter(context, QStringLiteral("text"));
		return true;
	}

	if (hasParameter(context, QStringLiteral("from"))) {
		const QString variableName = stringParameter(context, QStringLiteral("from"));
		if (variableName.isEmpty()) {
			error = QStringLiteral("Параметр from не задаёт имя переменной");
			return false;
		}

		if (!context->hasVariable(variableName)) {
			error = QStringLiteral("Переменная '%1' не найдена").arg(variableName);
			return false;
		}

		text = context->variable(variableName).toString();
		return true;
	}

	error = QStringLiteral("Не задан текст: укажите text=... или from=<переменная>");
	return false;
}

bool fail(const std::shared_ptr<CommandContext>& context, const QString& message) {
	if (context && context->commandController()) {
		context->commandController()->printError(message);
	}
	return false;
}

bool bufferNameArgument(const std::shared_ptr<CommandContext>& context,
	QString& name) {
	name = stringParameter(context, QStringLiteral("name")).trimmed();
	if (!name.isEmpty()) {
		return true;
	}

	return fail(context,
		QStringLiteral("Не задано имя буфера: укажите name=..."));
}

BufferWriteGuard::BufferWriteGuard(const std::shared_ptr<ContextBuffer>& buffer,
	const void* owner)
	: buffer(buffer)
	, owner(owner) {
	hasAccess = this->buffer && this->owner
		&& this->buffer->requestWriteAccess(this->owner);
}

BufferWriteGuard::~BufferWriteGuard() {
	if (hasAccess) {
		buffer->releaseWriteAccess(owner);
	}
}

bool BufferWriteGuard::acquired() const {
	return hasAccess;
}

} // namespace ContextBufferCommands
