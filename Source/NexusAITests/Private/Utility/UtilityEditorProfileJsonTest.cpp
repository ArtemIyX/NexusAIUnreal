#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityFixtureVerification.h"
#include "Utility/UtilityEditorProfileJson.h"
#include "Curves/CurveFloat.h"
#include "UObject/UObjectGlobals.h"

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorProfileJsonTest, "NexusAI.Utility.Editor.ProfileJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorProfileJsonTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Source = *NewObject<UNexusUtilityProfile>();
	FUtilityFixtureVerification::AuthorProfile(Source);
	Source.Options[0].Name = TEXT("Take Cover");
	FNexusUtilityConsideration& Input = Source.Options[0].Considerations[0];
	Input.CurveShape = ENexusUtilityCurveShape::Custom;
	Input.Curve.ExternalCurve = NewObject<UCurveFloat>(&Source);
	Input.Curve.ExternalCurve->FloatCurve.AddKey(0.0F, 0.1F);
	Input.Curve.ExternalCurve->FloatCurve.AddKey(1.0F, 0.9F);

	FString Json;
	const FText WriteError = FUtilityEditorProfileJson::Encode(Source, Json);
	if (!TestTrue(TEXT("Export succeeds"), WriteError.IsEmpty()))
	{
		AddError(WriteError.ToString());
		return false;
	}
	const FUtilityEditorProfileJson Review = FUtilityEditorProfileJson::Decode(Json);
	const UNexusUtilityProfile* Candidate = Review.GetCandidate();
	if (!TestNotNull(TEXT("Current JSON produces a validated candidate"), Candidate))
	{
		AddError(Review.GetErrorPath() + TEXT(" ") + Review.GetError().ToString());
		return false;
	}
	TestEqual(TEXT("Current schema"), Review.GetSourceVersion(), FUtilityEditorProfileJson::CurrentVersion);
	TestEqual(TEXT("Fallback is preserved"), Candidate->FallbackOptionId, Source.FallbackOptionId);
	TestEqual(TEXT("Facts round-trip"), Candidate->Facts.Num(), Source.Facts.Num());
	TestEqual(TEXT("Authored name round-trips"), Candidate->Options[0].Name, Source.Options[0].Name);
	const FRuntimeFloatCurve& ImportedCurve = Candidate->Options[0].Considerations[0].Curve;
	TestNull(TEXT("External curve is embedded in the JSON"), ImportedCurve.ExternalCurve.Get());
	TestEqual(TEXT("Embedded curve matches the authored response"), ImportedCurve.GetRichCurveConst()->Eval(0.5F),
		Input.Curve.GetRichCurveConst()->Eval(0.5F));

	const FString LegacyJson = Json.Replace(TEXT("\"schemaVersion\": 2"), TEXT("\"schemaVersion\": 1"))
		.Replace(TEXT("\"fallbackOptionId\""), TEXT("\"fallbackId\""));
	const FUtilityEditorProfileJson Legacy = FUtilityEditorProfileJson::Decode(LegacyJson);
	TestEqual(TEXT("Older schema is recognized as an upgrade"), Legacy.GetSourceVersion(), 1);
	TestTrue(TEXT("The supported older schema still validates"), Legacy.GetCandidate()
		&& Legacy.GetCandidate()->FallbackOptionId == Source.FallbackOptionId);

	const FString FutureJson = Json.Replace(TEXT("\"schemaVersion\": 2"), TEXT("\"schemaVersion\": 3"));
	const FUtilityEditorProfileJson Future = FUtilityEditorProfileJson::Decode(FutureJson);
	TestNull(TEXT("Newer schemas cannot be applied"), Future.GetCandidate());
	TestEqual(TEXT("Unsupported schema location"), Future.GetErrorPath(), FString(TEXT("$.schemaVersion")));

	Source.Options[0].BucketId = 99999;
	FString InvalidJson;
	TestTrue(TEXT("An authored draft can still be exported"), FUtilityEditorProfileJson::Encode(Source, InvalidJson).IsEmpty());
	const FUtilityEditorProfileJson Invalid = FUtilityEditorProfileJson::Decode(InvalidJson);
	TestNull(TEXT("Broken bucket references cannot be applied"), Invalid.GetCandidate());
	TestEqual(TEXT("Reports the broken option field"), Invalid.GetErrorPath(), FString(TEXT("$.options[0].bucketId")));

	const FString WrongTypeJson = Json.Replace(TEXT("\"profileId\": 700"), TEXT("\"profileId\": 700.5"));
	const FUtilityEditorProfileJson WrongType = FUtilityEditorProfileJson::Decode(WrongTypeJson);
	TestNull(TEXT("Fractional IDs are rejected before conversion"), WrongType.GetCandidate());
	TestEqual(TEXT("Invalid field type points to the exact field"), WrongType.GetErrorPath(), FString(TEXT("$.profileId")));

	const FUtilityEditorProfileJson Malformed = FUtilityEditorProfileJson::Decode(TEXT("{"));
	TestFalse(TEXT("Malformed JSON has a read error"), Malformed.GetError().IsEmpty());
	UNexusUtilityProfile& Target = *NewObject<UNexusUtilityProfile>(GetTransientPackage(), NAME_None, RF_Transactional);
	TestFalse(TEXT("Apply rejects a failed review"), Invalid.ApplyTo(Target));
	TestTrue(TEXT("The target is untouched until confirmation"), Target.Options.IsEmpty() && Target.FallbackOptionId == 0);
	TestTrue(TEXT("Apply accepts a validated review"), Review.ApplyTo(Target));
	TestEqual(TEXT("Apply replaces the target's authored options"), Target.Options.Num(), Candidate->Options.Num());
	TestEqual(TEXT("Apply copies the fallback"), Target.FallbackOptionId, Candidate->FallbackOptionId);
	TestFalse(TEXT("Apply leaves runtime publication to the existing save path"), static_cast<bool>(Target.AcquireRevision()));
	return true;
}
}
#endif
