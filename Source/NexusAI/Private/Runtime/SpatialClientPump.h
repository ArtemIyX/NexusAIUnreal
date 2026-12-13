#pragma once

#include "Runtime/UnrealRuntimeBootstrap.h"

class UWorld;

namespace Nexus::AIRuntime
{
struct FWorldRuntimeClientHandle
{
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
};
[[nodiscard]] ERuntimeStatus CreateWorldRuntimeClients(UWorld& World, FUnrealRuntimeClientHandles& OutClients,
	RuntimeSupport::TShared<FUnrealRuntimeHost>& OutHost, FWorldRuntimeClientHandle& OutHandle) noexcept;
[[nodiscard]] ERuntimeStatus ReadWorldRuntimeClients(FWorldRuntimeClientHandle Handle,
	FUnrealRuntimeClientHandles& OutClients) noexcept;
void CloseWorldRuntimeClients(FWorldRuntimeClientHandle Handle) noexcept;
void ShutdownWorldRuntimeClients() noexcept;
}
