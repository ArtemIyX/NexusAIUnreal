#include "UtilityFixtureCliReport.h"

#include "Utility/UtilityFixtureRunner.h"
#include "Misc/FileHelper.h"

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityFixtures, Log, All);

namespace Nexus::Utility
{
FUtilityFixtureCliReport::FUtilityFixtureCliReport(bool bWriteReport)
	: bKeepText(bWriteReport)
{
	Line(TEXT("NEXUS_UTILITY_FIXTURES format=1"));
}

void FUtilityFixtureCliReport::Add(const FString& Path, const FUtilityFixtureReport& Set)
{
	Line(FString::Printf(TEXT("NEXUS_UTILITY_SET path=%s set=%d profile=%u outcome=%s error=%u:%u"),
		*Path, Set.SetId, Set.ProfileId, FUtilityFixtureRunner::Describe(Set.Outcome),
		static_cast<unsigned>(Set.Error.Status), Set.Error.Id));
	if (Set.Fixtures.IsEmpty())
	{
		++InvalidCount;
	}
	for (const FUtilityFixtureResult& Result : Set.Fixtures)
	{
		if (Result.Outcome == EUtilityFixtureOutcome::Passed)
		{
			++PassCount;
		}
		else if (FUtilityFixtureRunner::IsInvalid(Result.Outcome))
		{
			++InvalidCount;
		}
		else
		{
			++FailCount;
		}
		Line(FixtureLine(Set.SetId, Result));
	}
}

int32 FUtilityFixtureCliReport::Finish(const FString& Filename)
{
	Line(FString::Printf(TEXT("NEXUS_UTILITY_TOTAL pass=%d fail=%d invalid=%d"), PassCount, FailCount, InvalidCount));
	if (bKeepText && !FFileHelper::SaveStringToFile(TextReport, *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogNexusUtilityFixtures, Display, TEXT("Cannot write Utility fixtures report to %s"), *Filename);
		return Invalid;
	}
	if (InvalidCount != 0)
	{
		return Invalid;
	}
	return FailCount == 0 ? Passed : Failed;
}

void FUtilityFixtureCliReport::Line(const FString& Text)
{
	UE_LOG(LogNexusUtilityFixtures, Display, TEXT("%s"), *Text);
	if (bKeepText)
	{
		TextReport += Text;
		TextReport += TEXT("\n");
	}
}

FString FUtilityFixtureCliReport::FixtureLine(int32 Set, const FUtilityFixtureResult& Result)
{
	const std::optional<FUtilitySelection>& Choice = Result.Decision.Evaluation.Selection;
	const FUtilityCandidateKey Winner = Choice ? Choice->Key : FUtilityCandidateKey{};
	const FString Margin = Result.SmallestMargin ? FString::Printf(TEXT("%.17g"), *Result.SmallestMargin) : TEXT("-");
	return FString::Printf(TEXT("NEXUS_UTILITY_FIXTURE set=%d profile=%u fixture=%d outcome=%s winner=%u:%u rank=%u ")
		TEXT("leading=%u:%u following=%u:%u margin=%s reason=%s error=%u:%u"),
		Set, Result.ProfileId, Result.FixtureId, FUtilityFixtureRunner::Describe(Result.Outcome),
		Winner.OptionId, Winner.SubjectId, Choice ? Choice->Rank : 0, Result.Leading.OptionId, Result.Leading.SubjectId,
		Result.Following.OptionId, Result.Following.SubjectId, *Margin, Explain(Result),
		static_cast<unsigned>(Result.Error.Status), Result.Error.Id);
}

const TCHAR* FUtilityFixtureCliReport::Explain(const FUtilityFixtureResult& Result)
{
	if (Result.Outcome != EUtilityFixtureOutcome::ExpectationUnavailable)
	{
		return FUtilityFixtureRunner::Describe(Result.Outcome);
	}
	for (const FUtilityFixtureRow& Row : Result.Rows)
	{
		if (Row.Input.Key == Result.Leading)
		{
			return FUtilityFixtureRunner::Describe(Row);
		}
	}
	for (const FUtilityFixtureRow& Row : Result.Rows)
	{
		if (Row.Input.Key.OptionId == Result.Leading.OptionId
			&& (Row.Input.Rejection == EUtilityRejection::NoTarget || Row.Input.Rejection == EUtilityRejection::TargetUnavailable))
		{
			return FUtilityFixtureRunner::Describe(Row);
		}
	}
	return TEXT("target-not-in-frame");
}
}
