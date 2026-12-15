#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "UtilityFixtureVerification.h"
#include "Utility/UtilityFixtureRunner.h"
#include "Utility/UtilityWeightFitter.h"
#include "Editor.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include <cmath>

namespace Nexus::Utility::Tests
{
class FUtilityFitTestData
{
public:
	[[nodiscard]] static UNexusUtilityFixtureSet& MakeSet(UNexusUtilityProfile& Profile);
	[[nodiscard]] static FUtilityFitResult Fit(const UNexusUtilityProfile& Profile, const UNexusUtilityFixtureSet& Set,
		int64 StepLimit = FUtilityWeightFitter::MaxSteps);
	[[nodiscard]] static EUtilityFitApplyStatus Apply(UNexusUtilityProfile& Profile, const UNexusUtilityFixtureSet& Set,
		const FUtilityFitResult& Proposal);
	[[nodiscard]] static const FUtilityFitWeight* FindWeight(const FUtilityFitResult& Result, int32 Id);
	static void RemovePersonality(UNexusUtilityProfile& Profile);
};

UNexusUtilityFixtureSet& FUtilityFitTestData::MakeSet(UNexusUtilityProfile& Profile)
{
	UNexusUtilityFixtureSet& Set = *NewObject<UNexusUtilityFixtureSet>();
	Set.SetId = 901;
	Set.Profile = &Profile;
	Set.Fixtures.Add(FUtilityFixtureVerification::Passing(1));
	return Set;
}

FUtilityFitResult FUtilityFitTestData::Fit(const UNexusUtilityProfile& Profile, const UNexusUtilityFixtureSet& Set, int64 StepLimit)
{
	const UNexusUtilityFixtureSet* Sets[]{&Set};
	return FUtilityWeightFitter::Fit(Profile, Sets, StepLimit);
}

EUtilityFitApplyStatus FUtilityFitTestData::Apply(UNexusUtilityProfile& Profile, const UNexusUtilityFixtureSet& Set,
	const FUtilityFitResult& Proposal)
{
	const UNexusUtilityFixtureSet* Sets[]{&Set};
	return FUtilityWeightFitter::Apply(Profile, Sets, Proposal);
}

const FUtilityFitWeight* FUtilityFitTestData::FindWeight(const FUtilityFitResult& Result, int32 Id)
{
	for (const FUtilityFitWeight& Weight : Result.Weights)
	{
		if (Weight.OptionId == static_cast<FUtilityOptionId>(Id))
		{
			return &Weight;
		}
	}
	return nullptr;
}

void FUtilityFitTestData::RemovePersonality(UNexusUtilityProfile& Profile)
{
	Profile.Options[0].PersonalityFactId = 0;
	Profile.Options[0].MinPersonalityMultiplier = 1.0F;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitFeasibleTest, "NexusAI.Utility.Fit.Feasible",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitFeasibleTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	Profile.Options[0].Weight = 0.8F;
	Profile.Options[0].bIsWeightLocked = true;
	Profile.Options[2].Weight = 0.9F;
	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	Set.Fixtures[0].ExpectedOrder.Add({FFixture::Rest, 0});
	Set.Fixtures[0].MinimumRelativeMargin = 0.1;
	FNexusUtilityDecisionFixture& Second = Set.Fixtures.Add_GetRef(FFixture::Passing(13));
	Second.Cooldowns.Add({FFixture::Rest, 5});
	Set.Fixtures.Swap(0, 1);

	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		const FUtilityFitResult Failed = FFit::Fit(Profile, Set);
		TestTrue(TEXT("Evidence allocation failure yields no proposal"),
			Failed.Status == EUtilityFitStatus::Invalid && Failed.Reason == EUtilityFitReason::AllocationFailure
			&& Failed.Weights.IsEmpty());
		TestTrue(TEXT("Apply rejects a proposal with failed evidence allocation"),
			FFit::Apply(Profile, Set, Failed) == EUtilityFitApplyStatus::InvalidProposal);
	}

