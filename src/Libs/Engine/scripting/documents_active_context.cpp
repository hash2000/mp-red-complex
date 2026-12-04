#include "Libs/Engine/scripting/documents_active_context.h"
#include "Libs/Engine/scripting/command_context.h"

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

	QVariantMap value;
	value.insert(namespaceKey(), nameSpace);
	globalContext->setVariable(variableName(), value);
}

QString nameSpace(const std::shared_ptr<CommandContext>& globalContext) {
	if (!globalContext) {
		return {};
	}

	// Штатное значение переменной — объект с полем `namespace`.
	const auto value = globalContext->variable(variableName());
	if (value.metaType().id() == QMetaType::QVariantMap) {
		return value.toMap().value(namespaceKey()).toString().trimmed();
	}

	// Посторонняя запись (например, `variable action=set-many` из узла
	// роутера): строку трактуем как имя контекста, но предупреждаем —
	// инвариант нарушен, и MainWindow вернёт переменной прежний вид.
	const auto text = value.toString().trimmed();
	if (!text.isEmpty()) {
		qWarning() << "DocumentsActiveContext: ожидался объект с полем"
			<< namespaceKey() << ", записано значение" << value;
	}

	return text;
}

} // namespace DocumentsActiveContext
