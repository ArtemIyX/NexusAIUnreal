#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialQueryDisposition : std::uint8_t
{
	Pending,
	Excluded,
	OutsideRadius,
	BelowCoverage,
	MissingPeek,
	ProjectionRejected,
	DuplicatePosition,
	Unreachable,
	PathLimit,
	GeometryRejected,
	ClearanceBlocked,
	ShelterFailed,
	FiringPoseBlocked,
	BoundPruned,
	Ranked,
	Selected,
	BelowVisibility,
};
}
