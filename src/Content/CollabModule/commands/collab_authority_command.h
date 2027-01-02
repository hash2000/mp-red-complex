#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда `collab-authority`: состояние авторитета и заместители сервиса.
class CollabAuthorityCommand final : public ICommand {
	Q_OBJECT

public:
	explicit CollabAuthorityCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;
	bool execute(std::shared_ptr<CommandContext> context) override;
};
