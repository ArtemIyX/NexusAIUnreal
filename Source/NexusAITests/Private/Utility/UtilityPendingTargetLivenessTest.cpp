#include "UtilityLiveProfileFixture.h"

#include "UtilityWorldFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
class FUtilityPendingLiveness
{
public:
	[[nodiscard]] static bool Run(FAutomationTestBase& Test, bool bRevoke);
};

bool FUtilityPendingLiveness::Run(FAutomationTestBase& Test, bool bRevoke)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	FUtilityWorldFixture World;
	if (Asset.RecookAuthoring() || !World.Start())
	{
		Test.AddError(TEXT("Unable to initialize the liveness regression world"));
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Asset);
	if (!Test.TestNotNull(TEXT("Agent registers"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Health{FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25};
	const FUtilityFactSample Ready{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0};
	const FUtilityTargetSample Target{{11, 1}, 100, 1.0F, std::span{&Ready, 1}};
	Test.TestFalse(TEXT("Current body facts publish"), static_cast<bool>(Agent->SetOwnBodyFacts(std::span{&Health, 1})));
	Test.TestFalse(TEXT("Current target publishes"), static_cast<bool>(Agent->PublishTargets(1, std::span{&Target, 1})));
	World.Step();
	const FUtilityAgentObservation First = Agent->GetUtilityObservation();
	Test.TestEqual(TEXT("Current revision selects generation one"), First.Choice.Identity.Target.Generation, 1U);

	Asset.Facts[0].Type = ENexusUtilityFactType::Int32;
	Asset.Facts[0].Unit = ENexusUtilityFactUnit::Count;
	Asset.Options[0].GateClauses[0].Operand = 0.0;
	Asset.Facts[1].Type = ENexusUtilityFactType::Float32;
	if (!Test.TestFalse(TEXT("New blocked schema cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}

	const FUtilityFactSample LatestReady{FFixture::TargetReady, EUtilityFactType::Float32, EUtilityFactSource::SanitizedTarget, 1.0};
	const FUtilityTargetSample Latest{{11, 2}, 100, 1.0F, std::span{&LatestReady, 1}};
	const std::span<const FUtilityTargetSample> NewFrame = bRevoke
		? std::span<const FUtilityTargetSample>{} : std::span<const FUtilityTargetSample>{&Latest, 1};
	Test.TestFalse(TEXT("Authoritative target frame publishes under the pending schema"),
		static_cast<bool>(Agent->PublishTargets(2, NewFrame)));
	World.Step();
	const FUtilityAgentObservation Result = Agent->GetUtilityObservation();
	Test.TestEqual(TEXT("Incompatible retained body keeps old profile active"), Result.Choice.Revision, First.Choice.Revision);
	Test.TestEqual(TEXT("Old revision selects a safe target-free option"), Result.Choice.Identity.Option,
		static_cast<uint32>(FFixture::HealOption));
	Test.TestEqual(TEXT("The revoked or incompatible generation is no longer visible"), Result.Choice.Identity.Target.Subject, 0U);
	Test.TestEqual(TEXT("The outgoing HFSM state saw generation one"), Result.LastExit.Identity.Target.Generation, 1U);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityPendingTargetLivenessTest, "NexusAI.Utility.Runtime.PendingTargetLiveness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityPendingTargetLivenessTest::RunTest(const FString&)
{
	return FUtilityPendingLiveness::Run(*this, true) && FUtilityPendingLiveness::Run(*this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityTargetProjectionTest, "NexusAI.Utility.Runtime.TargetProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityTargetProjectionTest::RunTest(const FString&)
{
	using FFixture = FUtilityLiveProfileFixture;
	UNexusUtilityProfile& Asset = FFixture::Make();
	constexpr int32 ObsoleteId = 13;
	FNexusUtilityFact& Obsolete = Asset.Facts.AddDefaulted_GetRef();
	Obsolete.Id = ObsoleteId;
	Obsolete.Source = ENexusUtilityFactSource::SanitizedTarget;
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
	const std::array<FUtilityFactSample, 2> Samples{{
		{FFixture::TargetReady, EUtilityFactType::Bool, EUtilityFactSource::SanitizedTarget, 1.0},
		{ObsoleteId, EUtilityFactType::Float32, EUtilityFactSource::SanitizedTarget, 0.25}
	}};
	const FUtilityTargetSample Target{{11, 1}, 100, 1.0F, Samples};
	TestFalse(TEXT("Original target data is accepted"), static_cast<bool>(Agent->PublishTargets(1, std::span{&Target, 1})));
	World.Step();
	TestEqual(TEXT("Original revision selects the target"), Agent->GetUtilityObservation().Choice.Identity.Target.Subject, 11U);
	Asset.Facts.Pop();
	if (!TestFalse(TEXT("Retiring a target fact cooks"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const std::uint64_t Revision = Asset.AcquireRevision()->GetCooked().GetRevision();
	Agent->WakeUtility();
	World.Step();
	TestEqual(TEXT("Previously accepted target data projects onto the new schema"),
		Agent->GetUtilityObservation().Choice.Revision, Revision);
	TestEqual(TEXT("Known Ready value still qualifies the target"), Agent->GetUtilityObservation().Choice.Identity.Target.Subject, 11U);
	TestTrue(TEXT("Direct ingress still rejects obsolete fact IDs"),
		Agent->PublishTargets(2, std::span{&Target, 1}).Status == EUtilityProfileStatus::InvalidFact);
	Agent->WakeUtility();
	World.Step();
	TestEqual(TEXT("Projected target remains usable after adoption"), Agent->GetUtilityObservation().Choice.Identity.Target.Subject, 11U);
	return true;
}
}
#endif
