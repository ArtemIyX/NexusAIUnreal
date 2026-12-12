#pragma once

#include "SpatialQueryTestScene.h"
#include "Spatial/SpatialObservationSample.h"
#include "Spatial/SpatialTerrainTile.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialOverwatchTestScene
{
public:
	using FScene = FSpatialQueryTestScene;
	static constexpr std::array<FSpatialObservationSample, 3> Samples{{
		{{4, -1, 1}, 1}, {{4, 1, 1}, 2}, {{4, 0, 1}, 1}}};
	static constexpr std::array<FSpatialCoverKey, 1> ExcludedNorth{FScene::North};
	static constexpr double RidgeScore = 0.75;
	static constexpr double CoverScore = 0.50;
	static constexpr FSpatialQueryKey RidgeKey{ESpatialQuerySource::TerrainCrest, {0, 2}};
	static constexpr FSpatialQueryKey CoverKey{ESpatialQuerySource::Cover, FScene::South};

	[[nodiscard]] bool Build(bool bIsCoverInputReversed = false) noexcept;
	[[nodiscard]] bool BuildRidge(FSpatialTerrainLease& Out, double ShoulderHeight = 0.0) const noexcept;
	[[nodiscard]] FSpatialQueryRequest Input() const noexcept;

	FScene Scene;
	FSpatialTerrainLease Terrain;
};
}
