#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда `collab`: host/join/leave/status для совместных документов.
class CollabCommand final : public ICommand {
	Q_OBJECT

public:
	explicit CollabCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;
	bool execute(std::shared_ptr<CommandContext> context) override;
};
