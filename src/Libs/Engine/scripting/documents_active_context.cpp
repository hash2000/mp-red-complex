#include "Libs/Engine/scripting/documents_active_context.h"
#include "Libs/Engine/scripting/command_context.h"

#include <QVariantMap>

namespace DocumentsActiveContext {

QString variableName() {
	return QStringLiteral("documents.active.context");
}

QString namespaceKey() {
	return QStringLiteral("namespace");
}

void set(const std::shared_ptr<CommandContext>& globalContext, const QString& nameSpace) {
	if (!globalContext) {
		return;
	}

	QVariantMap value;
	value.insert(namespaceKey(), nameSpace);
	globalContext->setVariable(variableName(), value);
}

QString nameSpace(const std::shared_ptr<CommandContext>& globalContext) {
	if (!globalContext) {
		return {};
	}

	const auto value = globalContext->variable(variableName()).toMap();
	return value.value(namespaceKey()).toString().trimmed();
}

} // namespace DocumentsActiveContext
