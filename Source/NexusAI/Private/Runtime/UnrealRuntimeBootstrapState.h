#pragma once

#include "Runtime/UnrealRuntimeBootstrap.h"

#include <array>

namespace Nexus::AIRuntime
{
struct FUnrealRuntimeBootstrapState
{
	~FUnrealRuntimeBootstrapState() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Close() noexcept;

	FUnrealRuntimeBootstrapConfig Config;
	FUnrealRuntimeBootstrapCapacity Capacity;
	RuntimeSupport::TShared<FRuntimeInstance> Instance;
	RuntimeSupport::TShared<FUnrealRuntimeHost> Host;
	FUnrealRuntimeClientHandles Clients;
	std::array<RuntimeSupport::TShared<AITransport::FOwnedMessageLane>, 2> Lanes;
	FRuntimeOwner Owner;
	bool bStarted = false;
	bool bClosed = false;
};
}
