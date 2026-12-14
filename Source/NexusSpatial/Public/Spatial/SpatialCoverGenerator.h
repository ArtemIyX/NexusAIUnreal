#pragma once

#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialCoverWork.h"

namespace Nexus::Spatial
{
// Legacy owner-thread adapter. Keep the physics provider alive until terminal Advance,
// including cancellation acknowledgement. Prepare remains its allocation boundary.
class NEXUSSPATIAL_API FSpatialCoverGenerator
{
public:
	FSpatialCoverGenerator() noexcept = default;
	FSpatialCoverGenerator(const FSpatialCoverGenerator&) = delete;
	FSpatialCoverGenerator& operator=(const FSpatialCoverGenerator&) = delete;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialCoverSettings& Settings) noexcept;
	[[nodiscard]] ESpatialStatus Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialRevision& Revision) noexcept;
	// Only Ready/Empty replace Out.
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept;
	void RequestCancel() noexcept;
	[[nodiscard]] bool IsBusy() const noexcept { return PhysicsProvider != nullptr; }

private:
	void Stop(ESpatialStatus Reason) noexcept;
	[[nodiscard]] ESpatialStatus Finish(ESpatialStatus Status) noexcept;
	[[nodiscard]] ESpatialStatus PollBatch() noexcept;
	FSpatialCoverWork Work;
	RuntimeSupport::TShared<FSpatialCoverTile> PreparedTile;
	FSpatialNavLease Navigation;
	IPhysicsQuery* PhysicsProvider = nullptr;
	FSpatialCoverRayWork Offered;
	std::array<FSpatialRayHit, FSpatialLimits::MaxRays> Hits{};
	FSpatialTicket Pending;
	ESpatialStatus StopReason = ESpatialStatus::Pending;
};
}