	const FUtilityFitResult First = FFit::Fit(Profile, Set);
	const FUtilityFitResult Repeat = FFit::Fit(Profile, Set);
	if (!TestTrue(TEXT("Incompatible authored weights yield a verified fitted proposal"),
		First.Status == EUtilityFitStatus::VerifiedProposal && Repeat.Status == First.Status
		&& First.Weights.Num() == 4 && Repeat.Weights.Num() == First.Weights.Num()))
	{
		return false;
	}
	TestEqual(TEXT("Fit leaves authored weight intact"), Profile.Options[2].Weight, 0.9F);
	TestFalse(TEXT("Fit leaves the initially unpublished asset intact"), static_cast<bool>(Profile.AcquireRevision()));
	TestEqual(TEXT("Locked weight is exact"), First.Weights[0].Proposed, 0.8F);
	TestTrue(TEXT("Order requires Rest to remain positive at its inclusive threshold"), First.Weights[2].Proposed == 0.5F);
	TestTrue(TEXT("Both affected fixtures verified and sorted by stable ID"), First.Scenarios.Num() == 2
		&& First.Scenarios[0].FixtureId == 1 && First.Scenarios[1].FixtureId == 13
		&& First.Scenarios[0].SmallestMargin && *First.Scenarios[0].SmallestMargin >= 0.1);
	TestEqual(TEXT("Fit step count is repeatable"), First.Steps, Repeat.Steps);
	TestEqual(TEXT("Minimized slack is repeatable"), First.ModeledMinimumLogSlack, Repeat.ModeledMinimumLogSlack);
	for (int32 Index = 0; Index < First.Weights.Num(); ++Index)
	{
		TestEqual(TEXT("Stable option ID at index"), First.Weights[Index].OptionId, Repeat.Weights[Index].OptionId);
		TestEqual(TEXT("Float weight is repeatable"), First.Weights[Index].Proposed, Repeat.Weights[Index].Proposed);
	}

