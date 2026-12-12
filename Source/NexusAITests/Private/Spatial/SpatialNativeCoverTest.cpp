#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Misc/AutomationTest.h"

namespace Nexus::Spatial::Tests
{
class FSpatialNativeCoverStep
{
public:
	[[nodiscard]] static bool WaitForCover(FSpatialNativeWorld& World, FSpatialTileHandle Handle,
		FSpatialTileObservation& Out)
	{
		constexpr int32 TickLimit = 96;
		for (int32 Tick = 0; Tick < TickLimit; ++Tick)
		{
			World.Step();
			if (World.GetHost()->ObserveTile(Handle, Out) != ESpatialStatus::Ready)
			{
				return false;
			}
			if (Out.Status != ESpatialStatus::Pending)
			{
				return Out.Status == ESpatialStatus::Ready && Out.Active && !Out.Active->GetPoints().empty();
			}
		}
		return false;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeCoverTest, "NexusAI.Spatial.Native.StreamedCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeCoverTest::RunTest(const FString&)
{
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
		World.Start() && World.FindWallTile(XY)))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	ARecastNavMesh& Mesh = *World.GetMesh();
	const FSpatialRevision Initial{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialTileHandle OldHandle;
	FSpatialTileObservation Observation;
	if (!TestTrue(TEXT("Host publishes real physics-confirmed cover from streamed Recast geometry"),
		Host.RegisterTile(Initial.Key, OldHandle) == ESpatialStatus::Ready
			&& Host.RequestTile(OldHandle, Initial) == ESpatialStatus::Pending
			&& FSpatialNativeCoverStep::WaitForCover(World, OldHandle, Observation)
			&& Observation.Active->GetRevision() == Initial))
	{
		AddInfo(FString::Printf(TEXT("Initial requested status %d"), static_cast<int32>(Observation.Status)));
		return false;
	}
	const FSpatialCoverLease Original = Observation.Active;
	const FSpatialCoverPoint& First = Original->GetPoints()[0];
	TestTrue(TEXT("Published point comes from a wall obstacle and has protected directions"),
		First.Obstacle != 0 && First.CoveredDirections != 0 && !Original->FindObstacle(First.Obstacle).empty());

	FSpatialRevision InFlight = Initial;
	++InFlight.Collision;
	TestTrue(TEXT("Start collision revision rebuild"), Host.RequestTile(OldHandle, InFlight) == ESpatialStatus::Pending);
	World.Step(3);
	Mesh.RemoveTiles({XY});
	TestTrue(TEXT("Native tile leaves the Recast mesh"), World.GetTileId(XY) == 0);
	FSpatialRevision Missing = InFlight;
	++Missing.Navigation;
	TestTrue(TEXT("Replace the in-flight job with a new revision during unload"),
		Host.RequestTile(OldHandle, Missing) == ESpatialStatus::Pending);
	World.Step(2);
	TestTrue(TEXT("Stale native work cannot replace previously published cover"),
		Host.ObserveTile(OldHandle, Observation) == ESpatialStatus::Ready && Observation.Status == ESpatialStatus::StaleRevision
			&& Observation.Active.get() == Original.get());
	TestTrue(TEXT("Retire the unloaded tile handle"), Host.RetireTile(OldHandle) == ESpatialStatus::Ready);

	Mesh.RebuildTile({{XY, 0, ENavigationInvokerPriority{}}});
	Mesh.EnsureBuildCompletion();
	const FSpatialRevision Restored{{Initial.Key.World, World.GetTileId(XY)}, 2, 1, 1};
	FSpatialTileHandle NewHandle;
	TestTrue(TEXT("Stream-in supplies a distinct salted native key"),
		Restored.IsValid() && Restored.Key != Initial.Key);
	TestTrue(TEXT("Reload creates an independent cover lease and old handles cannot address it"),
		Host.RegisterTile(Restored.Key, NewHandle) == ESpatialStatus::Ready && NewHandle.Generation != OldHandle.Generation
			&& Host.RequestTile(NewHandle, Restored) == ESpatialStatus::Pending
			&& FSpatialNativeCoverStep::WaitForCover(World, NewHandle, Observation)
			&& Observation.Active->GetRevision() == Restored
			&& Host.ObserveTile(OldHandle, Observation) == ESpatialStatus::StaleRevision);
	World.Stop();
	TestTrue(TEXT("Original lease stays valid across unload and teardown"),
		Original->GetRevision() == Initial && !Original->GetBytes().empty());
	return true;
}
}
#endif
