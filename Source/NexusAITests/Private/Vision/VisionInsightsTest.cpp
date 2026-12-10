#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "VisionAutomationPort.h"
#include "Vision/Vision.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionProfile.h"

#include <array>
#include <chrono>
#include <vector>

namespace Nexus::Vision::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVisionInsightsWorkload, "NexusAI.Vision.Insights.Workload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVisionInsightsWorkload::RunTest(const FString& /*Parameters*/)
{
	constexpr std::size_t NearCount = 100;
	constexpr std::size_t FarCount = 500;
	constexpr std::size_t ObserverCount = NearCount + FarCount;
	constexpr std::size_t TargetCount = 20;
	constexpr std::size_t Samples = 180;
	constexpr FVisionTimeUs TickUs = 16'667;
	FVisionProfile Profile;
	FVisionAutomationPort Port(Profile.Limits.MaxRaysPerFrame);
	FVision Vision;
	if (!TestTrue(TEXT("Prepare mixed workload"), Vision.Prepare(Profile) == EVisionStatus::Ok))
	{
		return false;
	}
	std::array<FVisionTarget, TargetCount> Targets{};
	std::array<FVisionCandidateRef, TargetCount> References{};
	for (std::size_t Index = 0; Index < TargetCount; ++Index)
	{
		Targets[Index].Entity = {ObserverCount + Index + 1U, 1};
		Targets[Index].Points[0] = {20.0 + static_cast<double>(Index), 0.0, 0.0};
		Targets[Index].Points[1] = {Targets[Index].Points[0].X, 0.0, 0.6};
		Targets[Index].PointMask = 3;
		Targets[Index].AngularSize = 2.0;
		References[Index] = {Targets[Index].Entity, Index};
	}
	std::vector<FVisionObserver> Observers(ObserverCount);
	for (std::size_t Index = 0; Index < ObserverCount; ++Index)
	{
		Observers[Index].Entity = {Index + 1U, 1};
		Observers[Index].Audience = Index + 1U;
		Observers[Index].Tier = Index < NearCount ? EVisionTier::Near : EVisionTier::Far;
		Observers[Index].Nearby = References;
	}
	using FClock = std::chrono::steady_clock;
	const FClock::time_point Start = FClock::now();
	std::size_t Scheduled = 0;
	std::size_t Deferred = 0;
	std::size_t Visits = 0;
	for (FVisionFrameId Sample = 0; Sample < Samples; ++Sample)
	{
		const EVisionStatus Status = Vision.Update({Sample + 1, Sample * TickUs, Observers, Targets}, Port);
		const FVisionCounters Work = Vision.GetCounters();
		if (Status != EVisionStatus::Ok || Work.RaysScheduled > Profile.Limits.MaxRaysPerFrame)
		{
			(void)Vision.Shutdown(Port);
			return TestTrue(TEXT("Mixed workload respects ray budget"), false);
		}
		Scheduled += Work.RaysScheduled;
		Deferred += Work.RaysDeferred;
		Visits += Work.CandidateVisits;
	}
	const std::chrono::microseconds Elapsed =
		std::chrono::duration_cast<std::chrono::microseconds>(FClock::now() - Start);
	const bool bIsClosed = Vision.Shutdown(Port) == EVisionStatus::Ok;
	UE_LOG(LogTemp, Display,
		TEXT(
			"NexusAI.Vision mixed workload: frames=%llu elapsed_us=%llu bytes=%llu visits=%llu scheduled=%llu deferred=%llu"),
		static_cast<unsigned long long>(Samples), static_cast<unsigned long long>(Elapsed.count()),
		static_cast<unsigned long long>(Vision.GetReservedBytes()), static_cast<unsigned long long>(Visits),
		static_cast<unsigned long long>(Scheduled), static_cast<unsigned long long>(Deferred));
	return TestTrue(TEXT("Exercised saturation and acknowledged cleanup"),
		bIsClosed && Scheduled != 0 && Deferred != 0 && Visits == Samples * ObserverCount * TargetCount);
}
}
#endif
