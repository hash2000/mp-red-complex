#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда `collab-service`: сервисы узла (создание, включение, удаление).
class CollabServiceCommand final : public ICommand {
	Q_OBJECT

public:
	explicit CollabServiceCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;
	bool execute(std::shared_ptr<CommandContext> context) override;
};
