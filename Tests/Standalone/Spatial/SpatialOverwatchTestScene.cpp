#include "SpatialOverwatchTestScene.h"
#include "Spatial/SpatialOverwatchRequest.h"

namespace Nexus::Spatial::Tests
{
bool FSpatialOverwatchTestScene::Build(bool bIsCoverInputReversed) noexcept
{
	if (!Scene.Build(bIsCoverInputReversed) || !BuildRidge(Terrain))
	{
		return false;
	}
	Scene.Physics.EnableOverwatchScene();
	return true;
}

bool FSpatialOverwatchTestScene::BuildRidge(FSpatialTerrainLease& Out, double ShoulderHeight) const noexcept
{
	constexpr FSpatialTerrainGrid Grid{-3.5, 1.0, 1.0, 2.0, 3, 1};
	constexpr double CrestHeight = 4.0;
	const std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {CrestHeight, true}, {ShoulderHeight, true}}};
	return FSpatialTerrainTile::Build(FScene::Initial, Grid, Heights, Out) == ESpatialStatus::Ready;
}

FSpatialQueryRequest FSpatialOverwatchTestScene::Input() const noexcept
{
	FSpatialQueryRequest Request = Scene.Input();
	FSpatialOverwatchDefinition Definition;
	Definition.Id = 37;
	Definition.Radius = 3.0;
	Definition.MinVisibleFraction = 0.5;
	Definition.EyeHeight = 1.0;
	Definition.ResultLimit = 2;
	Request.Overwatch = FSpatialOverwatchRequest{Definition, Samples, Terrain};
	Request.ExcludedCover = ExcludedNorth;
	return Request;
}
}
