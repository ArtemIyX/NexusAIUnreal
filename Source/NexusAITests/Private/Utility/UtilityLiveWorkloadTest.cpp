#include "UtilityWorldFixture.h"

#include "Utility/NexusUtilityProfile.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
class FUtilityLiveWorkload
{
public:
	[[nodiscard]] static bool Run(FAutomationTestBase& Test, int32 FarCount);

private:
	[[nodiscard]] static UNexusUtilityProfile& MakeProfile();
	[[nodiscard]] static FString Percentiles(std::span<std::uint64_t> Samples);

	static constexpr int32 NearCount = 100;
	static constexpr int32 Options = 20;
	static constexpr int32 Considerations = 4;
	static constexpr int32 Warmup = 140;
	static constexpr int32 Samples = 560;
};

UNexusUtilityProfile& FUtilityLiveWorkload::MakeProfile()
{
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	Profile.ProfileId = 72;
	Profile.FallbackOptionId = Options;
	FNexusUtilityBucket& Main = Profile.Buckets.AddDefaulted_GetRef();
	Main.Id = 1;
	Main.Rank = 2;
	Profile.Buckets.AddDefaulted_GetRef().Id = 2;
	for (int32 Fact = 1; Fact <= Considerations; ++Fact)
	{
		Profile.Facts.AddDefaulted_GetRef().Id = Fact;
	}
	for (int32 Index = 1; Index <= Options; ++Index)
	{
		FNexusUtilityOption& Option = Profile.Options.AddDefaulted_GetRef();
		Option.Id = Index;
		Option.HfsmStateId = Index;
		Option.BucketId = Index == Options ? 2 : 1;
		if (Index != Options)
		{
			for (int32 Fact = 1; Fact <= Considerations; ++Fact)
			{
				FNexusUtilityConsideration& Consideration = Option.Considerations.AddDefaulted_GetRef();
				Consideration.FactId = Fact;
				Consideration.CurveShape = Index % 2 == 0 ? ENexusUtilityCurveShape::Linear : ENexusUtilityCurveShape::Inverse;
			}
		}
	}
	return Profile;
}

bool FUtilityLiveWorkload::Run(FAutomationTestBase& Test, int32 FarCount)
{
	UNexusUtilityProfile& Profile = MakeProfile();
	FUtilityWorldFixture World;
	if (Profile.RecookAuthoring() || !World.Start())
	{
		Test.AddError(TEXT("Unable to start the cooked Utility workload"));
		return false;
	}
	const int32 AgentCount = NearCount + FarCount;
	constexpr int32 ValueSteps = 17;
	for (int32 Index = 0; Index < AgentCount; ++Index)
	{
		UNexusUtilityAgentComponent* Agent = World.Spawn(Profile, Index >= NearCount);
		if (!Agent)
		{
			Test.AddError(TEXT("Unable to spawn Utility workload agent"));
			return false;
		}
		std::array<FUtilityFactSample, Considerations> Body;
		for (int32 Fact = 0; Fact < Considerations; ++Fact)
		{
			const double Value = static_cast<double>((Index + Fact) % ValueSteps) / (ValueSteps - 1);
			Body[Fact] = {static_cast<uint32>(Fact + 1), EUtilityFactType::Float32, EUtilityFactSource::OwnBody, Value};
		}
		if (Agent->SetOwnBodyFacts(Body))
		{
			Test.AddError(TEXT("Unable to install Utility workload facts"));
			return false;
		}
	}
	World.Host().SetMeasureDecisionTime(true);
	World.Step(Warmup);
	std::array<std::uint64_t, Samples> Evaluator;
	std::array<std::uint64_t, Samples> Decision;
	std::uint64_t Evaluations = 0;
	std::uint64_t CandidateRows = 0;
	std::uint64_t Deferrals = 0;
	std::uint64_t CadenceWaits = 0;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		World.Step();
		const FUtilityHostFrame Frame = World.Host().GetUtilityFrame();
		Evaluator[Index] = Frame.EvaluatorCycles;
		Decision[Index] = Frame.DecisionCycles;
		Evaluations += Frame.Evaluated;
		CandidateRows += Frame.Candidates;
		Deferrals += Frame.Deferred;
		CadenceWaits += Frame.Waits;
	}
	const std::size_t Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	const bool bCadence = Evaluations == NearCount * (Samples / UNexusUtilityWorldSubsystem::NearPeriod)
		+ FarCount * (Samples / UNexusUtilityWorldSubsystem::FarPeriod);
	Test.TestTrue(TEXT("Own-body workload uses expected near and far cadence"), bCadence);
	Test.TestEqual(TEXT("Warmed Utility world performs no fallible allocation"), Allocations, std::size_t{0});
	Test.AddInfo(FString::Printf(TEXT("UtilityWorld near=%d far=%d near_hz=7 far_hz=1 options=%d considerations=%d "
		"warmup=%d samples=%d evaluations=%llu candidates=%llu deferrals=%llu waits=%llu runtime_alloc=%llu "
		"evaluator_p50/p95/p99_us=%s decision_p50/p95/p99_us=%s"), NearCount, FarCount, Options,
		Considerations, Warmup, Samples, static_cast<unsigned long long>(Evaluations),
		static_cast<unsigned long long>(CandidateRows), static_cast<unsigned long long>(Deferrals),
		static_cast<unsigned long long>(CadenceWaits), static_cast<unsigned long long>(Allocations),
		*Percentiles(Evaluator), *Percentiles(Decision)));
	return bCadence && Allocations == 0;
}

FString FUtilityLiveWorkload::Percentiles(std::span<std::uint64_t> Values)
{
	std::sort(Values.begin(), Values.end());
	constexpr FUtilityIndex Scale = 100;
	constexpr double MicrosPerMilli = 1000.0;
	const double Median = FPlatformTime::ToMilliseconds64(Values[(Values.size() * 50 + Scale - 1) / Scale - 1]);
	const double P95 = FPlatformTime::ToMilliseconds64(Values[(Values.size() * 95 + Scale - 1) / Scale - 1]);
	const double P99 = FPlatformTime::ToMilliseconds64(Values[(Values.size() * 99 + Scale - 1) / Scale - 1]);
	return FString::Printf(TEXT("%.3f/%.3f/%.3f"), Median * MicrosPerMilli, P95 * MicrosPerMilli, P99 * MicrosPerMilli);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityLiveWorkloadTest, "NexusAI.Performance.Utility.LiveWorkload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FUtilityLiveWorkloadTest::RunTest(const FString&)
{
	return FUtilityLiveWorkload::Run(*this, 0) && FUtilityLiveWorkload::Run(*this, 500);
}
}
#endif
