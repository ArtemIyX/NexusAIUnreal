#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/SpatialTerrainTile.h"
#include "Misc/AutomationTest.h"
#include <algorithm>
#include <array>
#include <cstdlib>

namespace Nexus::Spatial::Tests
{
class FSpatialProceduralRidge
{
public:
	using FInput = std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells>;
	static void Fill(double Elevation, FInput& Out)
	{
		for (int Y = 0; Y < Axis; ++Y)
		{
			for (int X = 0; X < Axis; ++X)
			{
				Out[static_cast<std::size_t>(Y * Axis + X)] = {(std::max)(0.0, Elevation - 2.0 * std::abs(X - Axis / 2)), true};
			}
		}
	}
	static constexpr int Axis = static_cast<int>(FSpatialTerrainLimits::MaxAxis);
	static constexpr FSpatialTerrainGrid Grid{-128.0, -128.0, 4.0, 32.0, Axis, Axis};
	static constexpr std::uint16_t East = 1u << 0;
	static constexpr std::uint16_t West = 1u << 8;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeTerrainTest, "NexusAI.Spatial.Native.StreamedTerrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeTerrainTest::RunTest(const FString&)
{
	using namespace AIRuntime;
	using FRidge = FSpatialProceduralRidge;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the streamed terrain fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	if (!TestTrue(TEXT("Start a real provider-backed Game world"),
		World.Start() && World.FindWallTile(XY) && World.StartRuntime())) { return false; }
	const auto Client = World.GetClientSession();
	FSpatialRevision Initial;
	if (!World.FindSourceRevision({1, World.GetTileId(XY)}, Initial)) { return false; }
	FSpatialClientTileToken Tile;
	FRidge::FInput Input;
	FRidge::Fill(12.0, Input);
	FSpatialTerrainLease Reference;
	FSpatialClientArtifactLease Reader;
	if (!TestTrue(TEXT("Queue exact procedural terrain while cover is pending"), World.PublishSource(Initial)
		&& Client->TryRegisterTile({Initial, World.GetCoverProviders()}, Tile).Status == ESpatialClientStatus::Queued
		&& Client->AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Reader).Status != ESpatialClientStatus::Ready && !Reader
		&& FSpatialTerrainTile::Build(Initial, FRidge::Grid, Input, Reference) == ESpatialStatus::Ready
		&& Client->TryQueueTerrain(Tile, Initial, FRidge::Grid, Input).Status == ESpatialClientStatus::Queued
		&& World.WaitForPublication(Tile, ESpatialPublication::Terrain, Initial, Reader) == ESpatialStatus::Ready)) { return false; }
	FSpatialTerrainArtifactView View;
	if (!Reader->GetTerrainView(View)) { return false; }
	TestTrue(TEXT("Owned readback is canonical kernel terrain"),
		View.ContentId == Reference->GetContentId() && std::ranges::equal(Reader->GetBytes(), Reference->GetBytes()));
	const auto* Crest = View.FindCell(2.0, 2.0);
	const auto* Shoulder = View.FindCell(6.0, 2.0);
	constexpr std::uint16_t AxisMask = FRidge::East | FRidge::West;
	if (!TestTrue(TEXT("Real-sized ridge marks both faces and descending shoulder"), Crest && Shoulder
		&& Crest->Height == 12.0 && Crest->bHasSlope && Crest->SlopeDegrees == 0
		&& (Crest->CrestFacing & AxisMask) == AxisMask && (Crest->HorizonComplete & AxisMask) == AxisMask
		&& Crest->HorizonDegrees[0] < 0 && (Shoulder->MilitaryCrestFacing & FRidge::East) != 0)) { return false; }

	FSpatialClientResult Completed;
	const auto Equivalent = Client->TryQueueTerrain(Tile, Initial, FRidge::Grid, Input);
	TestTrue(TEXT("Equivalent bytes are accepted idempotently"),
		Equivalent.Status == ESpatialClientStatus::Queued && World.WaitForTileOperation(Tile, Equivalent.Operation, Completed)
		&& Completed.Status == ESpatialClientStatus::Ready);
	FRidge::Fill(15.0, Input);
	const auto Changed = Client->TryQueueTerrain(Tile, Initial, FRidge::Grid, Input);
	bool bChangedRejected = false;
	for (int32 Index = 0; Changed.Status == ESpatialClientStatus::Queued && Index < 96; ++Index)
	{
		if (!World.AdvanceRuntimeIO()) { return false; }
		FSpatialClientTileMirror Mirror;
		if (Client->ReadTileMirror(Tile, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.Observation.TerrainStatus == ESpatialStatus::InvalidInput)
		{
			bChangedRejected = true;
			break;
		}
	}
	TestTrue(TEXT("Changed content cannot reuse the same source tuple"), bChangedRejected && Crest->Height == 12.0
		&& View.Source == Initial && View.ContentId == Reference->GetContentId()
		&& std::ranges::equal(Reader->GetBytes(), Reference->GetBytes()));

	FSpatialRevision Next = Initial;
	++Next.Collision;
	if (!TestTrue(TEXT("Announce replacement revision"), World.PublishSource(Next)
		&& Client->TryRequestRevision(Tile, Next, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued)) { return false; }
	const auto Stale = Client->TryQueueTerrain(Tile, Initial, FRidge::Grid, Input);
	TestTrue(TEXT("Old ingress is rejected while retained reader remains valid"),
		Stale.Status == ESpatialClientStatus::Queued && World.WaitForTileOperation(Tile, Stale.Operation, Completed)
		&& Completed.Server.Spatial == ESpatialStatus::StaleRevision && View.Source == Initial && Crest->Height == 12.0);
	FSpatialClientArtifactLease Published;
	if (!TestTrue(TEXT("Only matching replacement terrain becomes visible to new readers"),
		Client->TryQueueTerrain(Tile, Next, FRidge::Grid, Input).Status == ESpatialClientStatus::Queued
		&& World.WaitForPublication(Tile, ESpatialPublication::Terrain, Next, Published) == ESpatialStatus::Ready)) { return false; }
	FSpatialTerrainArtifactView NewView;
	if (!Published->GetTerrainView(NewView)) { return false; }
	const auto* NewCrest = NewView.FindCell(2.0, 2.0);
	TestTrue(TEXT("Independent replacement content retains old reader"),
		NewView.Source == Next && NewView.ContentId != View.ContentId && NewCrest && NewCrest->Height == 15.0 && Crest->Height == 12.0);
	TestTrue(TEXT("Retire fences local access without destroying acquired terrain"),
		Client->RequestRetireTile(Tile).Status == ESpatialClientStatus::Queued
		&& Client->AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Published).Status == ESpatialClientStatus::StaleToken
		&& NewCrest->Height == 15.0 && Crest->Height == 12.0);
	World.Stop();
	TestTrue(TEXT("Both caller-owned terrain artifacts survive teardown"), View.Source == Initial && NewView.Source == Next);
	return true;
}
}
#endif
