#pragma once

#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialQueryPose.h"
#include "Spatial/SpatialTileHandle.h"
#include "Spatial/SpatialTileObservation.h"
#include "Spatial/SpatialWorldQueryRequest.h"
#include "Spatial/SpatialWorldQueryTicket.h"
#include <array>

class FAutomationTestBase;

namespace Nexus::Spatial::Tests
{
class FSpatialPerformanceSamples;

class FSpatialNativePerformance
{
public:
	explicit FSpatialNativePerformance(FAutomationTestBase& InTest) : Test(InTest) {}
	[[nodiscard]] bool Run();

private:
	struct FQuerySample
	{
		FSpatialWorldQueryTicket Ticket;
		std::uint64_t Started = 0;
		ESpatialQueryPose Pose = ESpatialQueryPose::Crouch;
	};

	static constexpr int32 TickLimit = 96;
	static constexpr int32 CoverRebuilds = 32;
	static constexpr int32 PairsPerWave = 4;
	static constexpr int32 MeasuredPairs = 256;
	static constexpr int32 BurstTiles = 4;

	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool WaitForCover(FSpatialPerformanceSamples& Samples, const FSpatialTileHandle& Tile,
		const FSpatialRevision& Revision, FSpatialCoverLease& Out);
	[[nodiscard]] bool MeasureCover();
	[[nodiscard]] bool PrepareQueries();
	[[nodiscard]] bool RunQueryWave(FSpatialPerformanceSamples& Samples);
	[[nodiscard]] bool MeasureQueries();
	[[nodiscard]] bool MeasureBurst();
	[[nodiscard]] bool MeasureRetire();

	FAutomationTestBase& Test;
	FSpatialNativeWorld World;
	FIntPoint WallXY;
	FSpatialTileHandle WallTile;
	FSpatialRevision WallRevision;
	FSpatialCoverLease WallCover;
	FSpatialWorldQueryRequest Query;
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Exclusions;
	FSpatialCoverKey AnchorKey;
};
}
#endif
