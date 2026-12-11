#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Foliage/Bake/FoliageBaker.h"
#include "Foliage/Bake/FoliageCook.h"
#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "Vision/Vision.h"
#include "../Vision/VisionAutomationPort.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionObservation.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Modules/ModuleManager.h"

namespace Nexus::Foliage
{
using namespace Nexus::Vision;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFoliageModuleLinkTest, "NexusAI.Foliage.ModuleLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFoliageModuleLinkTest::RunTest(const FString& /*Parameters*/)
{
	TestTrue(TEXT("Runtime DLL loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("NexusFoliage")));
	const FFoliageBakeSample Sample{2.0, 0.0, 0.5};
	FFoliageBakeInput Bake{{1, 21, 1, {1, 1, 1}}, std::span(&Sample, 1), std::span(&Sample, 1)};
	FFoliageBakeResult Result;
	if (!TestTrue(TEXT("Portable bake runs through the Runtime export"),
			FFoliageBaker::Fit(Bake, Result) == EFoliageBuildStatus::Ready && Result.bMeetsTolerance))
	{
		return false;
	}
	const FFoliagePlacement Placement{1, 1, {5.0, 1.0, 0.0}};
	const FFoliageTile Tile{0, 0, true};
	FFoliageCookedData Data;
	if (!TestTrue(TEXT("Prepare cooked fixture input"), Data.Profiles.TryAssign(&Result.Profile, &Result.Profile + 1)
															&& Data.Placements.TryAssign(&Placement, &Placement + 1)
															&& Data.Tiles.TryAssign(&Tile, &Tile + 1)))
	{
		return false;
	}
	FFoliageCookedBytes Bytes;
	FFoliageCookedData Cooked;
	FFoliageSnapshotHandle Snapshot;
	if (!TestTrue(TEXT("Cooked binary seals into a snapshot in the DLL"),
			FFoliageCook::Encode(Data, {}, Bytes) == EFoliageBuildStatus::Ready
				&& FFoliageCook::Decode(Bytes, {}, Cooked) == EFoliageBuildStatus::Ready
				&& FFoliageSnapshot::Build(FFoliageSnapshotInput::FromCooked(Cooked, 1), {}, Snapshot)
					   == EFoliageBuildStatus::Ready))
	{
		return false;
	}

	FGridTransmittancePort Media;
	Vision::Tests::FVisionAutomationPort Solid(2);
	FVisionTransmittancePort Joined;
	FVision Vision;
	FVisionProfile Profile;
	Profile.Limits = {1, 1, 1, 1, 2, 1, 1, 2, 4096 * 4};
	Profile.UnseenRefreshUs = 1'000'000;
	Profile.EvidenceTtlUs[0] = 900'000;
	if (!TestTrue(TEXT("Independent solid and foliage providers bind"),
			Media.Prepare({1, 2}) == EFoliageBuildStatus::Ready && Media.Publish(Snapshot) == EFoliageBuildStatus::Ready
				&& Joined.Prepare({1, 2}) == EVisionStatus::Ok
				&& Joined.BindProviders(Solid, Media) == EVisionStatus::Ok
				&& Vision.Prepare(Profile) == EVisionStatus::Ok))
	{
		return false;
	}

	FVisionObserver Observer;
	Observer.Entity = {1, 1};
	Observer.Audience = 17;
	Observer.Eye.Y = 1.0;
	FVisionTarget Target;
	Target.Entity = {2, 1};
	Target.Points[0] = {30.0, 1.0, 0.0};
	Target.PointMask = 1;
	Target.AngularSize = 2.0;
	const FVisionCandidateRef Reference{Target.Entity, 0};
	Observer.Nearby = std::span(&Reference, 1);
	const std::span<const FVisionObserver> Observers(&Observer, 1);
	const std::span<const FVisionTarget> Targets(&Target, 1);
	Joined.SetAdmission({1, 0, 1});
	TestTrue(TEXT("Admit and apply fractional chest evidence"),
		Vision.Update({1, 0, Observers, Targets}, Joined) == EVisionStatus::Ok
			&& Vision.Update({2, 10'000, Observers, Targets}, Joined) == EVisionStatus::Ok
			&& Vision.GetCounters().FailedResults == 0 && Media.GetStats().Exact == 1);
	TestTrue(TEXT("Half transmittance delays the glimpse to near 510 ms"),
		Vision.Update({3, 509'990, Observers, Targets}, Joined) == EVisionStatus::Ok && Vision.GetObservations().empty()
			&& Vision.Update({4, 510'010, Observers, Targets}, Joined) == EVisionStatus::Ok
			&& Vision.GetObservations().size() == 1 && Vision.GetObservations()[0].Stage == EVisionStage::Glimpse);
	return TestTrue(TEXT("Acknowledge every child before teardown"), Vision.Shutdown(Joined) == EVisionStatus::Ok
																		 && Joined.GetStats().Outstanding == 0
																		 && Media.GetStats().Outstanding == 0);
}
}
#endif
