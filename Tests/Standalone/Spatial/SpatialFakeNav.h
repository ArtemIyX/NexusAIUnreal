#pragma once

#include "Spatial/INavQuery.h"

namespace Nexus::Spatial::Tests
{
class FSpatialFakeNav final : public INavQuery
{
public:
	void SetProjectionOffset(double Offset) noexcept { ProjectionOffset = Offset; }
	void SeparateNorthStrip() noexcept { bSeparatesNorthStrip = true; }
	[[nodiscard]] ESpatialStatus Publish(const FSpatialRevision& Revision) noexcept;
	[[nodiscard]] ESpatialStatus Publish(const FSpatialRevision& Revision, std::span<const FSpatialBoundary> Edges) noexcept;
	[[nodiscard]] ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override;
	[[nodiscard]] ESpatialStatus Project(const FSpatialRevision& Revision,
		const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override;
	[[nodiscard]] ESpatialStatus TestReachability(const FSpatialRevision& Revision,
		const FSpatialReachabilityRequest& Request, std::span<FSpatialPathResult> Results) noexcept override;

private:
	[[nodiscard]] ESpatialStatus CheckRevision(const FSpatialRevision& Revision) const noexcept;
	static constexpr std::uint64_t NearPolygon = 1;
	static constexpr std::uint64_t WallPolygon = 2;
	static constexpr std::uint64_t IslandPolygon = 3;
	static constexpr std::size_t ConnectedNodes = 2;

	FSpatialNavLease Active;
	double ProjectionOffset = 0.0;
	bool bSeparatesNorthStrip = false;
};
}
