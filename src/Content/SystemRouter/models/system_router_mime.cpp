#include "Content/SystemRouter/models/system_router_mime.h"

namespace {

bool hasMime(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

} // namespace

namespace SystemRouterMime {

bool isCommandProperty(const QStringList& mimeTypes) {
	// В code-editor открывается только скрипт команды: значение такого
	// свойства — GUID записи commands. Значения параметров и контекстных
	// переменных хранятся в свойстве как есть и редактируются обычным
	// редактором значения.
	return hasMime(mimeTypes, kCommand);
}

} // namespace SystemRouterMime