	const FUtilityFitResult Capped = FFit::Fit(Profile, Set, 1);
	TestTrue(TEXT("Work cap exposes no trial weights"), Capped.Status == EUtilityFitStatus::Capped
		&& Capped.Reason == EUtilityFitReason::WorkLimit && Capped.Weights.IsEmpty() && Capped.Steps <= 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitThresholdTest, "NexusAI.Utility.Fit.RankThresholds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitThresholdTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	FFit::RemovePersonality(Profile);
	Profile.Options[2].BucketId = 30;
	Profile.Options[2].bIsWeightLocked = true;
	FNexusUtilityBucket& Bucket = Profile.Buckets.AddDefaulted_GetRef();
	Bucket.Id = 30;
	Bucket.Rank = 1;
	Bucket.ActivationThreshold = 0.5;
	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	FNexusUtilityDecisionFixture& Fixture = Set.Fixtures[0];
	Fixture.ExpectedWinner = {FFixture::Rest, 0};
	Fixture.ExpectedOrder = {{FFixture::Rest, 0}, {FFixture::Idle, 0}};
	Fixture.MinimumRelativeMargin = 4.0;

	FUtilityFitResult Result = FFit::Fit(Profile, Set);
	const FUtilityFitWeight* Heal = FFit::FindWeight(Result, FFixture::Heal);
	TestTrue(TEXT("Higher rank suppressed strictly before the lower rank can win at its threshold"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Heal && Heal->Proposed * 0.75 < 0.5
		&& Result.Scenarios.Num() == 1 && !Result.Scenarios[0].SmallestMargin);
	Profile.Options[1].bIsWeightLocked = true;
	Fixture.Facts.Add({FFixture::Ready, ENexusUtilityFactType::Bool, ENexusUtilityFactSource::OwnBody, 1.0});
	Profile.Buckets[0].ActivationThreshold = std::nextafter(0.5, 1.0);
	Result = FFit::Fit(Profile, Set);
	Heal = FFit::FindWeight(Result, FFixture::Heal);
	TestTrue(TEXT("A locked half weight just below a higher threshold leaves another option adjustable"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Heal && Heal->Before == 1.0F && Heal->Proposed < 1.0F);

	Fixture.Facts.Reset();
	Profile.Buckets[0].ActivationThreshold = 0.0;
	Result = FFit::Fit(Profile, Set);
	Heal = FFit::FindWeight(Result, FFixture::Heal);
	TestTrue(TEXT("A zero-threshold higher rank requires exact zero suppression"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Heal && Heal->Proposed == 0.0F);

	Profile.Options[2].bIsWeightLocked = false;
	Profile.Options[2].MinWeight = 0.5F;
	const float NextWeight = std::nextafter(0.5F, 1.0F);
	Profile.Options[2].MaxWeight = NextWeight;
	Bucket.ActivationThreshold = std::nextafter(0.5, 1.0);
	Result = FFit::Fit(Profile, Set);
	const FUtilityFitWeight* Rest = FFit::FindWeight(Result, FFixture::Rest);
	TestTrue(TEXT("A threshold just above a float requires the next qualifying authored float"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Rest && Rest->Proposed == NextWeight);

	Fixture.ExpectedWinner = {};
	Fixture.ExpectedOrder = {{FFixture::Idle, 0}, {FFixture::Rest, 0}};
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("An inverted rank prefix is structurally impossible"),
		Result.Status == EUtilityFitStatus::StructuralConflict && Result.Reason == EUtilityFitReason::RankOrder && Result.Weights.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitConflictTest, "NexusAI.Utility.Fit.Conflicts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitConflictTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	FFit::RemovePersonality(Profile);
	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	FNexusUtilityDecisionFixture& Fixture = Set.Fixtures[0];
	Fixture.ExpectedOrder.Reset();
	Fixture.MinimumRelativeMargin = 0;
	Fixture.ExpectedWinner.OptionId = FFixture::Inspect;
	FUtilityFitResult Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("A failed safety gate cannot be repaired with weights"), Result.Status == EUtilityFitStatus::StructuralConflict
		&& Result.Reason == EUtilityFitReason::GateOrMissingInput && Result.Scenarios[0].Rejection == EUtilityRejection::GateRejected);

	Fixture.ExpectedWinner.OptionId = FFixture::Rest;
	Fixture.Cooldowns.Add({FFixture::Rest, 10});
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("An active cooldown cannot be repaired with weights"),
		Result.Status == EUtilityFitStatus::StructuralConflict && Result.Reason == EUtilityFitReason::Cooldown);

	Fixture.Cooldowns.Reset();
	Fixture.ExpectedWinner.OptionId = FFixture::Heal;
	Fixture.Facts.Add({FFixture::Health, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::OwnBody, 0.0});
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("An actual zero unit coefficient cannot be repaired with weights"),
		Result.Status == EUtilityFitStatus::StructuralConflict && Result.Reason == EUtilityFitReason::ZeroCoefficient);

	Fixture.Facts.Reset();
	Fixture.Facts.Add({FFixture::Ready, ENexusUtilityFactType::Bool, ENexusUtilityFactSource::OwnBody, 1.0});
	Profile.Options[0].Weight = 0.0F;
	Profile.Options[0].bIsWeightLocked = true;
	Profile.Options[1].bIsWeightLocked = true;
	Profile.Options[2].bIsWeightLocked = true;
	Fixture.ExpectedWinner.OptionId = FFixture::Inspect;
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("Winner-only zero margin allows and reports an equal score with a lower stable key"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Result.Scenarios.Num() == 1
		&& Result.Scenarios[0].SmallestMargin == 0.0);
	Fixture.ExpectedOrder.Add({FFixture::Inspect, 0});
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("The same locked weights prove strict prefix infeasibility"),
		Result.Status == EUtilityFitStatus::Infeasible && Result.Weights.IsEmpty());

	Fixture.ExpectedOrder.Reset();
	Fixture.ExpectedWinner.OptionId = FFixture::Heal;
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("A locked zero is distinct from a zero unit coefficient"),
		Result.Status == EUtilityFitStatus::StructuralConflict && Result.Reason == EUtilityFitReason::LockedZero);

