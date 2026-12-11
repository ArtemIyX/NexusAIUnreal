#include "UtilityLiveProfileFixture.h"

#include "UtilityWorldFixture.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityLiveDecisionTest, "NexusAI.Utility.Runtime.LiveDecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityLiveDecisionTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	if (!TestFalse(TEXT("Live asset cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	FUtilityWorldFixture World;
	if (!TestTrue(TEXT("Start a real game world"), World.Start()))
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample BodyHealth{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	TestFalse(TEXT("Own-body health enters Utility"), static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&BodyHealth, 1})));
	World.Step();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	TestEqual(TEXT("Low own-body health chooses Heal"), First.Choice.Identity.Option, static_cast<uint32>(FFixture::HealOption));
	TestEqual(TEXT("Heal entered through HFSM"), First.LastEnter.HfsmBinding, static_cast<uint32>(FFixture::HealOption));
	TestTrue(TEXT("First decision was admitted as a wake"), First.bLastEvaluationWoke);

	Asset.Options[0].Weight = 0.25F;
	if (!TestFalse(TEXT("Recook healthy asset"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const std::uint64_t Revision = Asset.AcquireRevision()->GetCooked().GetRevision();
	World.Host().SetDecisionBudget(0);
	Agent->WakeUtility();
	World.Step(3);
	const FUtilityAgentObservation Deferred = Agent->GetUtilityObservation();
	TestEqual(TEXT("Budget deferral keeps old revision"), Deferred.Choice.Revision, First.Choice.Revision);
	TestEqual(TEXT("One due request was deferred"), World.Host().GetUtilityFrame().Deferred, 1U);

	World.Host().SetDecisionBudget(1);
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	World.Step();
	const FUtilityAgentObservation Switched = Agent->GetUtilityObservation();
	TestTrue(TEXT("Wake survives budget deferral"), Switched.bLastEvaluationWoke && Switched.LastWakeDelay >= 3);
	TestEqual(TEXT("New cooked revision used on the next admitted decision"), Switched.Choice.Revision, Revision);
	TestEqual(TEXT("Rest enters after the weight revision"), Switched.LastEnter.Identity.Option,
		static_cast<uint32>(FFixture::RestOption));
	TestEqual(TEXT("Heal sees its previous choice at Exit"), Switched.LastExit.Revision, First.Choice.Revision);
	TestTrue(TEXT("One choice pair is visible before Rest Enter"), Switched.LastEnter.Identity == Switched.Choice.Identity);
	TestEqual(TEXT("Admitted decision has no RuntimeSupport allocation attempts"),
		RuntimeSupport::FFallibleAllocation::AllocationAttempts(), Before);

	Asset.Options[0].Weight = -1.0F;
	TestTrue(TEXT("Invalid authoring does not cook"), static_cast<bool>(Asset.RecookAuthoring()));
	Agent->WakeUtility();
	World.Step();
	TestEqual(TEXT("Rejected cook leaves the agent on the revision"), Agent->GetUtilityObservation().Choice.Revision, Revision);

	Asset.Options[0].Weight = 1.0F;
	constexpr int32 UnknownBinding = 987;
	Asset.Options[0].HfsmStateId = UnknownBinding;
	Asset.Facts[0].Maximum = 2.0;
	Asset.Facts[0].Unit = ENexusUtilityFactUnit::Unitless;
	TestFalse(TEXT("Independent asset can cook an unmapped binding"), static_cast<bool>(Asset.RecookAuthoring()));
	FUtilityFactSample PendingOnly = BodyHealth;
	PendingOnly.Value = 1.5;
	TestTrue(TEXT("Input valid only for a rejected binding is rejected"),
		static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&PendingOnly, 1})));
	Agent->WakeUtility();
	World.Step();
	TestEqual(TEXT("Agent rejects a revision with an unbound target state"), Agent->GetUtilityObservation().Choice.Revision, Revision);

	Asset.Options[0].HfsmStateId = FFixture::HealOption;
	Asset.Facts[0].Maximum = 1.0;
	Asset.Facts[0].Unit = ENexusUtilityFactUnit::Fraction;
	Asset.Options.RemoveAt(1);
	TestFalse(TEXT("Active option removal recooks"), static_cast<bool>(Asset.RecookAuthoring()));
	World.Step();
	const FUtilityAgentObservation Removed = Agent->GetUtilityObservation();
	TestEqual(TEXT("Removed active option exits via HFSM"), Removed.LastExit.HfsmBinding, static_cast<uint32>(FFixture::RestOption));
	TestEqual(TEXT("Removed option wakes and reselects Heal"), Removed.LastEnter.HfsmBinding, static_cast<uint32>(FFixture::HealOption));
	TestTrue(TEXT("Active removal schedules immediate wake"), Removed.bLastEvaluationWoke);

	Agent->CompleteUtilityOption();
	Agent->CompleteUtilityOption();
	World.Step();
	const FUtilityAgentObservation Cooling = Agent->GetUtilityObservation();
	TestEqual(TEXT("Completion cooldown chooses Idle"), Cooling.Choice.Identity.Option, static_cast<uint32>(FFixture::IdleOption));
	World.Step(UNexusUtilityWorldSubsystem::NearPeriod + 7);
	TestEqual(TEXT("Heal can enter after authored cooldown"),
		Agent->GetUtilityObservation().Choice.Identity.Option, static_cast<uint32>(FFixture::HealOption));
	AddInfo(FString::Printf(TEXT("Live own-body Health=0.25, Heal Exit -> Rest Enter, deferral %llu ticks, revision %llu"),
		static_cast<unsigned long long>(Switched.LastWakeDelay), static_cast<unsigned long long>(Revision)));
	return true;
}
}
#endif
