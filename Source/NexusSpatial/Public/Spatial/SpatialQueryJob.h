#pragma once

#include "Spatial/SpatialQueryRequest.h"
#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialQueryStage.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Spatial
{
class INavQuery;
class IPhysicsQuery;
class FSpatialQueryJobData;

class NEXUSSPATIAL_API FSpatialQueryJob
{
public:
	FSpatialQueryJob() noexcept;
	~FSpatialQueryJob();

	[[nodiscard]] ESpatialStatus Prepare() noexcept;
	// No provider calls occur during Begin. Keep the job and both ports alive until Advance returns terminal.
	// RequestCancel starts cancellation. The owner must continue Advance until the ticket is drained.
	[[nodiscard]] ESpatialStatus Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialQueryRequest& Request) noexcept;
	// At most one non-ray stage per call, or one poll and one ray slice dispatch in the ray stage.
	// Zero quota still consumes retained physics outcomes and drains cancelled work.
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, std::size_t DispatchRayQuota, FSpatialQueryResult& Out) noexcept;
	void RequestCancel() noexcept;
	[[nodiscard]] ESpatialQueryStage GetStage() const noexcept;
	[[nodiscard]] FSpatialQueryStats GetStats() const noexcept;

private:
	friend class FSpatialQueryServiceState;
	RuntimeSupport::TUnique<FSpatialQueryJobData> Data;
};
}
