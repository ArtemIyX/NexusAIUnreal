#pragma once

#include "Spatial/SpatialProgramProviders.h"

namespace Nexus::AIRuntime
{
// A single prepared program slot for hosts running on the owning thread of their
// native ports. The slot can run different cooked programs without re-preparing.
class NEXUSAIRUNTIME_API FRuntimeSpatialProgramSession final
{
public:
	FRuntimeSpatialProgramSession() noexcept;
	~FRuntimeSpatialProgramSession();
	FRuntimeSpatialProgramSession(const FRuntimeSpatialProgramSession&) = delete;
	FRuntimeSpatialProgramSession& operator=(const FRuntimeSpatialProgramSession&) = delete;

	// Replaces the idle slot only after preparation succeeds. Extension records
	// are copied into the slot. Their callbacks and state must outlive the session.
	[[nodiscard]] Spatial::ESpatialStatus Prepare(
		RuntimeSupport::TShared<Spatial::INavQuery> Navigation,
		RuntimeSupport::TShared<Spatial::IPhysicsQuery> Physics,
		const Spatial::FSpatialPathContext& Path = {},
		double ProjectionDistance = 1.0, double MaxPathCost = 10'000.0,
		std::span<const Spatial::FSpatialProgramMeasurementExtension> Extensions = {}) noexcept;

	[[nodiscard]] Spatial::ESpatialStatus Begin(const Spatial::FSpatialProgramRequest& Request) noexcept;
	[[nodiscard]] Spatial::FSpatialProgramDiagnostic BeginCooked(std::span<const std::byte> Bytes,
		const Spatial::FSpatialProgramRequest& Context) noexcept;
	[[nodiscard]] Spatial::ESpatialStatus Advance(const Spatial::FSpatialRevision& Current,
		std::size_t WorkQuota, Spatial::FSpatialProgramResult& Out) noexcept;
	// Continue advancing, even at zero quota, until IsPending() is false before destruction.
	void RequestCancel() noexcept;
	[[nodiscard]] Spatial::ESpatialStatus Reset() noexcept;
	[[nodiscard]] bool IsPending() const noexcept { return bPending; }
	[[nodiscard]] std::span<const Spatial::FSpatialProgramCandidateDiagnostic> GetDiagnostics() const noexcept;

private:
	struct FState;
	RuntimeSupport::TUnique<FState> State;
	bool bPending = false;
};
}
