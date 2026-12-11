#include "UtilityFixtureVerification.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Utility/UtilityFixtureRunner.h"

namespace Nexus::Utility::Tests
{
class FUtilityFixtureTestLookup
{
public:
	[[nodiscard]] static const FUtilityFixtureRow& Find(const FUtilityFixtureResult& Result, int32 Option);
};

const FUtilityFixtureRow& FUtilityFixtureTestLookup::Find(const FUtilityFixtureResult& Result, int32 Option)
{
	for (const FUtilityFixtureRow& Row : Result.Rows)
	{
		if (Row.Input.Key.OptionId == static_cast<FUtilityOptionId>(Option))
		{
			return Row;
		}
	}
	static const FUtilityFixtureRow Missing;
	return Missing;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFixturesTest, "NexusAI.Utility.Fixtures.Ranking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFixturesTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Asset);
	FUtilityRuntimeProfileLease Profile;
	if (!TestFalse(TEXT("Profile cooks for fixtures"), static_cast<bool>(Asset.CookAuthoring(Profile))))
	{
		return false;
	}
	FUtilityFixtureRunner Runner;
	FNexusUtilityDecisionFixture Scenario = FFixture::Passing(1);
	FUtilityFixtureResult Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Omitted Health uses the authored default"), Result.Outcome == EUtilityFixtureOutcome::Passed);
	const FUtilityFixtureRow& GateRow = FUtilityFixtureTestLookup::Find(Result, FFixture::Inspect);
	TestEqual(TEXT("Missing safety fact appears as a gate rejection"),
		FString(FUtilityFixtureRunner::Describe(GateRow)), FString(TEXT("gate-rejected")));

	Scenario.MinimumRelativeMargin = 0.75;
	Scenario.ExpectedOrder.Add({FFixture::Idle, 0});
	Scenario.Cooldowns.Add({FFixture::Rest, 5});
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Across ranks a larger low-rank score does not violate a numerical margin"),
		Result.Outcome == EUtilityFixtureOutcome::Passed && !Result.SmallestMargin);
	TestEqual(TEXT("Cooldown reason is visible"),
		FString(FUtilityFixtureRunner::Describe(FUtilityFixtureTestLookup::Find(Result, FFixture::Rest))), FString(TEXT("cooldown")));

	Scenario = FFixture::Passing(2);
	Scenario.ExpectedOrder.Reset();
	Scenario.MinimumRelativeMargin = 0.0;
	Scenario.ExpectedWinner.OptionId = FFixture::Inspect;
	Scenario.Facts.Add({FFixture::Health, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::OwnBody, 0.0});
	Scenario.Facts.Add({FFixture::Ready, ENexusUtilityFactType::Bool, ENexusUtilityFactSource::OwnBody, 1.0});
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Winner-only zero margin allows stable equal-score choice"), Result.Outcome == EUtilityFixtureOutcome::Passed);
	const FUtilityFixtureRow& Threshold = FUtilityFixtureTestLookup::Find(Result, FFixture::Inspect);
	TestTrue(TEXT("Exact inclusive activation threshold is qualified"),
		Threshold.Evaluation.Disposition == EUtilityCandidateDisposition::Qualified
		&& Threshold.Evaluation.Scores && Threshold.Evaluation.Scores->Adjusted == 0.5);
	TestEqual(TEXT("Zero coefficient is explained"),
		FString(FUtilityFixtureRunner::Describe(FUtilityFixtureTestLookup::Find(Result, FFixture::Heal))), FString(TEXT("zero-score")));

