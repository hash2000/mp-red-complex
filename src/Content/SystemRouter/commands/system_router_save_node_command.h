#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Открывает диалог сохранения состояния документа в узел SystemRouter.
///
/// Параметр `context` — namespace контекста документа. Диалог показывает
/// дерево узлов (с выбором базы и управлением узлами), переменные контекста
/// и параметры выбранного узла; сохранение записывает в узел команду
/// `documents action=create, target=<класс документа>` и отмеченные
/// переменные.
class SystemRouterSaveNodeCommand final : public ICommand {
public:
	explicit SystemRouterSaveNodeCommand(QObject* parent = nullptr);
	~SystemRouterSaveNodeCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;
};
