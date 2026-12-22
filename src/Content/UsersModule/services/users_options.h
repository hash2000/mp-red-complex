#pragma once

class SystemOptionsRegistry;

namespace UsersOptions {
inline constexpr const char* kAuthKdfOpsLimit = "auth.kdf.opslimit";
inline constexpr const char* kAuthKdfMemLimit = "auth.kdf.memlimit";

void registerUsersSystemOptions(SystemOptionsRegistry& registry);
}
