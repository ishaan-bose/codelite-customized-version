#include "clSettingsAccess.hpp"

namespace
{
clSettingsAccess* g_access = nullptr;
}

clSettingsAccess* clSettingsAccess::Get() { return g_access; }

void clSettingsAccess::Set(clSettingsAccess* access) { g_access = access; }
