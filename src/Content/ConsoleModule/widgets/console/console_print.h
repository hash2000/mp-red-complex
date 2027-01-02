#pragma once

#include "Content/ConsoleModule/widgets/console/console_table.h"
#include "Content/ConsoleModule/widgets/console/console_json.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QString>

/// Печать таблицы/JSON в консоль команд: форматирование живёт в ConsoleModule,
/// а CommandController принимает уже готовый HTML (никакой обратной зависимости).
inline void printConsole(CommandController* controller, const ConsoleTable& table,
	const QString& styleClass = QStringLiteral("info")) {
	if (!controller) {
		return;
	}
	const QString html = table.toHtml();
	if (!html.isEmpty()) {
		controller->print(html, styleClass, kCommandPrintStyle_Table);
	}
}

inline void printConsole(CommandController* controller, const ConsoleJson& json,
	const QString& styleClass = QStringLiteral("info")) {
	if (!controller) {
		return;
	}
	const QString html = json.toHtml();
	if (!html.isEmpty()) {
		controller->print(html, styleClass, kCommandPrintStyle_Json);
	}
}
