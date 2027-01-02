#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда `collab-invite`: выпуск, список, отзыв и проверка приглашений.
class CollabInviteCommand final : public ICommand {
	Q_OBJECT

public:
	explicit CollabInviteCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;
	bool execute(std::shared_ptr<CommandContext> context) override;
};
