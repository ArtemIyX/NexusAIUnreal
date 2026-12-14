#pragma once

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Spatial/SpatialObservationSample.h"
#include "Spatial/SpatialTerrainTile.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialNativeOverwatchFixture
{
public:
	[[nodiscard]] static ESpatialStatus BuildTerrain(const FSpatialRevision& Revision, FSpatialTerrainLease& Out);
	static constexpr FSpatialTerrainGrid Grid{-5.5, 0.5, 1.0, 3.0, 3, 1};
	static constexpr std::array<FSpatialTerrainSample, 3> Heights{{{0.36, true}, {0.6, true}, {0.36, true}}};
	static constexpr FSpatialPoint Origin{-1.0, 1.0, 0.0};
	static constexpr FSpatialPoint RidgeCandidate{-3.0, 1.0, 0.36};
	static constexpr std::array<FSpatialObservationSample, 3> Samples{{
		{{8.0, -2.0, 1.65}, 1.0},
		{{8.0, 1.0, 1.65}, 2.0},
		{{8.0, 4.0, 1.65}, 1.0}
	}};
};
}
#endif
