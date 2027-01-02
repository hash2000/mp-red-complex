#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"
#include <memory>

class UsersCommand : public ICommand {
	Q_OBJECT
public:
	UsersCommand(QObject* parent = nullptr);
	~UsersCommand() override;

	bool execute(std::shared_ptr<CommandContext> context) override;

	QString name() const override { return "users"; }
	QString description() const override { return "Operations with users"; }
	QString help() const override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
