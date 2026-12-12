#include "UtilityLiveProfileFixture.h"
#include "UtilityWorldFixture.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
struct FUtilityBaselineEvaluation
{
	FUtilityTick Tick;
	std::uint32_t Agent;
	std::uint64_t Count;
	bool bWoke;

	bool operator==(const FUtilityBaselineEvaluation&) const = default;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityCadenceBaselineTest, "NexusAI.Utility.Runtime.Baseline.Cadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityCadenceBaselineTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = FUtilityLiveProfileFixture::Make();
	FUtilityWorldFixture World;
	if (!TestFalse(TEXT("Baseline profile cooks"), static_cast<bool>(Asset.RecookAuthoring()))
		|| !TestTrue(TEXT("Baseline world starts"), World.Start()))
	{
		return false;
	}
	const std::array<UNexusUtilityAgentComponent*, 2> Agents{{World.Spawn(Asset), World.Spawn(Asset, true)}};
	for (UNexusUtilityAgentComponent* Agent : Agents)
	{
		if (!TestNotNull(TEXT("Baseline agent registers"), Agent))
		{
			return false;
		}
		const FUtilityFactSample Health{FUtilityLiveProfileFixture::Health, EUtilityFactType::Float32,
			EUtilityFactSource::OwnBody, 0.25};
		if (!TestFalse(TEXT("Baseline own-body fact accepted"),
			static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&Health, 1}))))
		{
			return false;
		}
	}

	// These fixed phases characterize the current stable IDs (near 1, far 2), including startup wakes.
	constexpr std::array<FUtilityBaselineEvaluation, 10> Expected{{
		{1, 1, 1, true}, {1, 2, 1, true}, {4, 1, 2, false}, {14, 1, 3, false},
		{24, 1, 4, false}, {32, 2, 2, false}, {34, 1, 5, false}, {44, 1, 6, false},
		{54, 1, 7, false}, {64, 1, 8, false}
	}};
	std::array<std::uint64_t, Agents.size()> PriorCounts{};
	std::size_t Cursor = 0;
	for (FUtilityTick Tick = 1; Tick <= 70; ++Tick)
	{
		World.Step();
		TestEqual(TEXT("One supplied fixed interval advances one baseline tick"), World.Host().GetUtilityFrame().Tick, Tick);
		std::uint32_t Evaluated = 0;
		for (std::size_t Index = 0; Index < Agents.size(); ++Index)
		{
			const FUtilityAgentObservation Observation = Agents[Index]->GetUtilityObservation();
			if (Observation.EvaluationCount == PriorCounts[Index])
			{
				continue;
			}
			const FUtilityBaselineEvaluation Actual{Observation.LastEvaluation, static_cast<std::uint32_t>(Index + 1),
				Observation.EvaluationCount, Observation.bLastEvaluationWoke};
			if (!TestTrue(FString::Printf(TEXT("Ordered cadence event %llu matches fixed baseline"),
				static_cast<unsigned long long>(Cursor)), Cursor < Expected.size() && Actual == Expected[Cursor]))
			{
				return false;
			}
			++Cursor;
			++Evaluated;
			PriorCounts[Index] = Observation.EvaluationCount;
		}
		TestEqual(TEXT("Host evaluation count agrees with emitted agent observations"),
			World.Host().GetUtilityFrame().Evaluated, Evaluated);
	}
	return TestEqual(TEXT("No baseline evaluation was omitted"), Cursor, Expected.size());
}

struct FUtilityBaselineDecision
{
	FUtilityTick Tick;
	std::uint32_t Runs;
	std::uint32_t Deferred;
	std::uint64_t Evaluations;
	FUtilityTick LastEvaluation;
	FUtilityTick WakeDelay;
	std::uint32_t Option;
	std::uint32_t Subject;
	std::uint64_t Revision;
	std::uint64_t Enters;
	std::uint64_t Exits;

