#pragma once

#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "Spatial/SpatialCoverKey.h"
#include "Spatial/SpatialQueryPose.h"
#include "AIRuntime/SpatialClientSession.h"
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
		AIRuntime::FSpatialClientQueryToken Ticket;
		std::uint64_t Started = 0;
		ESpatialQueryPose Pose = ESpatialQueryPose::Crouch;
	};

	static constexpr int32 TickLimit = 96;
	static constexpr int32 CoverRebuilds = 32;
	static constexpr int32 PairsPerWave = 4;
	static constexpr int32 MeasuredPairs = 256;
	static constexpr int32 BurstTiles = 4;

	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool WaitForCover(FSpatialPerformanceSamples& Samples, const AIRuntime::FSpatialClientTileToken& Tile,
		const FSpatialRevision& Revision, AIRuntime::FSpatialClientArtifactLease& Out);
	[[nodiscard]] bool MeasureCover();
	[[nodiscard]] bool PrepareQueries();
	[[nodiscard]] bool RunQueryWave(FSpatialPerformanceSamples& Samples);
	[[nodiscard]] bool MeasureQueries();
	[[nodiscard]] bool MeasureBurst();
	[[nodiscard]] bool MeasureRetire();

	FAutomationTestBase& Test;
	FSpatialNativeWorld World;
	FIntPoint WallXY;
	AIRuntime::FSpatialClientTileToken WallTile;
	FSpatialRevision WallRevision;
	AIRuntime::FSpatialClientArtifactLease WallCover;
	AIRuntime::FSpatialRuntimeQueryRequest Query;
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Exclusions;
	FSpatialCoverKey AnchorKey;
};
}
#endif
