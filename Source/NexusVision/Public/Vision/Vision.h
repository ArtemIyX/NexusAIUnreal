#pragma once

#include "Vision/Data/Enums/VisionStatus.h"
#include "Vision/VisionApi.h"
#include "Vision/VisionTypes.h"
#include "Vision/Data/Structs/VisionPreparation.h"
#include "Vision/Data/Structs/VisionIdentitySeeds.h"
#include <cstddef>
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <span>

namespace Nexus::Vision
{
class IVisionRayPort;
struct FVisionCounters;
struct FVisionFrame;
struct FVisionObservation;
struct FVisionProfile;
struct FVisionTransition;
class FVisionStorage;

// Single AI-thread owner. Complete Shutdown before destroying the core or its bound port.
class FVision final
{
public:
	NEXUSVISION_API FVision() noexcept;
	NEXUSVISION_API ~FVision();
	FVision(const FVision&) = delete;
	FVision& operator=(const FVision&) = delete;

	[[nodiscard]] static NEXUSVISION_API EVisionStatus MeasurePreparation(const FVisionProfile&, FVisionPreparation&) noexcept;
	[[nodiscard]] NEXUSVISION_API FVisionIdentitySeeds ReadIdentitySeeds() const noexcept;
	[[nodiscard]] NEXUSVISION_API EVisionStatus SetInitialIdentitySeeds(FVisionIdentitySeeds) noexcept;
	[[nodiscard]] NEXUSVISION_API EVisionStatus ValidateFrame(const FVisionFrame&, const IVisionRayPort&) const noexcept;
	// Progress existing evidence and tickets without new geometry, discovery, rays or omission.
	[[nodiscard]] NEXUSVISION_API EVisionStatus AdvanceWithoutFrame(FVisionFrameId, FVisionTimeUs, IVisionRayPort&) noexcept;
	// Requires all outstanding work drained; keeps prepared storage and time/identity fences.
	[[nodiscard]] NEXUSVISION_API EVisionStatus ResetAfterDrain() noexcept;

	// Failed preparation preserves valid state. A successful reprepare resets pair state.
	[[nodiscard]] NEXUSVISION_API EVisionStatus Prepare(const FVisionProfile& Profile) noexcept;
	// The frame ID must increase strictly and simulation time must be nondecreasing.
	// AdapterUnavailable and Backpressure indicate a consumed frame with rays deferred.
	[[nodiscard]] NEXUSVISION_API EVisionStatus Update(const FVisionFrame& Frame, IVisionRayPort& Port) noexcept;
	// Call until Ok before destroying or replacing either participant with outstanding tickets.
	[[nodiscard]] NEXUSVISION_API EVisionStatus Shutdown(IVisionRayPort& Port) noexcept;

	// Observation and transition views expire on the next consumed frame, successful prepare, or shutdown.
	[[nodiscard]] NEXUSVISION_API std::span<const FVisionObservation> GetObservations() const noexcept;
	[[nodiscard]] NEXUSVISION_API std::span<const FVisionTransition> GetTransitions() const noexcept;
	[[nodiscard]] NEXUSVISION_API FVisionCounters GetCounters() const noexcept;
	[[nodiscard]] NEXUSVISION_API std::size_t GetReservedBytes() const noexcept;

private:
	RuntimeSupport::TUnique<FVisionStorage> Storage;
	FVisionSequence NextSequence = 1;
	FVisionObservationId NextObservation = 1;
};
} // namespace Nexus::Vision