	Scenario.ExpectedOrder.Add({FFixture::Inspect, 0});
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Strict prefix rejects a tie with an unlisted same-rank row"),
		Result.Outcome == EUtilityFixtureOutcome::Tie && Result.Following.OptionId == FFixture::Rest);

	Scenario = FFixture::Passing(3);
	Scenario.Facts.Add({FFixture::Personality, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::Personality, 0.0});
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Typed personality changes the same-play score below threshold"),
		Result.Outcome == EUtilityFixtureOutcome::ExpectationUnavailable);
	TestEqual(TEXT("Personality-modified threshold rejection is explained"),
		FString(FUtilityFixtureRunner::Describe(FUtilityFixtureTestLookup::Find(Result, FFixture::Heal))),
		FString(TEXT("below-threshold")));

	Scenario = FFixture::Passing(4);
	Scenario.MinimumRelativeMargin = 1.0;
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Insufficient relative same-rank margin is distinguished"), Result.Outcome == EUtilityFixtureOutcome::Margin);

	Asset.Facts[0].bHasDefault = false;
	if (Asset.CookAuthoring(Profile))
	{
		return false;
	}
	Result = Runner.Run(*Profile, FFixture::Passing(5));
	TestTrue(TEXT("Missing without a default is not silently treated as a value"),
		Result.Outcome == EUtilityFixtureOutcome::ExpectationUnavailable);
	TestEqual(TEXT("Missing fact reason is visible"),
		FString(FUtilityFixtureRunner::Describe(FUtilityFixtureTestLookup::Find(Result, FFixture::Heal))), FString(TEXT("missing-fact")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFixtureIncumbentTest, "NexusAI.Utility.Fixtures.IncumbentGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFixtureIncumbentTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Asset);
	Asset.Facts[1].Source = ENexusUtilityFactSource::SanitizedTarget;
	Asset.Options[1].Target = ENexusUtilityTargetBinding::SanitizedTarget;
	Asset.Options[1].MinimumTicks = 10;
	Asset.Options[1].Inertia = 0.25F;
	FUtilityRuntimeProfileLease Profile;
	if (!TestFalse(TEXT("Profile with a targeted incumbent cooks"), static_cast<bool>(Asset.CookAuthoring(Profile))))
	{
		return false;
	}
	FNexusUtilityDecisionFixture Scenario;
	Scenario.Id = 1;
	Scenario.Tick = 5;
	Scenario.EnteredTick = 1;
	Scenario.Current = {FFixture::Inspect, 42};
	Scenario.CurrentTargetGeneration = 1;
	Scenario.bHasTargetFrame = true;
	Scenario.ExpectedWinner.OptionId = FFixture::Heal;
	FNexusUtilityFixtureTarget& Replacement = Scenario.Targets.AddDefaulted_GetRef();
	Replacement.SubjectId = 42;
	Replacement.Generation = 2;
	Replacement.ValidThroughTick = 100;
	Replacement.Facts.Add({FFixture::Ready, ENexusUtilityFactType::Bool, ENexusUtilityFactSource::SanitizedTarget, 1.0});
	FUtilityFixtureRunner Runner;
	FUtilityFixtureResult Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Replacement target cannot inherit the original target's minimum duration"),
		Result.Outcome == EUtilityFixtureOutcome::Passed && Result.Decision.Evaluation.Selection
		&& Result.Decision.Evaluation.Selection->Key.OptionId == FFixture::Heal);
	const FUtilityFixtureRow& Uncommitted = FUtilityFixtureTestLookup::Find(Result, FFixture::Inspect);
	TestTrue(TEXT("Replacement target cannot inherit the original target's inertia"),
		Uncommitted.Evaluation.Scores && Uncommitted.Evaluation.Scores->Adjusted == 0.5);

	Scenario.CurrentTargetGeneration = 2;
	Scenario.ExpectedWinner = {FFixture::Inspect, 42};
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Matching generation retains commitment through the actual evaluator"),
		Result.Outcome == EUtilityFixtureOutcome::Passed && Result.Decision.Evaluation.Selection
		&& Result.Decision.Evaluation.Selection->Reason == EUtilitySelectionReason::MinimumDuration);
	const FUtilityFixtureRow& Committed = FUtilityFixtureTestLookup::Find(Result, FFixture::Inspect);
	TestTrue(TEXT("Matching generation applies inertia"), Committed.Evaluation.Scores && Committed.Evaluation.Scores->Adjusted == 0.625);

	Scenario.CurrentTargetGeneration = 0;
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Targeted incumbent requires an original generation"), Result.Outcome == EUtilityFixtureOutcome::InvalidFixture);
	Scenario.CurrentTargetGeneration = 1;
	Scenario.ExpectedWinner = {FFixture::Heal, 0};
	Scenario.Targets.Reset();
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Absent incumbent target is valid fixture input but carries no commitment"),
		Result.Outcome == EUtilityFixtureOutcome::Passed);
	Scenario.Current = {FFixture::Heal, 0};
	Result = Runner.Run(*Profile, Scenario);
	TestTrue(TEXT("Target-free incumbents cannot declare a generation"), Result.Outcome == EUtilityFixtureOutcome::InvalidFixture);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityFixtureSetTest, "NexusAI.Utility.Fixtures.Set",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityFixtureSetTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Asset);
	UNexusUtilityFixtureSet& Set = *NewObject<UNexusUtilityFixtureSet>();
	Set.SetId = 701;
	Set.Profile = &Asset;
	Set.Fixtures.Add(FFixture::Passing(20));
	Set.Fixtures.Add(FFixture::Passing(10));
	FUtilityFixtureRunner Runner;
	FUtilityFixtureReport Report = Runner.RunSet(Set);
	if (!TestTrue(TEXT("Valid set passes and evaluates both fixtures"),
		Report.Outcome == EUtilityFixtureOutcome::Passed && Report.Fixtures.Num() == 2))
	{
		return false;
	}
	TestEqual(TEXT("Fixture results use canonical numeric ID order"), Report.Fixtures[0].FixtureId, 10);
	TestEqual(TEXT("Cooked profile ID is carried in the results"), Report.ProfileId, 700U);

	Set.Fixtures[0].Facts.Add({FFixture::Health, ENexusUtilityFactType::Int32, ENexusUtilityFactSource::OwnBody, 1.0});
	Report = Runner.RunSet(Set);
	TestTrue(TEXT("Malformed typed fact differs from a decision mismatch"),
		Report.Outcome == EUtilityFixtureOutcome::InvalidFact && FUtilityFixtureRunner::IsInvalid(Report.Outcome));
	Set.Fixtures[0].Id = Set.Fixtures[1].Id;
	Report = Runner.RunSet(Set);
	TestTrue(TEXT("Duplicate stable fixture IDs are invalid before ranking"), Report.Outcome == EUtilityFixtureOutcome::InvalidSet);
	Asset.Options[0].Weight = -1.0F;
	Report = Runner.RunSet(Set);
	TestTrue(TEXT("Bad authoring remains invalid even when the profile once compiled"), Report.Outcome == EUtilityFixtureOutcome::InvalidProfile);
	return true;
}
}
#endif
