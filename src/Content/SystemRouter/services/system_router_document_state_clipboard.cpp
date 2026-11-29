#include "Content/SystemRouter/services/system_router_document_state_clipboard.h"

SystemRouterDocumentStateClipboard::SystemRouterDocumentStateClipboard(QObject* parent)
	: QObject(parent) {
}

SystemRouterDocumentStateClipboard::~SystemRouterDocumentStateClipboard() = default;

QString SystemRouterDocumentStateClipboard::createRestoreCommand(QString* error) {
	if (error) {
		error->clear();
	}

	// Контекст-получатель не зашивается в текст: при выполнении команды
	// вместо {{destination-context-name}} подставляется значение переменной
	// контекста из одноимённого параметра узла.
	return QStringLiteral("variable action=set-many, context={{destination-context-name}}");
}
