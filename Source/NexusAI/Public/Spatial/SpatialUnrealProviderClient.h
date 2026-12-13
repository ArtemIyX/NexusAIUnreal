#pragma once

#include "Spatial/SpatialUnrealProviderPorts.h"
#include "AIRuntime/RuntimeSpatial.h"
#include "AIRuntime/RuntimeSpatialExposureCatalog.h"
#include "Math/Vector.h"

class UWorld;

namespace Nexus::Spatial
{
struct FSpatialUnrealClientHandle
{
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
	[[nodiscard]] bool IsValid() const noexcept { return Generation != 0; }
	bool operator==(const FSpatialUnrealClientHandle&) const = default;
};
enum class ESpatialUnrealSourceAuthority : std::uint8_t { Recast, ProviderSnapshot };
struct FSpatialUnrealSourceAddress
{
	FSpatialRevision Revision;
	std::uint64_t Stamp = 0;
	bool operator==(const FSpatialUnrealSourceAddress&) const = default;
};
struct FSpatialUnrealClientProgress
{
	std::uint64_t RuntimeTick = 0;
	std::uint64_t OwnedBytes = 0;
	std::uint64_t LaneBytes = 0;
	std::uint64_t RetainedFlowBytes = 0;
	std::uint32_t Popped = 0;
	std::uint32_t Sent = 0;
	std::uint32_t Replies = 0;
	std::uint32_t Pending = 0;
	ESpatialStatus Navigation = ESpatialStatus::Unavailable;
	ESpatialStatus Physics = ESpatialStatus::Unavailable;
	bool bClosing = false;
};

// All entry points and native final releases require the game thread. Runtime owns no client handle.
[[nodiscard]] NEXUSAI_API ESpatialStatus PrepareSpatialUnrealClient(UWorld& World,
	const FSpatialUnrealClientConfig& Config, FSpatialUnrealClientPorts&& Ports,
	AIRuntime::FSpatialSourcePublisher&& Sources, AIRuntime::FSpatialExposurePublisher&& Exposures,
	FSpatialUnrealClientHandle& Out) noexcept;
[[nodiscard]] NEXUSAI_API ESpatialStatus FindSpatialUnrealSource(FSpatialUnrealClientHandle Client,
	const FVector& Position, FSpatialUnrealSourceAddress& Out) noexcept;
// Exact tracked-source lookup; never extracts or substitutes a revision.
[[nodiscard]] NEXUSAI_API ESpatialStatus FindSpatialUnrealSource(FSpatialUnrealClientHandle Client,
	const FSpatialRevision& Revision, FSpatialUnrealSourceAddress& Out) noexcept;
// Explicit authority prevents an immutable provider lease from being mistaken for live Recast geometry.
[[nodiscard]] NEXUSAI_API ESpatialStatus PublishSpatialUnrealSource(FSpatialUnrealClientHandle Client,
	const FSpatialRevision& Revision, AIRuntime::FSpatialSourceKey& Out,
	ESpatialUnrealSourceAuthority Authority = ESpatialUnrealSourceAuthority::Recast) noexcept;
[[nodiscard]] NEXUSAI_API bool IsSpatialUnrealSourceCurrent(FSpatialUnrealClientHandle Client,
	const FSpatialUnrealSourceAddress& Address) noexcept;
[[nodiscard]] NEXUSAI_API ESpatialStatus PublishSpatialUnrealExposure(FSpatialUnrealClientHandle Client,
	std::uint64_t PublicationId, const FSpatialExposureLease& Exposure, AIRuntime::FSpatialExposureKey& Out) noexcept;
// CurrentRuntimeTick is a copied simulation observation, never a wall-clock or world-frame counter.
[[nodiscard]] NEXUSAI_API ESpatialStatus PumpSpatialUnrealNativeIO(FSpatialUnrealClientHandle Client,
	std::uint64_t CurrentRuntimeTick, FSpatialUnrealClientProgress& Out) noexcept;
// BeginClose preserves the cleanup handle. Finish only after Runtime detached or Stop/Join completed.
NEXUSAI_API void BeginCloseSpatialUnrealClient(FSpatialUnrealClientHandle Client) noexcept;
[[nodiscard]] NEXUSAI_API bool IsSpatialUnrealClientNativeQuiescent(FSpatialUnrealClientHandle Client) noexcept;
NEXUSAI_API void FinishCloseSpatialUnrealClientAfterRuntimeStopped(FSpatialUnrealClientHandle Client) noexcept;
}
