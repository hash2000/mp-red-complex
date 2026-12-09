#pragma once
#include <QString>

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
/// Отсутствующий файл — не ошибка. Неизвестные ключи пропускаются.
bool load(const Resources& resources, const SystemOptionsRegistry& registry,
	CommandContext& context);

/// Сохранить текущие значения параметров в options.yaml.
bool save(const Resources& resources, const SystemOptionsRegistry& registry,
	const CommandContext& context);

} // namespace SystemOptionsStore
