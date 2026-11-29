#pragma once

/// Имена типа, базы по умолчанию и таблиц модуля SystemRouter.
namespace SystemRouterDb {
/// Тип базы: описывает схему узлов, шифрование и WAL.
inline constexpr const char* kType = "system_router";
/// База по умолчанию для этого типа: имя совпадает с типом.
inline constexpr const char* kDatabase = "system_router";
inline constexpr const char* kNodesTable = "nodes";
} // namespace SystemRouterDb
