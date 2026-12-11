#include "UtilityLiveProfileFixture.h"

#include "UtilityWorldFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilitySchemaReloadTest, "NexusAI.Utility.Runtime.SchemaReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilitySchemaReloadTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!TestNotNull(TEXT("Agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample ActiveHealth{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	const FUtilityFactSample ActiveTargetValue{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 0.0};
	const FUtilityTargetSample Target{{11, 1}, 100, 1.0F, std::span{&ActiveTargetValue, 1}};
	TestFalse(TEXT("Active own-body fact is present"),
		static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&ActiveHealth, 1})));
	TestFalse(TEXT("Active target fact is present"), static_cast<bool>(Agent->PublishTargets(1, std::span{&Target, 1})));
	World.Step();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	TestEqual(TEXT("Active-only body sample chooses Heal"), First.Choice.Identity.Option, static_cast<uint32>(FFixture::HealOption));

	constexpr int32 NewHealth = 12;
	Asset.Facts[0].Id = NewHealth;
	Asset.Facts[1].Type = ENexusUtilityFactType::Float32;
	Asset.Options[0].GateClauses[0].FactId = NewHealth;
	Asset.Options[0].Considerations[0].FactId = NewHealth;
	if (!TestFalse(TEXT("New typed schema cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityFactSample PendingHealth{NewHealth, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.2};
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		TestTrue(TEXT("Staging OOM preserves the current provider frame"),
			Agent->SetOwnBodyFacts(std::span{&PendingHealth, 1}, true).Status == EUtilityProfileStatus::AllocationFailure);
	}
	TestFalse(TEXT("New-schema body frame may stage before admission"),
		static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&PendingHealth, 1}, true)));
	World.Step();
	const FUtilityAgentObservation Rejected = Agent->GetUtilityObservation();
	TestEqual(TEXT("Incompatible retained target leaves the prior revision active"), Rejected.Choice.Revision, First.Choice.Revision);
	TestEqual(TEXT("Failed new schema keeps the active-only health fact"),
		Rejected.Choice.Identity.Option, First.Choice.Identity.Option);
	TestEqual(TEXT("Old revision completed another valid evaluation"), Rejected.EvaluationCount, First.EvaluationCount + 1);

	const std::uint64_t PendingSchema = Asset.AcquireRevision()->GetCooked().GetSchemaFingerprint();
	Asset.Options[0].Weight = 0.9F;
	if (!TestFalse(TEXT("Weight-only follow-up cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Proposed = Asset.AcquireRevision();
	TestEqual(TEXT("Weight-only change retains the staged schema"), Proposed->GetCooked().GetSchemaFingerprint(), PendingSchema);
	const FUtilityFactSample NewTargetValue{FFixture::TargetReady, EUtilityFactType::Float32, EUtilityFactSource::SanitizedTarget, 0.0};
	FUtilityTargetSample NewTarget = Target;
	NewTarget.Facts = std::span{&NewTargetValue, 1};
	TestFalse(TEXT("Coherent pending target update is accepted after a failed admission"),
		static_cast<bool>(Agent->PublishTargets(2, std::span{&NewTarget, 1})));
	World.Step();
	const FUtilityAgentObservation Adopted = Agent->GetUtilityObservation();
	TestEqual(TEXT("Corrected staged facts reopen and promote the pending revision"), Adopted.Choice.Revision,
		Proposed->GetCooked().GetRevision());
	TestEqual(TEXT("Pending own-body samples survive the same-schema recook"), Adopted.Choice.Identity.Option,
		static_cast<uint32>(FFixture::HealOption));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilitySchemaExpiryTest, "NexusAI.Utility.Runtime.SchemaExpiry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilitySchemaExpiryTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset, true);
	if (!TestNotNull(TEXT("Far agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Health{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	const FUtilityFactSample Observation{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 0.0};
	constexpr FUtilityTick Expiry = 4;
	const FUtilityTargetSample Target{{11, 1}, Expiry, 1.0F, std::span{&Observation, 1}};
	TestFalse(TEXT("Active own-body sample is present"),
		static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&Health, 1})));
	TestFalse(TEXT("Old-schema target is retained through expiry"), static_cast<bool>(Agent->PublishTargets(1, std::span{&Target, 1})));
	World.Step();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	TestEqual(TEXT("Heal starts before active removal"), First.Choice.Identity.Option, static_cast<uint32>(FFixture::HealOption));

	Asset.Facts[1].Type = ENexusUtilityFactType::Float32;
	Asset.Options.RemoveAt(0);
	if (!TestFalse(TEXT("Pending schema removes Heal"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const std::uint64_t Proposed = Asset.AcquireRevision()->GetCooked().GetRevision();
	World.Step();
	const FUtilityAgentObservation Suppressed = Agent->GetUtilityObservation();
	TestTrue(TEXT("Active removal attempted a wake once"), Suppressed.bLastEvaluationWoke
		&& Suppressed.EvaluationCount == First.EvaluationCount + 1);
	TestEqual(TEXT("Still-live incompatible target initially rejects the schema"), Suppressed.Choice.Revision, First.Choice.Revision);
	TestFalse(TEXT("Quiet per-tick body publication is accepted"),
		static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&Health, 1}, false)));
	World.Step();
	TestEqual(TEXT("Quiet publication does not repeat the forced removal wake"),
		Agent->GetUtilityObservation().EvaluationCount, Suppressed.EvaluationCount);
	for (FUtilityTick Step = 0; Step < UNexusUtilityWorldSubsystem::FarPeriod + Expiry; ++Step)
	{
		if (Agent->SetOwnBodyFacts(std::span{&Health, 1}, false))
		{
			AddError(TEXT("Quiet body updates failed while awaiting normal cadence"));
			return false;
		}
		World.Step();
	}
	const FUtilityAgentObservation Adopted = Agent->GetUtilityObservation();
	TestFalse(TEXT("Expiry recovery happened on normal cadence"), Adopted.bLastEvaluationWoke);
	TestEqual(TEXT("Normal cadence retries and adopts after incompatible targets expire"), Adopted.Choice.Revision, Proposed);
	TestEqual(TEXT("Periodic adoption can now enter Rest"), Adopted.Choice.Identity.Option, static_cast<uint32>(FFixture::RestOption));
	return true;
}
}
#endif
