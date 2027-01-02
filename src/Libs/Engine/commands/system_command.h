#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Обслуживание рабочей конфигурации из консоли приложения:
/// `system action=check-reset` и `system action=hard-reset`.
///
/// Команда делает то же, что одноимённые параметры запуска, но не завершает
/// приложение: изменения конфигурации вступают в силу после перезапуска.
class SystemCommand : public ICommand {
public:
	explicit SystemCommand(QObject* parent = nullptr);
	~SystemCommand() override;

	bool execute(std::shared_ptr<CommandContext> context) override;

	QString name() const override;
	QString description() const override;
	QString help() const override;
};
