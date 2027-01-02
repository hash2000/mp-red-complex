#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда модуля DirectoryExplorer: открытие проводника, навигация,
/// разбор адресов и файловые операции для скриптов.
class DirectoryExplorerCommand : public ICommand {
public:
	explicit DirectoryExplorerCommand(QObject* parent = nullptr);
	~DirectoryExplorerCommand() override;

	bool execute(std::shared_ptr<CommandContext> context) override;

	QString name() const override {
		return QStringLiteral("directory-explorer");
	}

	QString description() const override {
		return QStringLiteral("Проводник: две панели, адреса file/lan/zip/http");
	}

	QString help() const override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
