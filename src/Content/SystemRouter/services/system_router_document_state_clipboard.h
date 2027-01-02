#pragma once
#include "Libs/EngineAbstractions/scripting/documents/i_document_state_clipboard.h"

#include <QObject>

/// Сохранение состояния документа в узле системного маршрутизатора.
///
/// Собирает скрипт, который перезаписывает переменные контекста значениями
/// из контекста выполнения. Скрипт — это значение свойства узла с mime-типом
/// `application/x-mp-command`, отдельных записей команд нет. Значения приходят
/// из параметров узла: при выполнении узла свойства с mime-типом
/// `application/x-mp-context-variable` становятся переменными контекста
/// команды.
///
/// Имя контекста-получателя в текст не зашивается: в скрипте стоит
/// `{{destination-context-name}}`, а узел хранит параметр
/// `destination-context-name` с mime-типом
/// `application/x-mp-context-variable-source` и значением
/// `documents.active.context`. При выполнении команды вместо него
/// подставляется контекст активного документа.
class SystemRouterDocumentStateClipboard final : public QObject, public IDocumentStateClipboard {
	Q_OBJECT
public:
	explicit SystemRouterDocumentStateClipboard(QObject* parent = nullptr);
	~SystemRouterDocumentStateClipboard() override;

	QString createRestoreCommand(QString* error = nullptr) override;
};
