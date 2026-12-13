#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "NavMesh/RecastNavMesh.h"
#include "Misc/AutomationTest.h"

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeCoverTest, "NexusAI.Spatial.Native.StreamedCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeCoverTest::RunTest(const FString&)
{
	using namespace AIRuntime;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the streamed cover fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	if (!TestTrue(TEXT("Start a game world with native providers and a Recast wall tile"),
		World.Start() && World.FindWallTile(XY) && World.StartRuntime()))
	{
		return false;
	}
	const auto Client = World.GetClientSession();
	ARecastNavMesh& Mesh = *World.GetMesh();
	FSpatialRevision Initial;
	if (!World.FindSourceRevision({1, World.GetTileId(XY)}, Initial)) { return false; }
	FSpatialClientTileToken OldHandle;
	FSpatialClientArtifactLease Original;
	if (!TestTrue(TEXT("Client reads real physics-confirmed cover from streamed Recast geometry"),
		World.PublishSource(Initial)
			&& Client->TryRegisterTile({Initial, World.GetCoverProviders()}, OldHandle).Status == ESpatialClientStatus::Queued
			&& World.WaitForPublication(OldHandle, ESpatialPublication::Cover, Initial, Original) == ESpatialStatus::Ready))
	{
		return false;
	}
	FSpatialCoverArtifactView OriginalView;
	if (!TestTrue(TEXT("Owned cover contains the requested revision"), Original->GetCoverView(OriginalView)
		&& OriginalView.Revision == Initial && !OriginalView.Points.empty()))
	{
		return false;
	}
	const FSpatialCoverPoint& First = OriginalView.Points.front();
	TestTrue(TEXT("Published point comes from a wall obstacle and has protected directions"),
		First.Obstacle != 0 && First.CoveredDirections != 0);

	FSpatialRevision InFlight = Initial;
	++InFlight.Collision;
	TestTrue(TEXT("Start collision revision rebuild"), World.PublishSource(InFlight)
		&& Client->TryRequestRevision(OldHandle, InFlight, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (!World.AdvanceRuntimeIO()) { return false; }
	}
	FSpatialRevision Missing = InFlight;
	++Missing.Navigation;
	if (!World.PublishSource(Missing)) { return false; }
	Mesh.RemoveTiles({XY});
	TestTrue(TEXT("Native tile leaves the Recast mesh"), World.GetTileId(XY) == 0);
	TestTrue(TEXT("Replace in-flight work during unload"),
		Client->TryRequestRevision(OldHandle, Missing, World.GetCoverProviders()).Status == ESpatialClientStatus::Queued);
	FSpatialClientTileMirror Mirror;
	bool bStale = false;
	for (int32 Index = 0; Index < 96; ++Index)
	{
		if (!World.AdvanceRuntimeIO()) { return false; }
		if (Client->ReadTileMirror(OldHandle, Mirror).Status == ESpatialClientStatus::Ready
			&& Mirror.Observation.CoverStatus == ESpatialStatus::StaleRevision)
		{
			bStale = true;
			break;
		}
	}
	if (!bStale)
	{
		const auto Read = Client->ReadTileMirror(OldHandle, Mirror);
		FRuntimeWorkerObservation RuntimeObservation;
		const auto Observed = World.GetRuntimeHost()->TryObserve(RuntimeObservation);
		UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_UNLOAD mirror=%u cover=%u terrain=%u provider=%u queued=%d busy=%d client=%u server=%u spatial=%u outcome=%u operation=%llu observe=%u ai_tick=%llu"),
			static_cast<uint32>(Read.Status), static_cast<uint32>(Mirror.Observation.CoverStatus),
			static_cast<uint32>(Mirror.Observation.TerrainStatus), static_cast<uint32>(Mirror.Observation.LastProviderStatus),
			Mirror.Observation.bCoverQueued, Mirror.Observation.bCoverBusy, static_cast<uint32>(Mirror.LastResult.Status),
			static_cast<uint32>(Mirror.LastResult.Server.Status), static_cast<uint32>(Mirror.LastResult.Server.Spatial),
			static_cast<uint32>(Mirror.LastResult.Outcome), Mirror.LastOperation, static_cast<uint32>(Observed), RuntimeObservation.Runtime.Clock.Tick);
		const auto LogRevision = [](const TCHAR* Name, const FSpatialRevision& Value)
		{
			UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_UNLOAD_REVISION %s world=%llu key_tile=%llu tile=%llu navigation=%llu collision=%llu"),
				Name, Value.Key.World, Value.Key.Tile, Value.Tile, Value.Navigation, Value.Collision);
		};
		LogRevision(TEXT("expected_missing"), Missing);
		LogRevision(TEXT("requested"), Mirror.Observation.Requested);
		LogRevision(TEXT("active_cover"), Mirror.Observation.CoverRevision);
		LogRevision(TEXT("held_original"), OriginalView.Revision);
	}
	TestTrue(TEXT("Stale native work cannot replace previously published cover"), bStale
		&& OriginalView.Revision == Initial && !Original->GetBytes().empty());
	TestTrue(TEXT("Retire the unloaded client token"), Client->RequestRetireTile(OldHandle).Status == ESpatialClientStatus::Queued);
	for (int32 Index = 0; Index < 8; ++Index)
	{
		if (!World.AdvanceRuntimeIO()) { return false; }
	}

	Mesh.RebuildTile({{XY, 0, ENavigationInvokerPriority{}}});
	Mesh.EnsureBuildCompletion();
	FSpatialRevision Restored;
	if (!World.FindSourceRevision({Initial.Key.World, World.GetTileId(XY)}, Restored)) { return false; }
	FSpatialClientTileToken NewHandle;
	FSpatialClientArtifactLease Replacement;
	TestTrue(TEXT("Stream-in supplies a distinct salted native key"), Restored.IsValid() && Restored.Key != Initial.Key);
	TestTrue(TEXT("Reload creates independent owned cover and fences the retired local token"),
		World.PublishSource(Restored)
			&& Client->TryRegisterTile({Restored, World.GetCoverProviders()}, NewHandle).Status == ESpatialClientStatus::Queued
			&& NewHandle.Generation != OldHandle.Generation
			&& World.WaitForPublication(NewHandle, ESpatialPublication::Cover, Restored, Replacement) == ESpatialStatus::Ready
			&& Replacement.get() != Original.get()
			&& Client->ReadTileMirror(OldHandle, Mirror).Status == ESpatialClientStatus::StaleToken);
	World.Stop();
	TestTrue(TEXT("Original owned artifact survives unload and teardown"),
		OriginalView.Revision == Initial && !OriginalView.Points.empty() && !Original->GetBytes().empty());
	return true;
}
}
#endif
