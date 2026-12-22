#pragma once
#include <QJsonObject>

/// Снимок окружения для манифеста отчёта: приложение, Qt, ОС, процессор,
/// память, локаль. Не зависит от GUI — подходит консольному серверу и
/// игровому клиенту.
class EnvironmentSnapshot {
public:
	static QJsonObject collect();
};
