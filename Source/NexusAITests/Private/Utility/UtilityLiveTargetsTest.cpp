#include "UtilityLiveProfileFixture.h"

#include "UtilityManualFixture.h"
#include "UtilityWorldFixture.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "Async/Async.h"
#include "GameFramework/Actor.h"

#include <functional>
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityLiveTargetsTest, "NexusAI.Utility.Runtime.LiveTargets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityLiveTargetsTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	if (!TestFalse(TEXT("Live target profile cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	FUtilityManualFixture World;
	if (!TestTrue(TEXT("World starts"), World.Start()))
	{
		return false;
	}
	FUtilityManualAgent* Agent = World.Spawn(Asset, true);
	if (!TestNotNull(TEXT("Far agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Observation{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	const std::span<const FUtilityFactSample> Sanitized{&Observation, 1};
	constexpr FUtilityTick LongLease = FUtilityManualFixture::FarPeriod;
	const std::array<FUtilityTargetSample, 5> Offered{{
		{{1, 2}, LongLease, 0.1F, Sanitized},
		{{21, 1}, LongLease, 1.0F, Sanitized},
		{{22, 1}, LongLease, 1.0F, Sanitized},
		{{23, 1}, LongLease, 1.0F, Sanitized},
		{{24, 1}, LongLease, 1.0F, Sanitized}
	}};
	TestFalse(TEXT("Bounded target publication prunes deterministically"),
		static_cast<bool>(Agent->PublishTargets(1, Offered)));
	World.Step();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	TestEqual(TEXT("Pruned lower-priority ID does not participate"), First.Choice.Identity.Target.Subject, 21U);
	TestEqual(TEXT("Identical scores tie by stable subject ID"), First.Choice.Identity.Option, static_cast<uint32>(FFixture::TargetOption));
	TestTrue(TEXT("Target is visible before HFSM Enter"), First.Choice.Identity.Target == First.LastEnter.Identity.Target);

	FUtilityTargetSample Replacement = Offered[1];
	Replacement.Key.Generation = 2;
	Replacement.ValidThrough = World.Host().GetUtilityFrame().Tick + 1;
	TestFalse(TEXT("New target generation publishes"),
		static_cast<bool>(Agent->PublishTargets(2, std::span{&Replacement, 1})));
	World.Step();
	const FUtilityAgentObservation Reentered = Agent->GetUtilityObservation();
	TestEqual(TEXT("Target-only generation change reenters the same leaf"), Reentered.EnterCount, First.EnterCount + 1);
	TestEqual(TEXT("Exit sees old generation"), Reentered.LastExit.Identity.Target.Generation, 1U);
	TestEqual(TEXT("Enter sees new generation"), Reentered.LastEnter.Identity.Target.Generation, 2U);

	TestTrue(TEXT("Stale generation is rejected even in a later frame"),
		static_cast<bool>(Agent->PublishTargets(3, std::span{Offered}.subspan(1, 1))));
	World.Step();
	const FUtilityAgentObservation Expired = Agent->GetUtilityObservation();
	TestEqual(TEXT("Expiry wakes the far agent for target-free selection"), Expired.Choice.Identity.Target.Subject, 0U);
	TestTrue(TEXT("Target expiry was admitted as wake"), Expired.bLastEvaluationWoke);
	TestFalse(TEXT("Completed empty frame accepts"),
		static_cast<bool>(Agent->PublishTargets(4, {})));
	World.Step();
	TestEqual(TEXT("Completed empty frame retains target-free option"), Agent->GetUtilityObservation().Choice.Identity.Option,
		static_cast<uint32>(FFixture::RestOption));
	TestTrue(TEXT("Revoked subject retains its generation high-water mark"),
		static_cast<bool>(Agent->PublishTargets(5, std::span{Offered}.subspan(1, 1))));
	FUtilityTargetSample PrunedOlder = Offered[0];
	PrunedOlder.Key.Generation = 1;
	TestTrue(TEXT("Pruned subject retains its generation high-water mark"),
		static_cast<bool>(Agent->PublishTargets(5, std::span{&PrunedOlder, 1})));

	const FUtilityTick Expiry = World.Host().GetUtilityFrame().Tick + 1;
	const std::array<FUtilityTargetSample, 5> CanAge{{
		{{31, 1}, Expiry, 1.0F, Sanitized},
		{{32, 1}, Expiry, 1.0F, Sanitized},
		{{33, 1}, Expiry, 1.0F, Sanitized},
		{{34, 1}, Expiry, 1.0F, Sanitized},
		{{35, 1}, Expiry + LongLease, 0.1F, Sanitized}
	}};
	World.Host().SetDecisionBudget(0);
	TestFalse(TEXT("All bounded targets are retained while due"),
		static_cast<bool>(Agent->PublishTargets(5, CanAge)));
	World.Step(2);
	World.Host().SetDecisionBudget(1);
	World.Step();
	TestEqual(TEXT("Fifth subject survives when the four higher priorities expire during deferral"),
		Agent->GetUtilityObservation().Choice.Identity.Target.Subject, 35U);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityTargetHistoryBoundTest, "NexusAI.Utility.Runtime.TargetHistoryBound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityTargetHistoryBoundTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityManualFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	FUtilityManualAgent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Observation{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	constexpr int32 MaxSubjects = 256;
	constexpr int32 TargetsPerFrame = 16;
	constexpr FUtilityTick Lease = 100;
	std::array<FUtilityTargetSample, TargetsPerFrame> Targets;
	std::uint64_t Sequence = 1;
	for (int32 Base = 0; Base < MaxSubjects; Base += TargetsPerFrame, ++Sequence)
	{
		for (int32 Index = 0; Index < TargetsPerFrame; ++Index)
		{
			Targets[Index] = {{static_cast<uint32>(Base + Index + 1), 1}, Lease, 1.0F, std::span{&Observation, 1}};
		}
		if (!TestFalse(TEXT("Accept target up to the history bound"), static_cast<bool>(Agent->PublishTargets(Sequence, Targets))))
		{
			return false;
		}
	}
	FUtilityTargetSample Additional = Targets.front();
	Additional.Key.Subject = MaxSubjects + 1;
	TestTrue(TEXT("Exhausted target history rejects a new subject"),
		Agent->PublishTargets(Sequence, std::span{&Additional, 1}).Status == EUtilityProfileStatus::CountLimit);
	World.Step();
	TestEqual(TEXT("History exhaustion preserves the last accepted target frame"),
		Agent->GetUtilityObservation().Choice.Identity.Target.Subject, static_cast<uint32>(MaxSubjects - TargetsPerFrame + 1));

	FUtilityTargetSample Existing = Targets.back();
	Existing.Key.Generation = 2;
	TestFalse(TEXT("Failed publication does not consume sequence; existing subject can update"),
		static_cast<bool>(Agent->PublishTargets(Sequence, std::span{&Existing, 1})));
	World.Step();
	TestEqual(TEXT("Exhausted history still permits generation advances for known subjects"),
		Agent->GetUtilityObservation().Choice.Identity.Target.Generation, 2U);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityWorldLifetimeTest, "NexusAI.Utility.Runtime.WorldLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityWorldLifetimeTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	FUtilityWorldFixture World;
	if (!TestTrue(TEXT("Actual Game world starts"), World.Start()))
	{
		return false;
	}
	UNexusUtilityProfile& Asset = FFixture::Make();
	if (!TestFalse(TEXT("Valid asset cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Valid component spawns"), Agent)
		|| !TestTrue(TEXT("Registration acknowledges through endpoints"), World.AwaitRegistered(*Agent))
		|| !TestTrue(TEXT("Real Utility decision arrives"), World.AwaitEvaluation(*Agent, 0)))
	{
		return false;
	}
	const FNexusUtilityClientHandle Handle = Agent->GetUtilityClientHandle();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	TFuture<bool> OffThread = Async(EAsyncExecution::ThreadPool, [Agent] {
		const FUtilityFactSample Value{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
		return Agent->SetOwnBodyFacts(std::span{&Value, 1}).Status == EUtilityProfileStatus::InvalidLayout
			&& Agent->GetUtilityClientHandle().Token.Generation == 0
			&& Agent->GetUtilityObservation().EvaluationCount == 0;
	});
	TestTrue(TEXT("Engine-facing calls reject off-thread use safely"), OffThread.Get());
	Agent->Profile = nullptr;
	World.SampleAndPump();
	Agent->WakeUtility();
	TestTrue(TEXT("Pinned active revision survives clearing the external asset"),
		World.AwaitEvaluation(*Agent, First.EvaluationCount, First.Choice.Revision));
	TestTrue(TEXT("Owner destruction requests protected retirement"), Agent->GetOwner()->Destroy());
	FUtilityClientProgress Progress;
	static_cast<void>(Handle.Session->Pump({}, Progress));
	FUtilityClientMirror Retiring;
	TestTrue(TEXT("Old local token cannot expose new observations after retirement"),
		Handle.Session->ReadMirror(Handle.Token, Retiring).Status == EUtilityClientStatus::StaleToken || Retiring.bRetiring);
	return true;
}
}
#endif
