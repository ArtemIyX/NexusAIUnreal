#include "UtilityTestAssertions.h"

#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/UtilityEvaluator.h"

#include "Misc/AutomationTest.h"

#include <cmath>

namespace Nexus::Utility::Tests
{
FUtilityCandidate FUtilityTestAssertions::MakeCandidate(
	const FUtilityCandidateKey& Key, FUtilityValue Weight, FUtilityIndex BucketIndex)
{
	return {.Key = Key, .BucketIndex = BucketIndex, .bIsEligible = true, .Weight = Weight};
}

void FUtilityTestAssertions::ExpectSelection(
	FAutomationTestBase& Test, const FUtilityResult& Result, const FUtilityCandidateKey& Key)
{
	Test.TestTrue(TEXT("A candidate is selected"), Result.Status == EUtilityResultStatus::Selected);
	Test.TestTrue(
		TEXT("The selected candidate has the expected key"), Result.Selection && Result.Selection->Key == Key);
	Test.TestFalse(TEXT("Selection does not contain a validation failure"), Result.Failure.has_value());
}

void FUtilityTestAssertions::ExpectNoChoice(FAutomationTestBase& Test, const FUtilityResult& Result)
{
	Test.TestTrue(TEXT("There is no qualified choice"), Result.Status == EUtilityResultStatus::NoChoice);
	Test.TestFalse(TEXT("No choice has no selection payload"), Result.Selection.has_value());
	Test.TestFalse(TEXT("No choice does not contain a validation failure"), Result.Failure.has_value());
}

void FUtilityTestAssertions::ExpectScore(
	FAutomationTestBase& Test, const FUtilityResult& Result, FUtilityScore AdjustedScore)
{
	constexpr FUtilityScore ScoreTolerance = 1.0e-9;
	Test.TestTrue(TEXT("Selection reports the expected adjusted score"),
		Result.Selection && std::abs(Result.Selection->AdjustedScore - AdjustedScore) <= ScoreTolerance);
}

void FUtilityTestAssertions::ExpectReason(
	FAutomationTestBase& Test, const FUtilityResult& Result, EUtilitySelectionReason Reason)
{
	Test.TestTrue(
		TEXT("Selection reports the expected reason"), Result.Selection && Result.Selection->Reason == Reason);
}

void FUtilityTestAssertions::ExpectValidation(
	FAutomationTestBase& Test, const FUtilityRequest& Request, const FUtilityValidationFailure& Expected)
{
	constexpr FUtilityCandidateKey SentinelKey{400, 500};
	constexpr FUtilityCandidateScores SentinelScores{0.25, 0.75};
	for (FUtilityCandidateDiagnostic& Diagnostic : Request.Diagnostics)
	{
		Diagnostic = {SentinelKey, EUtilityCandidateDisposition::Qualified, SentinelScores};
	}

	const FUtilityResult Result = FUtilityEvaluator::Evaluate(Request);
	Test.TestTrue(
		TEXT("Malformed configuration is an invalid request"), Result.Status == EUtilityResultStatus::InvalidRequest);
	Test.TestFalse(TEXT("Invalid requests never select a candidate"), Result.Selection.has_value());
	Test.TestTrue(TEXT("Validation reports the expected first failure and indexes"),
		Result.Failure && Result.Failure->Reason == Expected.Reason && Result.Failure->Index == Expected.Index
			&& Result.Failure->ConsiderationIndex == Expected.ConsiderationIndex
			&& Result.Failure->CurveSampleIndex == Expected.CurveSampleIndex);

	for (const FUtilityCandidateDiagnostic& Diagnostic : Request.Diagnostics)
	{
		Test.TestTrue(TEXT("Invalid requests preserve the caller's diagnostic buffer"),
			Diagnostic.Key == SentinelKey && Diagnostic.Disposition == EUtilityCandidateDisposition::Qualified
				&& Diagnostic.Scores && Diagnostic.Scores->Base == SentinelScores.Base
				&& Diagnostic.Scores->Adjusted == SentinelScores.Adjusted);
	}
}

void FUtilityTestAssertions::ExpectSameResult(
	FAutomationTestBase& Test, const FUtilityResult& First, const FUtilityResult& Second)
{
	Test.TestTrue(TEXT("Repeated selection preserves status and the full result"),
		First.Status == Second.Status && First.Selection && Second.Selection && !First.Failure && !Second.Failure
			&& First.Selection->Key == Second.Selection->Key && First.Selection->Rank == Second.Selection->Rank
			&& First.Selection->AdjustedScore == Second.Selection->AdjustedScore
			&& First.Selection->Reason == Second.Selection->Reason);
}
}