	Profile.Options[1].bIsWeightLocked = false;
	Profile.Options[2].bIsWeightLocked = false;
	Fixture.ExpectedWinner = {};
	Fixture.MinimumRelativeMargin = 0.1;
	Fixture.ExpectedOrder = {{FFixture::Inspect, 0}, {FFixture::Rest, 0}};
	FNexusUtilityDecisionFixture Opposite = Fixture;
	Opposite.Id = 2;
	Opposite.ExpectedOrder.Swap(0, 1);
	Set.Fixtures.Add(MoveTemp(Opposite));
	FNexusUtilityDecisionFixture& Independent = Set.Fixtures.AddDefaulted_GetRef();
	Independent.Id = 3;
	Independent.ExpectedOrder = {{FFixture::Idle, 0}};
	Independent.Facts.Add({FFixture::Health, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::OwnBody, 0.0});
	Independent.Cooldowns.Add({FFixture::Rest, 10});
	Result = FFit::Fit(Profile, Set);
	TestTrue(TEXT("Opposing margins report their two verified conflict members and remove the independent fixture"),
		Result.Status == EUtilityFitStatus::Infeasible && Result.Scenarios.Num() == 3 && Result.Weights.IsEmpty()
		&& !Result.bIsConflictReductionCapped && Result.Scenarios[0].bIsInConflictingSubset
		&& Result.Scenarios[0].Reason == EUtilityFitReason::ConflictingConstraints && Result.Scenarios[1].bIsInConflictingSubset
		&& !Result.Scenarios[2].bIsInConflictingSubset);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitStrictTinyMarginTest, "NexusAI.Utility.Fit.StrictTinyMargin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitStrictTinyMarginTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	FFit::RemovePersonality(Profile);
	Profile.Buckets[0].ActivationThreshold = 0.25;
	constexpr float PhysicalMinimum = -0x1.0p42F;
	Profile.Facts[0].Unit = ENexusUtilityFactUnit::Unitless;
	Profile.Facts[0].Minimum = PhysicalMinimum;
	Profile.Facts[0].DefaultValue = 0.0;
	FNexusUtilityOption& Heal = Profile.Options[0];
	Heal.Considerations.Reset();
	Heal.Weight = 0.5F;
	Heal.bIsWeightLocked = true;
	FNexusUtilityOption& Rest = Profile.Options[2];
	Rest.bIsWeightLocked = true;
	FNexusUtilityConsideration& Linear = Rest.Considerations.AddDefaulted_GetRef();
	Linear.FactId = FFixture::Health;
	Linear.Minimum = PhysicalMinimum;

	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	Set.Fixtures[0].ExpectedOrder.Add({FFixture::Rest, 0});
	Set.Fixtures[0].MinimumRelativeMargin = 0.0;
	FNexusUtilityDecisionFixture& Independent = Set.Fixtures.AddDefaulted_GetRef();
	Independent.Id = 2;
	Independent.ExpectedWinner.OptionId = FFixture::Inspect;
	Independent.Facts.Add({FFixture::Ready, ENexusUtilityFactType::Bool, ENexusUtilityFactSource::OwnBody, 1.0});

