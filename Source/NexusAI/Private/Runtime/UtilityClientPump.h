#pragma once

#include "AIRuntime/UtilityClientSession.h"

namespace Nexus::Utility
{
[[nodiscard]] bool RegisterUtilityClient(RuntimeSupport::TShared<FUtilityClientSession> Session);
void UnregisterUtilityClient(const RuntimeSupport::TShared<FUtilityClientSession>& Session);
void ShutdownUtilityClients();
}
