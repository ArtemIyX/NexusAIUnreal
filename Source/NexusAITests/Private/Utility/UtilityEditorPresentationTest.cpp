#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityFixtureVerification.h"
#include "Utility/UtilityEditorFallback.h"
#include "Utility/UtilityEditorPresentation.h"
#include "Utility/Profile/UtilityProfileLimits.h"
#include "Utility/UtilityEditorSession.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorPresentationTest, "NexusAI.Utility.Editor.PreviewPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorPresentationTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Asset);
	Asset.Buckets[0].Name = TEXT("Active");
	Asset.Options[0].Name = TEXT("Heal");
	Asset.Options[1].Name = TEXT("Inspect");
	FUtilityEditorSession Session;
	FNexusUtilityDecisionFixture Input = FFixture::Passing(1);
	const FUtilityEditorPreview Preview = Session.Preview(Asset, Input, true);
	if (!TestTrue(TEXT("Fixture evaluates with a selected option"),
		Preview.Profile && Preview.Fixture.Outcome == EUtilityFixtureOutcome::Passed
		&& Preview.Fixture.Decision.Evaluation.Selection.has_value()))
	{
		return false;
	}

	const FUtilityEditorPreviewView View = FUtilityEditorPresentation::BuildPreview(Asset, Preview);
	TestEqual(TEXT("Winner uses the authored option name"), View.Winner.ToString(), FString(TEXT("Heal")));
	FUtilityEditorPreview Mismatch = Preview;
	Mismatch.Fixture.Outcome = EUtilityFixtureOutcome::WinnerMismatch;
	const FUtilityEditorPreviewView MismatchView = FUtilityEditorPresentation::BuildPreview(Asset, Mismatch);
	TestTrue(TEXT("A failed expectation remains distinct from the evaluator's selected option"),
		MismatchView.Outcome == EUtilityFixtureOutcome::WinnerMismatch && MismatchView.Winner.EqualTo(View.Winner));
	TestTrue(TEXT("Winner has the evaluator's score"), View.WinnerScore.IsSet()
		&& View.WinnerScore.GetValue() == Preview.Fixture.Decision.Evaluation.Selection->AdjustedScore);
	if (!TestTrue(TEXT("Every runtime row is projected"), View.Rows.Num() == Preview.Fixture.Rows.Num()
		&& !View.Rows.IsEmpty()))
	{
		return false;
	}

	const FUtilityEditorPreviewRow& First = View.Rows[0];
	TestTrue(TEXT("The first ranked row identifies the selected option and its bucket"), First.bSelected && First.bQualified
		&& First.OptionId == FFixture::Heal && First.Bucket.ToString() == TEXT("Active"));
	const FUtilityEditorPreviewRow* Inspect = View.Rows.FindByPredicate([](const FUtilityEditorPreviewRow& Row)
	{
		return Row.OptionId == FFixture::Inspect;
	});
	TestTrue(TEXT("A rejected option remains visible with an explanation"), Inspect && !Inspect->bQualified
		&& !Inspect->bSelected && !Inspect->Reason.IsEmpty());

	Input.Facts.Add({9999, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::OwnBody, 0.5});
	const FUtilityEditorPreview Invalid = Session.Preview(Asset, Input);
	const FUtilityEditorPreviewView InvalidView = FUtilityEditorPresentation::BuildPreview(Asset, Invalid);
	TestTrue(TEXT("Invalid preview inputs produce no winner or rows"), InvalidView.Winner.IsEmpty()
		&& InvalidView.Rows.IsEmpty() && !InvalidView.Status.IsEmpty());
	TestTrue(TEXT("A fixture input error does not jump to profile authoring"),
		InvalidView.Diagnostic.ItemKind == EUtilityEditorItemKind::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorValidationTargetTest, "NexusAI.Utility.Editor.ValidationTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorValidationTargetTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Asset);
	FUtilityRuntimeProfileLease Validated;
	const int32 OriginalFactId = Asset.Options[0].Considerations[0].FactId;
	Asset.Options[0].Considerations[0].FactId = 9999;
	const FUtilityProfileError ConsiderationError = Asset.CookAuthoring(Validated);
	const FUtilityEditorDiagnostic Consideration = FUtilityEditorPresentation::DescribeValidation(Asset, ConsiderationError);
	TestTrue(TEXT("A broken consideration navigates to its owning option"), !Consideration.Message.IsEmpty()
		&& Consideration.ItemKind == EUtilityEditorItemKind::Option && Consideration.ItemIndex == 0
		&& Consideration.Property == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Considerations)
		&& Consideration.MatchesField(TEXT("FactId"), TEXT("Considerations"), 0));
	TestFalse(TEXT("The sibling consideration's fact picker stays unmarked"),
		Consideration.MatchesField(TEXT("FactId"), TEXT("Considerations"), 1));
	TestFalse(TEXT("An identically named condition property stays unmarked"),
		Consideration.MatchesField(TEXT("FactId"), TEXT("GateClauses"), 0));

	Asset.Options[0].Considerations[0].FactId = OriginalFactId;
	Asset.Facts.Add(FNexusUtilityFact(Asset.Facts[0]));
	const FUtilityProfileError DuplicateError = Asset.CookAuthoring(Validated);
	const FUtilityEditorDiagnostic Duplicate = FUtilityEditorPresentation::DescribeValidation(Asset, DuplicateError);
	TestTrue(TEXT("Duplicate fact IDs point to the group without guessing the row"),
		Duplicate.ItemKind == EUtilityEditorItemKind::Fact && Duplicate.ItemIndex == INDEX_NONE
		&& Duplicate.Property == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts));

	Asset.Facts.Pop();
	const int32 OriginalBucketId = Asset.Options[0].BucketId;
	Asset.Options[0].BucketId = 9999;
	const FUtilityEditorDiagnostic Bucket = FUtilityEditorPresentation::DescribeValidation(Asset, Asset.CookAuthoring(Validated));
	TestTrue(TEXT("A missing bucket highlights only the owning option's bucket field"),
		Bucket.MatchesItem(EUtilityEditorItemKind::Option, 0) && !Bucket.MatchesItem(EUtilityEditorItemKind::Option, 1)
		&& !Bucket.MatchesItem(EUtilityEditorItemKind::Bucket, 0) && Bucket.RuleIndex == INDEX_NONE
		&& Bucket.Property == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, BucketId)
		&& Bucket.GetFieldLabel().ToString() == TEXT("Bucket"));
	Asset.Options[0].BucketId = OriginalBucketId;

	Asset.Options[0].Weight = 2.0F;
	const FUtilityProfileError WeightError = Asset.CookAuthoring(Validated);
	const FUtilityEditorDiagnostic Weight = FUtilityEditorPresentation::DescribeValidation(Asset, WeightError);
	TestTrue(TEXT("An out-of-range weight navigates directly to the weight field"),
		Weight.ItemKind == EUtilityEditorItemKind::Option && Weight.ItemIndex == 0
		&& Weight.Property == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Weight));

	Asset.Options[0].Weight = 1.0F;
	Asset.FallbackOptionId = 0;
	const FUtilityProfileError FallbackError = Asset.CookAuthoring(Validated);
	const FUtilityEditorDiagnostic Fallback = FUtilityEditorPresentation::DescribeValidation(Asset, FallbackError);
	TestTrue(TEXT("Missing fallback navigates to the profile field"), Fallback.ItemKind == EUtilityEditorItemKind::Profile
		&& Fallback.Property == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, FallbackOptionId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorCreateFallbackTest, "NexusAI.Utility.Editor.CreateFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorCreateFallbackTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>(GetTransientPackage(), NAME_None, RF_Transactional);
	FUtilityFixtureVerification::AuthorProfile(Asset);
	Asset.FallbackOptionId = 0;

	const int32 OriginalBucketCount = Asset.Buckets.Num();
	const int32 OriginalOptionCount = Asset.Options.Num();
	const int32 ExistingHighRank = Asset.Buckets[0].Rank;
	const int32 ExistingLowRank = Asset.Buckets[1].Rank;
	Asset.Options[0].HfsmStateId = Asset.Options.Last().Id + 1;
	const int32 OccupiedState = Asset.Options[0].HfsmStateId;

	if (!TestTrue(TEXT("Create and assign succeeds"), FUtilityEditorFallback::CreateAndAssign(Asset).IsEmpty()))
	{
		return false;
	}
	TestEqual(TEXT("One bucket created"), Asset.Buckets.Num(), OriginalBucketCount + 1);
	TestEqual(TEXT("One option created"), Asset.Options.Num(), OriginalOptionCount + 1);
	TestEqual(TEXT("Prior rank above the gap stays the same"), Asset.Buckets[0].Rank, ExistingHighRank);
	TestEqual(TEXT("Rank zero moves up to make room"), Asset.Buckets[1].Rank, ExistingLowRank + 1);
	const FNexusUtilityBucket& Bucket = Asset.Buckets.Last();
	const FNexusUtilityOption& Option = Asset.Options.Last();
	TestTrue(TEXT("New fallback is the sole option in the lowest bucket with zero threshold"),
		Bucket.Rank == 0 && Bucket.ActivationThreshold == 0.0 && Asset.FallbackOptionId == Option.Id
		&& Option.BucketId == Bucket.Id && Option.EnterGate == ENexusUtilityGateMode::Always
		&& Option.HfsmStateId != OccupiedState);

	FUtilityRuntimeProfileLease Cooked;
	TestFalse(TEXT("Generated fallback passes the normal profile cook"), static_cast<bool>(Asset.CookAuthoring(Cooked)));
	TestFalse(TEXT("An existing ready fallback keeps its assignment"), FUtilityEditorFallback::CreateAndAssign(Asset).IsEmpty());
	TestEqual(TEXT("Repeat creates no extra option"), Asset.Options.Num(), OriginalOptionCount + 1);

	Asset.FallbackOptionId = 0;
	Asset.Options.SetNum(FUtilityProfileLimits::MaxOptions);
	TestFalse(TEXT("At capacity the action gives feedback"), FUtilityEditorFallback::CreateAndAssign(Asset).IsEmpty());
	TestEqual(TEXT("Failure creates no bucket"), Asset.Buckets.Num(), OriginalBucketCount + 1);
	TestEqual(TEXT("Failure preserves the assignment"), Asset.FallbackOptionId, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorAuthoringRefreshTest, "NexusAI.Utility.Editor.AuthoringRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorAuthoringRefreshTest::RunTest(const FString&)
{
	FProperty* Facts = FindFProperty<FProperty>(UNexusUtilityProfile::StaticClass(), GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts));
	FProperty* Buckets = FindFProperty<FProperty>(UNexusUtilityProfile::StaticClass(), GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets));
	FProperty* Options = FindFProperty<FProperty>(UNexusUtilityProfile::StaticClass(), GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options));
	FProperty* Weight = FindFProperty<FProperty>(FNexusUtilityOption::StaticStruct(), GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Weight));
	FProperty* Considerations = FindFProperty<FProperty>(FNexusUtilityOption::StaticStruct(),
		GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Considerations));
	FProperty* Minimum = FindFProperty<FProperty>(FNexusUtilityFact::StaticStruct(), GET_MEMBER_NAME_CHECKED(FNexusUtilityFact, Minimum));
	FProperty* Rank = FindFProperty<FProperty>(FNexusUtilityBucket::StaticStruct(), GET_MEMBER_NAME_CHECKED(FNexusUtilityBucket, Rank));
	if (!TestTrue(TEXT("Authoring properties are reflected"), Facts && Buckets && Options && Weight && Considerations && Minimum && Rank))
	{
		return false;
	}

	const auto Classify = [](FProperty* Property, FProperty* Member, EPropertyChangeType::Type ChangeType)
	{
		FPropertyChangedEvent Event(Property, ChangeType);
		Event.MemberProperty = Member;
		return FUtilityEditorPresentation::ClassifyAuthoringChange(Event);
	};
	TestFalse(TEXT("An interactive edit does not queue committed work"),
		Classify(Weight, Options, EPropertyChangeType::Interactive).IsSet());

	const auto Scalar = Classify(Weight, Options, EPropertyChangeType::ValueSet);
	TestTrue(TEXT("A committed weight edit queues validation without list, input or form refresh"),
		Scalar.IsSet() && Scalar->ChangedKind == EUtilityEditorItemKind::Profile
		&& !Scalar->bRefreshFactInputControls && !Scalar->bRebuildForm);

	const auto Range = Classify(Minimum, Facts, EPropertyChangeType::ValueSet);
	TestTrue(TEXT("A fact range edit updates input controls without rebuilding lists or the form"),
		Range.IsSet() && Range->ChangedKind == EUtilityEditorItemKind::Profile
		&& Range->bRefreshFactInputControls && !Range->bRebuildForm);

	const auto Priority = Classify(Rank, Buckets, EPropertyChangeType::ValueSet);
	TestTrue(TEXT("A rank edit refreshes bucket rows only"),
		Priority.IsSet() && Priority->ChangedKind == EUtilityEditorItemKind::Bucket
		&& !Priority->bRefreshFactInputControls && !Priority->bRebuildForm);

	const auto Nested = Classify(Considerations, Options, EPropertyChangeType::ArrayAdd);
	TestTrue(TEXT("Adding a consideration rebuilds the form without refreshing option rows"),
		Nested.IsSet() && Nested->ChangedKind == EUtilityEditorItemKind::Profile
		&& !Nested->bRefreshFactInputControls && Nested->bRebuildForm);

	const auto Removed = Classify(Options, Options, EPropertyChangeType::ArrayRemove);
	TestTrue(TEXT("Removing an option rebuilds its category and the form"),
		Removed.IsSet() && Removed->ChangedKind == EUtilityEditorItemKind::Option
		&& !Removed->bRefreshFactInputControls && Removed->bRebuildForm);
	return true;
}
}
#endif