	const FUtilityFitResult Result = FFit::Fit(Profile, Set);
	const FUtilityFitWeight* Inspect = FFit::FindWeight(Result, FFixture::Inspect);
	constexpr double SearchCushion = 1.0e-12;
	TestTrue(TEXT("A real strict lead smaller than the optimization cushion permits an independent weight change"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Inspect && Inspect->Proposed > Inspect->Before
		&& Result.Scenarios.Num() == 2 && Result.Scenarios[0].SmallestMargin
		&& *Result.Scenarios[0].SmallestMargin > 0.0 && *Result.Scenarios[0].SmallestMargin < SearchCushion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitPersonalityBoundTest, "NexusAI.Utility.Fit.PersonalityThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitPersonalityBoundTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	FNexusUtilityOption& Heal = Profile.Options[0];
	Heal.Considerations.Reset();
	Heal.MinPersonalityMultiplier = 0.1F;
	Heal.MaxPersonalityMultiplier = 0.1F;
	Heal.Weight = 0.1F;
	Heal.bIsWeightLocked = true;
	const float Rounded = Heal.Weight * Heal.MinPersonalityMultiplier;
	Profile.Buckets[0].ActivationThreshold = static_cast<double>(Rounded);

	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	Set.Fixtures[0].ExpectedOrder.Reset();
	Set.Fixtures[0].MinimumRelativeMargin = 0.0;
	const FUtilityFitResult Result = FFit::Fit(Profile, Set);
	const FUtilityFitWeight* Rest = FFit::FindWeight(Result, FFixture::Rest);
	TestTrue(TEXT("Rounded runtime personality at a locked inclusive threshold leaves a weight-fitting solution"),
		Result.Status == EUtilityFitStatus::VerifiedProposal && Rest && Rest->Proposed < Rounded
		&& Result.Weights[0].Proposed == Heal.Weight);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitSeededTest, "NexusAI.Utility.Fit.Seeded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitSeededTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	Profile.Options[0].Weight = 0.0F;
	Profile.Options[1].Weight = 0.0F;
	Profile.Selection = ENexusUtilitySelectionMode::WeightedTopN;
	Profile.TopWindow = 1.0F;
	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	Set.Fixtures[0].Seed = 7;
	Set.Fixtures[0].MinimumRelativeMargin = 0.5;
	const FUtilityFitResult Proposal = FFit::Fit(Profile, Set);
	TestTrue(TEXT("Seeded selection replays and validates the rounded candidate"),
		Proposal.Status == EUtilityFitStatus::VerifiedProposal && Proposal.Scenarios.Num() == 1
		&& Proposal.Scenarios[0].Outcome == EUtilityFixtureOutcome::Passed);
	return true;
}

class FUtilityFitModifyListener
{
public:
	FUtilityFitModifyListener(UNexusUtilityProfile& InProfile, UNexusUtilityFixtureSet& InSet)
		: Profile(InProfile), Set(InSet), Handle(FCoreUObjectDelegates::OnObjectModified.AddRaw(this, &FUtilityFitModifyListener::Edit))
	{
	}

	~FUtilityFitModifyListener()
	{
		FCoreUObjectDelegates::OnObjectModified.Remove(Handle);
	}

private:
	void Edit(UObject* Object)
	{
		if (Object == &Profile)
		{
			++Profile.Options[2].Id;
			++Set.Fixtures[0].Seed;
			Profile.GetOutermost()->SetDirtyFlag(true);
		}
	}

	UNexusUtilityProfile& Profile;
	UNexusUtilityFixtureSet& Set;
	FDelegateHandle Handle;
};

class FUtilityFitProposalClearer
{
public:
	FUtilityFitProposalClearer(UNexusUtilityProfile& InProfile, FUtilityFitResult& InProposal)
		: Profile(InProfile), Proposal(InProposal), Handle(FCoreUObjectDelegates::OnObjectModified.AddRaw(this, &FUtilityFitProposalClearer::Clear))
	{
	}

	~FUtilityFitProposalClearer()
	{
		FCoreUObjectDelegates::OnObjectModified.Remove(Handle);
	}

private:
	void Clear(UObject* Object)
	{
		if (Object == &Profile)
		{
			Proposal = {};
		}
	}

	UNexusUtilityProfile& Profile;
	FUtilityFitResult& Proposal;
	FDelegateHandle Handle;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitReentrantApplyTest, "NexusAI.Utility.Fit.ReentrantApply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitReentrantApplyTest::RunTest(const FString&)
{
	using FFit = FUtilityFitTestData;
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/NexusUtilityFitReentrant_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>(Package, TEXT("Profile"), RF_Public | RF_Transactional);
	FUtilityFixtureVerification::AuthorProfile(Profile);
	Profile.Options[2].Weight = 1.0F;
	if (!TestFalse(TEXT("Initial authored state publishes"), static_cast<bool>(Profile.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Original = Profile.AcquireRevision();
	const UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	FUtilityFitResult Proposal = FFit::Fit(Profile, Set);
	if (!TestTrue(TEXT("Reentrant fixture has one owning proposal"), Proposal.Status == EUtilityFitStatus::VerifiedProposal))
	{
		return false;
	}
	const FUtilityFitProposalClearer Listener(Profile, Proposal);
	const EUtilityFitApplyStatus Status = FFit::Apply(Profile, Set, Proposal);
	const FUtilityRuntimeProfileLease Applied = Profile.AcquireRevision();
	TestTrue(TEXT("Apply keeps verified evidence alive when the Modify callback clears its owner"),
		Status == EUtilityFitApplyStatus::Applied && Proposal.Status == EUtilityFitStatus::Invalid && Proposal.Weights.IsEmpty()
		&& Profile.Options[2].Weight != 1.0F && Applied && Applied.get() != Original.get());
	Package->SetDirtyFlag(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFitApplyTest, "NexusAI.Utility.Fit.ApplyUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFitApplyTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	using FFit = FUtilityFitTestData;
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Game/NexusUtilityFitTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>(Package, TEXT("Profile"), RF_Public | RF_Transactional);
	FFixture::AuthorProfile(Profile);
	Profile.Options[2].Weight = 1.0F;
	if (!TestFalse(TEXT("Initial authored state publishes"), static_cast<bool>(Profile.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Previous = Profile.AcquireRevision();
	const uint64 Original = Previous->GetCooked().GetRevision();
	UNexusUtilityFixtureSet& Set = FFit::MakeSet(Profile);
	const FUtilityFitResult Proposal = FFit::Fit(Profile, Set);
	if (!TestTrue(TEXT("Transaction fixture has a verified proposal"), Proposal.Status == EUtilityFitStatus::VerifiedProposal))
	{
		return false;
	}

	++Set.Fixtures[0].Seed;
	TestTrue(TEXT("Edited fixture blocks stale Apply"), FFit::Apply(Profile, Set, Proposal) == EUtilityFitApplyStatus::Stale);
	--Set.Fixtures[0].Seed;
	Profile.Options[2].Weight = 0.8F;
	TestTrue(TEXT("Edited authoring blocks stale Apply"), FFit::Apply(Profile, Set, Proposal) == EUtilityFitApplyStatus::Stale);
	Profile.Options[2].Weight = 1.0F;
	FUtilityFitResult Tampered = Proposal;
	Tampered.Weights[2].Proposed = 1.0F;
	TestTrue(TEXT("Tampered candidate is rejected"), FFit::Apply(Profile, Set, Tampered) == EUtilityFitApplyStatus::InvalidProposal);
	TestTrue(TEXT("Rejected applications preserve active revision and authoring"),
		Profile.AcquireRevision().get() == Previous.get() && Profile.Options[2].Weight == 1.0F && !Package->IsDirty());

	{
		FUtilityFitModifyListener Listener(Profile, Set);
		TestTrue(TEXT("An editor modification listener cannot invalidate assignment and still publish"),
			FFit::Apply(Profile, Set, Proposal) == EUtilityFitApplyStatus::Stale);
	}
	TestTrue(TEXT("Rejected Apply preserves listener edits and dirty state without publishing"),
		Profile.Options[2].Id == FFixture::Rest + 1 && Set.Fixtures[0].Seed == 1 && Package->IsDirty()
		&& Profile.Options[2].Weight == 1.0F && Profile.AcquireRevision().get() == Previous.get());
	Profile.Options[2].Id = FFixture::Rest;
	Set.Fixtures[0].Seed = 0;
	Package->SetDirtyFlag(false);
	if (!TestTrue(TEXT("Apply opens a real editor transaction"), FFit::Apply(Profile, Set, Proposal) == EUtilityFitApplyStatus::Applied))
	{
		return false;
	}
	const uint64 Applied = Profile.AcquireRevision()->GetCooked().GetRevision();
	const float AppliedWeight = Profile.Options[2].Weight;
	TestTrue(TEXT("Apply jointly updates authored and cooked values"),
		Applied != Original && AppliedWeight != 1.0F && Package->IsDirty());
	TestTrue(TEXT("Apply consumes the original revision"), FFit::Apply(Profile, Set, Proposal) == EUtilityFitApplyStatus::Stale);
	if (!TestTrue(TEXT("Undo transaction"), GEditor && GEditor->UndoTransaction()))
	{
		return false;
	}
	TestTrue(TEXT("Undo restores authored weight and prior cooked bytes"),
		Profile.Options[2].Weight == 1.0F && Profile.AcquireRevision()
		&& Profile.AcquireRevision()->GetCooked().GetRevision() == Original);
	if (!TestTrue(TEXT("Redo transaction"), GEditor->RedoTransaction()))
	{
		return false;
	}
	TestTrue(TEXT("Redo restores candidate weight and cooked bytes"),
		Profile.Options[2].Weight == AppliedWeight && Profile.AcquireRevision()
		&& Profile.AcquireRevision()->GetCooked().GetRevision() == Applied);
	Package->SetDirtyFlag(false);
	return true;
}
}
#endif