	bool operator==(const FUtilityBaselineDecision&) const = default;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityDecisionBaselineTest, "NexusAI.Utility.Runtime.Baseline.Decisions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityDecisionBaselineTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityWorldFixture World;
	if (!TestFalse(TEXT("Baseline profile cooks"), static_cast<bool>(Asset.RecookAuthoring()))
		|| !TestTrue(TEXT("Baseline world starts"), World.Start()))
	{
		return false;
	}
	const std::uint64_t InitialRevision = Asset.AcquireRevision()->GetCooked().GetRevision();
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset, true);
	if (!TestNotNull(TEXT("Far baseline agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Health{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	if (!TestFalse(TEXT("Initial fact accepted"), static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&Health, 1}))))
	{
		return false;
	}
	std::array<FUtilityBaselineDecision, 7> Actual;
	auto StepAndRecord = [&World, Agent, &Actual](std::size_t Index)
	{
		World.Step();
		const FUtilityHostFrame Frame = World.Host().GetUtilityFrame();
		const FUtilityAgentObservation Observation = Agent->GetUtilityObservation();
		Actual[Index] = {Frame.Tick, Frame.Runs, Frame.Deferred, Observation.EvaluationCount,
			Observation.LastEvaluation, Observation.LastWakeDelay, Observation.Choice.Identity.Option,
			Observation.Choice.Identity.Target.Subject, Observation.Choice.Revision, Observation.EnterCount, Observation.ExitCount};
	};
	StepAndRecord(0);
	Asset.Options[0].Weight = 0.25F;
	if (!TestFalse(TEXT("Replacement profile cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const std::uint64_t ReplacementRevision = Asset.AcquireRevision()->GetCooked().GetRevision();
	TestTrue(TEXT("Replacement has a new revision"), ReplacementRevision != InitialRevision);
	World.Host().SetDecisionBudget(0);
	Agent->WakeUtility();
	for (std::size_t Index = 1; Index < 4; ++Index)
	{
		StepAndRecord(Index);
	}
	World.Host().SetDecisionBudget(1);
	StepAndRecord(4);
	const FUtilityFactSample Ready{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	const FUtilityTargetSample Target{{21, 1}, 100, 1.0F, std::span{&Ready, 1}};
	if (!TestFalse(TEXT("Target publication accepted"), static_cast<bool>(Agent->PublishTargets(1, std::span{&Target, 1}))))
	{
		return false;
	}
	StepAndRecord(5);
	if (!TestFalse(TEXT("Target revocation accepted"), static_cast<bool>(Agent->PublishTargets(2, {}))))
	{
		return false;
	}
	StepAndRecord(6);

	const std::array<FUtilityBaselineDecision, Actual.size()> Expected{{
		{1, 1, 0, 1, 1, 0, FFixture::HealOption, 0, InitialRevision, 1, 0},
		{2, 0, 1, 1, 1, 0, FFixture::HealOption, 0, InitialRevision, 1, 0},
		{3, 0, 1, 1, 1, 0, FFixture::HealOption, 0, InitialRevision, 1, 0},
		{4, 0, 1, 1, 1, 0, FFixture::HealOption, 0, InitialRevision, 1, 0},
		{5, 1, 0, 2, 5, 3, FFixture::RestOption, 0, ReplacementRevision, 2, 1},
		{6, 1, 0, 3, 6, 0, FFixture::TargetOption, 21, ReplacementRevision, 3, 2},
		{7, 1, 0, 4, 7, 0, FFixture::RestOption, 0, ReplacementRevision, 4, 3}
	}};
	for (std::size_t Index = 0; Index < Actual.size(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("Decision trace tick %llu matches fixed baseline"),
			static_cast<unsigned long long>(Index + 1)), Actual[Index] == Expected[Index]);
	}
	TestTrue(TEXT("Owner destruction unregisters the traced agent"), Agent->GetOwner()->Destroy());
	World.Step();
	TestEqual(TEXT("Removed agent produces no request or output at tick eight"), World.Host().GetUtilityFrame().Requests, 0U);
	TestEqual(TEXT("Removal preserves fixed-step progress"), World.Host().GetUtilityFrame().Tick, FUtilityTick{8});
	return true;
}
}
#endif
