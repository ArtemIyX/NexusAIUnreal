#pragma once

#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/SpatialClientSession.h"
#include "AIRuntime/UtilityClientSession.h"
#include "Spatial/SpatialUnrealProviderPorts.h"

namespace Nexus::AIRuntime
{
struct FUnrealRuntimeBootstrapState;

struct FUnrealRuntimeBootstrapConfig
{
	FRuntimeConfig Runtime;
	AITransport::FEndpointRegistryConfig Transport;
	AITransport::FOwnedMessageLaneConfig ProviderLane;
	Utility::FUtilityClientConfig UtilityClient;
	FSpatialClientConfig SpatialClient;
	std::uint64_t BridgeReservedBytes = 8ULL * 1024 * 1024;
	std::uint64_t MaxReservedBytes = 512ULL * 1024 * 1024;
};

struct FUnrealRuntimeBootstrapCapacity
{
	FRuntimeCapacity Runtime;
	AITransport::FChannelCapacity Registry;
	std::uint64_t UtilityOwnedBytes = 0;
	std::uint64_t SpatialOwnedBytes = 0;
	std::uint64_t LaneBytes = 0;
	// Reserves automatic host structures; engine platform allocations remain external.
	std::uint64_t ControllerBytes = 0;
	std::uint64_t BridgeReservedBytes = 0;
	std::uint64_t ReservedBytes = 0;
};

struct FUnrealRuntimeClientHandles
{
	RuntimeSupport::TShared<Utility::FUtilityClientSession> Utility;
	RuntimeSupport::TShared<FSpatialClientSession> Spatial;
	FSpatialRequestProviders CoverProviders;
	FSpatialQueryProviders QueryProviders;
};

struct FUnrealRuntimeBridgePorts
{
	Spatial::FSpatialUnrealClientPorts Ports;
	FSpatialSourcePublisher Sources;
	FSpatialExposurePublisher Exposures;
};

[[nodiscard]] NEXUSAI_API FUnrealRuntimeBootstrapConfig MakeGameplayRuntimeBootstrapConfig() noexcept;
[[nodiscard]] NEXUSAI_API FUnrealRuntimeBootstrapConfig MakePreviewRuntimeBootstrapConfig() noexcept;

// Pure cold preparation shared by gameplay and isolated tools. Native bridge preparation is external.
// Reported reservations exclude native factory/backend heaps and include the explicit bridge reservation.
class NEXUSAI_API FUnrealRuntimeBootstrap final
{
public:
	FUnrealRuntimeBootstrap() noexcept;
	~FUnrealRuntimeBootstrap() noexcept;
	FUnrealRuntimeBootstrap(const FUnrealRuntimeBootstrap&) = delete;
	FUnrealRuntimeBootstrap& operator=(const FUnrealRuntimeBootstrap&) = delete;

	[[nodiscard]] static ERuntimeStatus Measure(const FUnrealRuntimeBootstrapConfig& Config,
		FUnrealRuntimeBootstrapCapacity& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FUnrealRuntimeBootstrapConfig& Config,
		FUnrealRuntimeClientHandles& OutClients, FUnrealRuntimeBridgePorts& OutBridge) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus StartHost(EUnrealRuntimeHostMode Mode,
		RuntimeSupport::TShared<FUnrealRuntimeHost>& OutHost) noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Close() noexcept;

private:
	RuntimeSupport::TUnique<FUnrealRuntimeBootstrapState> State;
};
}
