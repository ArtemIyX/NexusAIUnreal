#include "FoliageWorldAdapter.h"
#include "Foliage/Bake/FoliageCook.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"
#include <cmath>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Foliage
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoliageWorldAdapterTest, "NexusAI.Foliage.WorldAdapter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFoliageWorldAdapterTest::RunTest(const FString& /*Parameters*/)
{
	const FFoliageProfile Profile{5, 29, 1, {1.0, 0.5, 1.0}, 0.25, 0.25, 0.0};
	const FFoliageTile Tile{0, 0, true, 0.125};
	FFoliageCookedData Cook;
	if (!TestTrue(TEXT("Prepare cooked fixture input"),
			Cook.Profiles.TryAssign(&Profile, &Profile + 1) && Cook.Tiles.TryAssign(&Tile, &Tile + 1)))
	{
		return false;
	}
	FFoliageCookedBytes Bytes;
	FFoliageCookedData Loaded;
	if (!TestTrue(TEXT("Load versioned cooked fixture"),
			FFoliageCook::Encode(Cook, {}, Bytes) == EFoliageBuildStatus::Ready
				&& FFoliageCook::Decode(Bytes, {}, Loaded) == EFoliageBuildStatus::Ready))
	{
		return false;
	}
	FFoliageWorldAdapter Adapter;
	const FFoliageWorldPlacement Placement{1, 5, FTransform(FVector(200.0, 100.0, 0.0))};
	FFoliageWorldPublication World{&Loaded, 1, MakeArrayView(&Placement, 1)};
	if (!TestTrue(TEXT("Publish loaded placement in Unreal centimetres"),
			Adapter.Prepare({2, 1}, {}) == EFoliageBuildStatus::Ready
				&& Adapter.Publish(World) == EFoliageBuildStatus::Ready))
	{
		return false;
	}
	FTransmittanceQuery Ray{1, 1, 0, {0.0, 1.0, 0.0}, {4.0, 1.0, 0.0}};
	FTransmittanceResult Result{};
	FGridTransmittancePort& Port = Adapter.GetPort();
	const bool bAccepted = Port.Submit(1, std::span(&Ray, 1)) == ETransmittanceSubmitStatus::Accepted;
	Loaded.Tiles[0].bIsLoaded = false;
	World.Revision = 2;
	EFoliageBuildStatus FailedPublication;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		FailedPublication = Adapter.Publish(World);
	}
	TestTrue(TEXT("Snapshot allocation failure preserves the active Unreal publication"),
		FailedPublication == EFoliageBuildStatus::Capacity && Adapter.GetRevision() == 1
			&& Port.Submit(3, std::span(&Ray, 1)) == ETransmittanceSubmitStatus::Accepted
			&& Port.Poll(3, std::span(&Result, 1)).Status == ETransmittancePollStatus::Complete
			&& Result.Status == ETransmittanceStatus::Exact && std::abs(Result.OpticalDepth - 0.5) < 1e-10);
	TestTrue(TEXT("Publish unload at the next evaluation phase"), Adapter.Publish(World) == EFoliageBuildStatus::Ready);
	TestTrue(TEXT("An admitted cast retains the loaded revision and world scale"),
		bAccepted && Port.Poll(1, std::span(&Result, 1)).Status == ETransmittancePollStatus::Complete
			&& Result.Status == ETransmittanceStatus::Exact && std::abs(Result.OpticalDepth - 0.5) < 1e-10);
	Ray.Revision = 2;
	TestTrue(TEXT("Later queries use regional fallback"),
		Port.Submit(2, std::span(&Ray, 1)) == ETransmittanceSubmitStatus::Accepted
			&& Port.Poll(2, std::span(&Result, 1)).Status == ETransmittancePollStatus::Complete
			&& Result.Status == ETransmittanceStatus::RegionalFallback && std::abs(Result.OpticalDepth - 0.5) < 1e-10);
	return TestTrue(TEXT("World adapter leaves zero tickets at teardown"),
		Port.GetStats().Outstanding == 0 && Adapter.GetRevision() == 2);
}
}
#endif
