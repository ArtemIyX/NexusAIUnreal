#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "VisionAutomationPort.h"
#include "Vision/Vision.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Vision/Data/Structs/VisionTransition.h"
#include "Modules/ModuleManager.h"

#include <array>

namespace Nexus::Vision::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVisionModuleLinkTest, "NexusAI.Vision.ModuleLink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVisionModuleLinkTest::RunTest(const FString& /*Parameters*/)
{
	TestTrue(TEXT("Runtime module loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("NexusVision")));

	FVision Vision;
	FVisionProfile Profile;
	Profile.Limits = {1, 1, 1, 1, 2, 1, 1, 2, 4096 * 4};
	Profile.UnseenRefreshUs = 1'000'000;
	Profile.NoticedRefreshUs = 1'000'000;
	FVisionAutomationPort Port(Profile.Limits.MaxRaysPerFrame);
	if (!TestTrue(TEXT("Prepare portable core through Runtime DLL"), Vision.Prepare(Profile) == EVisionStatus::Ok))
	{
		return false;
	}
	TestTrue(TEXT("Prepared bounded footprint"), Vision.GetReservedBytes() > 0);
	std::array<FVisionObserver, 1> Observers{};
	std::array<FVisionTarget, 1> Targets{};
	Observers[0].Entity = {1, 1};
	Observers[0].Audience = 17;
	Targets[0].Entity = {2, 1};
	Targets[0].Points[0] = {30.0, 0.0, 0.0};
	Targets[0].Points[1] = {30.0, 0.0, 1.0};
	Targets[0].PointMask = 3;
	Targets[0].AngularSize = 2.0;
	const std::array<FVisionCandidateRef, 1> References{{{Targets[0].Entity, 0}}};
	Observers[0].Nearby = References;
	TestTrue(
		TEXT("Submit one chest and head refresh"), Vision.Update({1, 0, Observers, Targets}, Port) == EVisionStatus::Ok
													   && Vision.GetCounters().RaysScheduled == 2);
	TestTrue(TEXT("Consume reversed clear chest and blocked head"),
		Vision.Update({2, 10'000, Observers, Targets}, Port) == EVisionStatus::Ok && Vision.GetObservations().empty());
	TestTrue(TEXT("Use elapsed time and weighted visibility at stage boundary"),
		Vision.Update({3, 260'000, Observers, Targets}, Port) == EVisionStatus::Ok);
	const std::span<const FVisionObservation> Observations = Vision.GetObservations();
	TestTrue(TEXT("Published opaque observation and ready tick"),
		Observations.size() == 1 && Observations[0].Stage == EVisionStage::Glimpse && Observations[0].Audience == 17
			&& Observations[0].bHasFreshVisibility && Vision.GetTransitions().size() == 1);
	TestTrue(TEXT("Evidence expiry is sample tick based"),
		Vision.Update({4, 500'000, Observers, Targets}, Port) == EVisionStatus::Ok && !Vision.GetObservations().empty()
			&& !Vision.GetObservations().front().bHasFreshVisibility);
	TestTrue(TEXT("Release port after acknowledgement"), Vision.Shutdown(Port) == EVisionStatus::Ok);
	return true;
}
}
#endif
