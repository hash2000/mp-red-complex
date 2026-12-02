#pragma once
#include "Libs/BaseWidgets/properties/property_mime.h"

/// Mime-типы маршрутизатора: связь узла с командой и параметры скрипта.
namespace SystemRouterMime {
inline constexpr const char* kCommand = PropertyMimeType::kCommand;
inline constexpr const char* kCommandParameter = PropertyMimeType::kCommandParameter;
inline constexpr const char* kShared = PropertyMimeType::kShared;
inline constexpr const char* kContextVariable = PropertyMimeType::kContextVariable;
/// Значение свойства — имя переменной контекста: при выполнении вместо него
/// подставляется значение этой переменной.
inline constexpr const char* kContextVariableSource = PropertyMimeType::kContextVariableSource;
/// Секретный параметр: в просмотре узла виден, значение — нет.
inline constexpr const char* kSecret = PropertyMimeType::kSecret;
/// Скрытый параметр: в просмотре узла не отображается.
inline constexpr const char* kHidden = PropertyMimeType::kHidden;
/// Параметр свёрнут в просмотре узла: показано только название.
inline constexpr const char* kCollapsed = PropertyMimeType::kCollapsed;
/// Параметр развёрнут в просмотре узла (по умолчанию параметр развёрнут).
inline constexpr const char* kExpanded = PropertyMimeType::kExpanded;

/// Свойство — ссылка на команду: значение открывается в code-editor как
/// скрипт команды. Значения остальных свойств редактируются по mime-типам.
bool isCommandProperty(const QStringList& mimeTypes);
} // namespace SystemRouterMime
