#include "Utility/UtilityFixtureRunner.h"

#include <cmath>

namespace Nexus::Utility
{
class FUtilityFixtureRanking
{
public:
	[[nodiscard]] static const FUtilityFixtureRow* FindQualified(const FUtilityFixtureResult& Result,
		const FUtilityCandidateKey& Key) noexcept;
	[[nodiscard]] static bool IsKeyValid(const FUtilityCookedProfile& Profile, const FNexusUtilityFixtureChoice& Choice,
		bool bMayBeOmitted) noexcept;
	[[nodiscard]] static FUtilityBucketRank FindRank(const FUtilityCookedProfile& Profile, FUtilityOptionId OptionId) noexcept;
};

class FUtilityFixtureRowOrder
{
public:
	explicit FUtilityFixtureRowOrder(const TArray<FUtilityFixtureRow>& Rows) noexcept : Rows(Rows) {}
	[[nodiscard]] bool operator()(int32 Left, int32 Right) const noexcept;

private:
	const TArray<FUtilityFixtureRow>& Rows;
};

bool FUtilityFixtureRowOrder::operator()(int32 Left, int32 Right) const noexcept
{
	const FUtilityFixtureRow& First = Rows[Left];
	const FUtilityFixtureRow& Second = Rows[Right];
	if (First.Rank != Second.Rank)
	{
		return First.Rank > Second.Rank;
	}
	if (First.Evaluation.Scores->Adjusted != Second.Evaluation.Scores->Adjusted)
	{
		return First.Evaluation.Scores->Adjusted > Second.Evaluation.Scores->Adjusted;
	}
	return First.Input.Key < Second.Input.Key;
}

FUtilityBucketRank FUtilityFixtureRanking::FindRank(const FUtilityCookedProfile& Profile, FUtilityOptionId OptionId) noexcept
{
	const FUtilityProfileOption* Option = Profile.FindOption(OptionId);
	if (Option)
	{
		for (const FUtilityProfileBucket& Bucket : Profile.GetBuckets())
		{
			if (Bucket.Id == Option->BucketId)
			{
				return Bucket.Rank;
			}
		}
	}
	return 0;
}

const FUtilityFixtureRow* FUtilityFixtureRanking::FindQualified(const FUtilityFixtureResult& Result,
	const FUtilityCandidateKey& Key) noexcept
{
	for (int32 Index : Result.RankOrder)
	{
		const FUtilityFixtureRow& Row = Result.Rows[Index];
		if (Row.Input.Key == Key)
		{
			return &Row;
		}
	}
	return nullptr;
}

bool FUtilityFixtureRanking::IsKeyValid(const FUtilityCookedProfile& Profile, const FNexusUtilityFixtureChoice& Choice,
	bool bMayBeOmitted) noexcept
{
	if (Choice.OptionId == 0 && bMayBeOmitted)
	{
		return Choice.SubjectId == 0;
	}
	if (Choice.OptionId <= 0 || Choice.SubjectId < 0)
	{
		return false;
	}
	const FUtilityProfileOption* Option = Profile.FindOption(static_cast<FUtilityOptionId>(Choice.OptionId));
	return Option && (Option->Target == EUtilityTargetBinding::SanitizedTarget) == (Choice.SubjectId > 0);
}

FUtilityCandidateKey FUtilityFixtureRunner::ToKey(const FNexusUtilityFixtureChoice& Choice) noexcept
{
	return {static_cast<FUtilityOptionId>(Choice.OptionId), static_cast<FUtilitySubjectId>(Choice.SubjectId)};
}

bool FUtilityFixtureRunner::IsExpectationValid(const FUtilityCookedProfile& Profile, const FNexusUtilityDecisionFixture& Fixture)
{
	if (!std::isfinite(Fixture.MinimumRelativeMargin) || Fixture.MinimumRelativeMargin < 0.0
		|| Fixture.ExpectedOrder.Num() > static_cast<int32>(FUtilityRuntimeEvaluator::MaxRows)
		|| (Fixture.ExpectedWinner.OptionId == 0 && Fixture.ExpectedOrder.IsEmpty())
		|| !FUtilityFixtureRanking::IsKeyValid(Profile, Fixture.ExpectedWinner, true))
	{
		return false;
	}
	for (int32 Index = 0; Index < Fixture.ExpectedOrder.Num(); ++Index)
	{
		const FNexusUtilityFixtureChoice& Entry = Fixture.ExpectedOrder[Index];
		if (!FUtilityFixtureRanking::IsKeyValid(Profile, Entry, false))
		{
			return false;
		}
		for (int32 Previous = 0; Previous < Index; ++Previous)
		{
			if (ToKey(Fixture.ExpectedOrder[Previous]) == ToKey(Entry))
			{
				return false;
			}
		}
	}
	return true;
}

void FUtilityFixtureRunner::CollectRows(const FUtilityCookedProfile& Profile, FUtilityFixtureResult& Result,
	std::span<const FUtilityRuntimeRow> Rows, std::span<const FUtilityCandidateDiagnostic> Diagnostics)
{
	Result.Rows.Reserve(static_cast<int32>(Rows.size()));
	Result.RankOrder.Reserve(static_cast<int32>(Rows.size()));
	for (FUtilityIndex Index = 0; Index < Rows.size(); ++Index)
	{
		const FUtilityCandidateDiagnostic& Diagnostic = Diagnostics[Index];
		const int32 Row = Result.Rows.Add({Rows[Index], Diagnostic, FUtilityFixtureRanking::FindRank(Profile, Diagnostic.Key.OptionId)});
		if (Diagnostic.Disposition == EUtilityCandidateDisposition::Qualified && Diagnostic.Scores && Diagnostic.Scores->Adjusted > 0.0)
		{
			Result.RankOrder.Add(Row);
		}
	}
	Result.RankOrder.Sort(FUtilityFixtureRowOrder{Result.Rows});
}

EUtilityFixtureOutcome FUtilityFixtureRunner::CheckExpectations(const FNexusUtilityDecisionFixture& Fixture,
	FUtilityFixtureResult& Result)
{
	const EUtilityFixtureOutcome Winner = CheckWinner(Fixture, Result);
	return Winner == EUtilityFixtureOutcome::Passed ? CheckOrder(Fixture, Result) : Winner;
}

EUtilityFixtureOutcome FUtilityFixtureRunner::CheckWinner(const FNexusUtilityDecisionFixture& Fixture,
	FUtilityFixtureResult& Result)
{
	if (Fixture.ExpectedWinner.OptionId == 0)
	{
		return EUtilityFixtureOutcome::Passed;
	}
	const FUtilityCandidateKey Expected = ToKey(Fixture.ExpectedWinner);
	const FUtilityFixtureRow* Leader = FUtilityFixtureRanking::FindQualified(Result, Expected);
	if (!Leader)
	{
		Result.Leading = Expected;
		return EUtilityFixtureOutcome::ExpectationUnavailable;
	}
	const std::optional<FUtilitySelection>& Selection = Result.Decision.Evaluation.Selection;
	if (!Selection || Selection->Key != Expected)
	{
		Result.Leading = Expected;
		Result.Following = Selection ? Selection->Key : FUtilityCandidateKey{};
		return EUtilityFixtureOutcome::WinnerMismatch;
	}
	if (Fixture.MinimumRelativeMargin > 0.0)
	{
		for (int32 Index : Result.RankOrder)
		{
			const FUtilityFixtureRow& Rival = Result.Rows[Index];
			if (Rival.Rank == Leader->Rank && Rival.Input.Key != Leader->Input.Key)
			{
				return Compare(*Leader, Rival, Fixture.MinimumRelativeMargin, Result);
			}
		}
	}
	return EUtilityFixtureOutcome::Passed;
}

EUtilityFixtureOutcome FUtilityFixtureRunner::CheckOrder(const FNexusUtilityDecisionFixture& Fixture,
	FUtilityFixtureResult& Result)
{
	const int32 Count = Fixture.ExpectedOrder.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FUtilityCandidateKey Expected = ToKey(Fixture.ExpectedOrder[Index]);
		const FUtilityFixtureRow* Wanted = FUtilityFixtureRanking::FindQualified(Result, Expected);
		if (!Wanted)
		{
			Result.Leading = Expected;
			return EUtilityFixtureOutcome::ExpectationUnavailable;
		}
		if (!Result.RankOrder.IsValidIndex(Index))
		{
			Result.Leading = Expected;
			return EUtilityFixtureOutcome::OrderMismatch;
		}
		const FUtilityFixtureRow& Actual = Result.Rows[Result.RankOrder[Index]];
		if (Actual.Input.Key != Expected)
		{
			Result.Leading = Expected;
			Result.Following = Actual.Input.Key;
			return EUtilityFixtureOutcome::OrderMismatch;
		}
	}
	const int32 Comparisons = FMath::Min(Count, Result.RankOrder.Num() - 1);
	for (int32 Index = 0; Index < Comparisons; ++Index)
	{
		const FUtilityFixtureRow& Leader = Result.Rows[Result.RankOrder[Index]];
		const FUtilityFixtureRow& Follower = Result.Rows[Result.RankOrder[Index + 1]];
		const EUtilityFixtureOutcome Status = Compare(Leader, Follower, Fixture.MinimumRelativeMargin, Result);
		if (Status != EUtilityFixtureOutcome::Passed)
		{
			return Status;
		}
	}
	return EUtilityFixtureOutcome::Passed;
}

EUtilityFixtureOutcome FUtilityFixtureRunner::Compare(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Follower,
	double Minimum, FUtilityFixtureResult& Result)
{
	if (Leader.Rank != Follower.Rank)
	{
		return EUtilityFixtureOutcome::Passed;
	}
	const double Leading = Leader.Evaluation.Scores->Adjusted;
	const double Trailing = Follower.Evaluation.Scores->Adjusted;
	const double Margin = (Leading - Trailing) / Trailing;
	if (!Result.SmallestMargin || Margin < *Result.SmallestMargin)
	{
		Result.SmallestMargin = Margin;
		Result.Leading = Leader.Input.Key;
		Result.Following = Follower.Input.Key;
	}
	if (Leading == Trailing)
	{
		return EUtilityFixtureOutcome::Tie;
	}
	return Leading >= Trailing * (1.0 + Minimum) ? EUtilityFixtureOutcome::Passed : EUtilityFixtureOutcome::Margin;
}
}
