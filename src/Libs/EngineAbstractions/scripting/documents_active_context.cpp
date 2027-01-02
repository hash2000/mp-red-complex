#include "Libs/EngineAbstractions/scripting/documents_active_context.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"

#include <QDebug>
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

	// Активным может быть только один документ, поэтому значение — строка
	// с полным именем контекста, а не объект с полем `namespace`.
	globalContext->setVariable(variableName(), nameSpace);
	// Сбрасываем mime-тип прежнего объекта: переменная — обычная строка.
	globalContext->setVariableMimeType(variableName(), QStringLiteral("text/plane"));
}

QString nameSpace(const std::shared_ptr<CommandContext>& globalContext) {
	if (!globalContext) {
		return {};
	}

	const auto value = globalContext->variable(variableName());
	if (value.metaType().id() == QMetaType::QString) {
		return value.toString().trimmed();
	}

	// Совместимость со старыми узлами, где значение было объектом.
	if (value.metaType().id() == QMetaType::QVariantMap) {
		qWarning() << "DocumentsActiveContext: устаревший объект вместо строки";
		return value.toMap().value(namespaceKey()).toString().trimmed();
	}

	return value.toString().trimmed();
}

} // namespace DocumentsActiveContext
