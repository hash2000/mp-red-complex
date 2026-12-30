#pragma once
#include <QString>
#include <QStringList>

class CommandContext;
class Resources;
class SystemOptionsRegistry;

/// Пользовательские значения системных параметров в профиле.
///
/// Хранятся отдельно от appearance.yaml: `<профиль>/options.yaml`. Ключ —
/// имя переменной глобального контекста (`documents.text.*` и т. п.).
namespace SystemOptionsStore {

QString filePath(const Resources& resources);

/// Прочитать сохранённые значения и записать их в глобальный контекст.
/// Отсутствующий файл — не ошибка. Неизвестные ключи и имена из excludedNames
/// пропускаются (excludedNames — параметры, значение которых при смене профиля
/// сохраняется сессионным, например collab.enabled).
bool load(const Resources& resources, const SystemOptionsRegistry& registry,
	CommandContext& context, const QStringList& excludedNames = {});

/// Сохранить текущие значения параметров в options.yaml.
bool save(const Resources& resources, const SystemOptionsRegistry& registry,
	const CommandContext& context);

} // namespace SystemOptionsStore
