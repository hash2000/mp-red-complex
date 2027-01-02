#include "Content/DiagnosticsModule/commands/diag_command.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Libs/Diag/log/log_service.h"
#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_print.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <cstdlib>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

constexpr auto kActionStatus = "status";
constexpr auto kActionLogs = "logs";
constexpr auto kActionBundle = "bundle";
constexpr auto kActionSend = "send";
constexpr auto kActionCrashTest = "crash-test";
constexpr auto kActionOpen = "open";

QString boolText(bool value) {
	return value ? QStringLiteral("да") : QStringLiteral("нет");
}

void printStatus(CommandController* controller, const DiagnosticsService& service) {
	const auto status = service.status();

	ConsoleTable table({ QStringLiteral("Параметр"), QStringLiteral("Значение") });
	table.addRow({ QStringLiteral("Приложение"), status.application });
	table.addRow({ QStringLiteral("Версия"), status.version });
	table.addRow({ QStringLiteral("Профиль"), status.profile });
	table.addRow({ QStringLiteral("Каталог журнала"), status.logDirectory });
	table.addRow({ QStringLiteral("Файлы журнала"), status.logFiles.join(QStringLiteral(", ")) });
	table.addRow({ QStringLiteral("Записей в буфере"),
		QStringLiteral("%1 из %2").arg(status.logRecords).arg(status.logCapacity) });
	table.addRow({ QStringLiteral("Журнал breadcrumbs"), status.breadcrumbJournal });
	table.addRow({ QStringLiteral("Каталог отчётов"), status.crashDirectory });
	table.addRow({ QStringLiteral("Обработчик падений"),
		status.outOfProcess ? QStringLiteral("внешний") : QStringLiteral("внутрипроцессный") });
	table.addRow({ QStringLiteral("WER LocalDumps"),
		status.werLocalDumpsConfigured
			? QStringLiteral("настроен: %1").arg(status.werDumpFolder)
			: QStringLiteral("не настроен") });
	table.addRow({ QStringLiteral("Дампов WER импортировано"), status.werImported });
	table.addRow({ QStringLiteral("OTLP: приёмник"),
		status.otlpEnabled
			? QStringLiteral("%1, период %2 с").arg(status.otlpEndpoint).arg(status.otlpIntervalSeconds)
			: QStringLiteral("выключен") });
	table.addRow({ QStringLiteral("OTLP: отправлено"),
		QStringLiteral("батчей %1, точек %2, ошибок %3")
			.arg(status.otlpBatches).arg(status.otlpPoints).arg(status.otlpFailures) });
	table.addRow({ QStringLiteral("Отчётов о падениях"), status.crashReports });
	table.addRow({ QStringLiteral("Последний сбой"),
		status.lastCrashKind.isEmpty()
			? QStringLiteral("нет")
			: QStringLiteral("%1: %2").arg(status.lastCrashKind, status.lastCrashSummary) });
	table.addRow({ QStringLiteral("Дамп"), status.lastCrashDump });
	table.addRow({ QStringLiteral("Отправка отчётов"),
		status.uploaderActive
			? status.uploaderEndpoint
			: QStringLiteral("выключена") });

	printConsole(controller, table);
}

} // namespace

DiagCommand::DiagCommand(QObject* parent)
	: ICommand(parent) {
}

QString DiagCommand::name() const {
	return QStringLiteral("diag");
}

QString DiagCommand::description() const {
	return QStringLiteral("Диагностика: состояние, журнал, архив, отправка отчётов");
}

QString DiagCommand::help() const {
	return QStringLiteral(
		"diag action=status|logs|bundle|send|crash-test|open[, lines=<n>][, path=<архив.zip>]\n"
		"  status     — состояние журнала и отчётов о падениях\n"
		"  logs       — последние записи журнала (lines, по умолчанию 50)\n"
		"  bundle     — собрать диагностический архив (path, по умолчанию <профиль>/diagnostics)\n"
		"  send       — отправить накопленные отчёты на приёмник\n"
		"  crash-test — намеренно уронить приложение и проверить отчёт о падении\n"
		"  open       — открыть документ «Диагностика»");
}

bool DiagCommand::execute(std::shared_ptr<CommandContext> context) {
	auto* controller = context->commandController();
	if (!controller) {
		return false;
	}

	auto* services = controller->services();
	auto* service = services ? services->get<DiagnosticsService>() : nullptr;
	if (!service) {
		controller->printError(QStringLiteral("diag: служба диагностики недоступна"));
		return false;
	}

	const auto action = context->variable(QStringLiteral("action"))
		.toString().trimmed().toLower();

	if (action.isEmpty() || action == QLatin1String(kActionStatus)) {
		printStatus(controller, *service);
		return true;
	}

	if (action == QLatin1String(kActionLogs)) {
		const auto lines = qBound(1, context->variable(QStringLiteral("lines"), 50).toInt(), 5000);
		const auto status = service->status();

		controller->print(QStringLiteral("Журнал: %1").arg(status.logDirectory));
		for (const auto& line : service->recentLogLines(lines)) {
			controller->print(line);
		}
		return true;
	}

	if (action == QLatin1String(kActionBundle)) {
		auto path = context->variable(QStringLiteral("path")).toString().trimmed();
		if (path.isEmpty()) {
			path = service->defaultBundlePath();
		}

		QString error;
		if (!service->buildBundle(path, &error)) {
			controller->printError(QStringLiteral("diag: %1").arg(error));
			return false;
		}

		controller->printSuccess(QStringLiteral("Диагностический архив: %1").arg(path));
		return true;
	}

	if (action == QLatin1String(kActionSend)) {
		if (!service->uploadPending()) {
			controller->printWarning(QStringLiteral(
				"diag: приёмник не настроен, задайте REDCOMPLEX_DIAG_UPLOAD_URL"));
			return false;
		}

		controller->printSuccess(QStringLiteral("diag: отправка отчётов запущена"));
		return true;
	}

	if (action == QLatin1String(kActionCrashTest)) {
		controller->printWarning(QStringLiteral(
			"diag: проверка отчёта о падении — приложение будет завершено"));

		if (auto* logService = service->log()) {
			logService->flush();
		}

#ifdef Q_OS_WIN
		RaiseException(0xC0000005u, 0, 0, nullptr);
#else
		std::abort();
#endif

		return false;
	}

	if (action == QLatin1String(kActionOpen)) {
		return controller->executeCommand(QStringLiteral("documents"), {
			{ QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("target"), QStringLiteral("diagnostics") },
		});
	}

	controller->printError(QStringLiteral("diag: неизвестное действие %1\n%2")
		.arg(action, help()));
	return false;
}
