#pragma once

#include "SpatialFakeNav.h"
#include "SpatialFakePhysics.h"
#include "Spatial/SpatialQueryJob.h"

namespace Nexus::Spatial::Tests
{
class FSpatialQueryTestScene
{
public:
	[[nodiscard]] bool Build(bool bIsCoverInputReversed = false) noexcept;
	[[nodiscard]] bool RebuildSparseFan(FSpatialCoverLease& Out) noexcept;
	[[nodiscard]] FSpatialQueryRequest Input() const noexcept;
	[[nodiscard]] static ESpatialStatus Complete(FSpatialQueryJob& Job, FSpatialFakePhysics& Provider,
		const FSpatialRevision& Revision, FSpatialQueryResult& Out, std::size_t Quota = FSpatialLimits::MaxRays) noexcept;
	[[nodiscard]] ESpatialStatus Run(const FSpatialQueryRequest& Request, FSpatialQueryResult& Out) noexcept;

	static constexpr FSpatialRevision Initial{{1, 9}, 1, 1, 1};
	static constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
	static constexpr FSpatialCoverKey North{7, 0};
	static constexpr FSpatialCoverKey South{9, 0};
	static constexpr std::uint64_t ResultSentinel = 777;

	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverLease Cover;
	FSpatialCoverLease EmptyCover;
	FSpatialNavLease Navigation;

private:
	[[nodiscard]] bool Generate(FSpatialCoverLease& Out, ESpatialStatus Expected) noexcept;
};
}
