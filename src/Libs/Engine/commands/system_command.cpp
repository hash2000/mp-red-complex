#include "Libs/Engine/commands/system_command.h"

#include "Libs/Engine/configuration/configuration_updater.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

namespace {

const QString kHardResetAction = QStringLiteral("hard-reset");
const QString kCheckResetAction = QStringLiteral("check-reset");

bool isHardResetAction(const QString& action) {
	return action == kHardResetAction || action == QStringLiteral("hard");
}

bool isCheckResetAction(const QString& action) {
	return action == kCheckResetAction || action == QStringLiteral("check");
}

} // namespace

SystemCommand::SystemCommand(QObject* parent)
	: ICommand(parent) {
}

SystemCommand::~SystemCommand() = default;

QString SystemCommand::name() const {
	return QStringLiteral("system");
}

QString SystemCommand::description() const {
	return QStringLiteral("Обслуживание рабочей конфигурации приложения");
}

QString SystemCommand::help() const {
	return QStringLiteral(
		"system action=check-reset\n"
		"system action=hard-reset\n"
		"check-reset — скопировать в рабочую конфигурацию только файлы, которые "
		"есть в Configurations; лишние файлы не удаляются.\n"
		"hard-reset — архивировать текущую конфигурацию, затем привести рабочую "
		"копию к Configurations: обновить все файлы и удалить лишние. "
		"Версии не сравниваются.\n"
		"Пользовательские данные (data, users, profiles, backups, tools, "
		"databases.yaml) не затрагиваются. Изменения вступают в силу после "
		"перезапуска приложения.");
}

bool SystemCommand::execute(std::shared_ptr<CommandContext> context) {
	const auto controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	const auto action = context->variable(QStringLiteral("action")).toString()
		.trimmed().toLower();
	if (action.isEmpty()) {
		controller->printError(QStringLiteral("Использование: %1").arg(help()));
		return false;
	}

	ConfigurationUpdater::Mode mode = ConfigurationUpdater::Mode::CheckReset;
	if (isHardResetAction(action)) {
		mode = ConfigurationUpdater::Mode::HardReset;
	}
	else if (isCheckResetAction(action)) {
		mode = ConfigurationUpdater::Mode::CheckReset;
	}
	else {
		controller->printError(QStringLiteral("Неизвестное действие system: «%1». "
			"Доступны check-reset и hard-reset.").arg(action));
		return false;
	}

	const auto reference = controller->resources()->Directories.get(
		QStringLiteral("path.configurations"));
	if (!reference) {
		controller->printError(QStringLiteral(
			"Каталог эталонной конфигурации Configurations не найден. "
			"Он должен лежать рядом с исполняемым файлом."));
		return false;
	}

	const auto working = controller->resources()->Directories.get(
		QStringLiteral("path.profile"));
	if (!working) {
		controller->printError(QStringLiteral(
			"Каталог рабочей конфигурации профиля не задан."));
		return false;
	}

	ConfigurationUpdater updater(*reference, *working);
	const auto result = updater.apply(mode);
	if (!result.success) {
		controller->printError(result.description());
		return false;
	}

	controller->printSuccess(result.description());
	controller->printWarning(QStringLiteral(
		"Изменения конфигурации вступят в силу после перезапуска приложения."));
	return true;
}
