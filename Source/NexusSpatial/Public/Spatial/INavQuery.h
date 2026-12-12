#pragma once

#include "Spatial/SpatialNavSnapshot.h"
#include "Spatial/SpatialPathResult.h"
#include "Spatial/SpatialProjection.h"
#include "Spatial/SpatialReachabilityRequest.h"

namespace Nexus::Spatial
{
// The host serializes calls on the provider's owning thread. A provider may expose an explicitly prepared,
// worker-safe implementation. The returned immutable lease has no engine thread affinity.
class INavQuery
{
public:
	virtual ~INavQuery() = default;

	// Ready publishes an owned lease including for a loaded tile with no boundaries.
	// Other statuses leave Out unchanged. A provider must match the entire requested revision.
	[[nodiscard]] virtual ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept = 0;

	// Ready publishes a projected position and a polygon ID scoped to the requested navigation revision.
	// Empty means no walkable position within MaxDistance. All other statuses leave Out unchanged.
	[[nodiscard]] virtual ESpatialStatus Project(const FSpatialRevision& Revision,
		const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept = 0;

	// Preflight the entire request with Validate before searching or writing. Evaluate the goals in one search.
	// MaxSearchNodes bounds the total discovered nodes, including the origin and frontier. Return
	// SearchBudgetExhausted if completing the search requires another node. Keep frontier storage within this cap.
	// Ready fills results in input order, including unreachable goals. Any other status leaves them unchanged.
	// Use Request.Validate(Results.size(), Revision) before writes. A chosen path reports all three metrics
	// from the same route and distinguishes raster coverage from the static fallback.
	[[nodiscard]] virtual ESpatialStatus TestReachability(const FSpatialRevision& Revision,
		const FSpatialReachabilityRequest& Request, std::span<FSpatialPathResult> Results) noexcept = 0;
};
}
