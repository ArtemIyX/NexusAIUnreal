#include "UtilitySelectionPolicy.h"

#include "Utility/Data/Structs/UtilityCommitment.h"
#include "Utility/Data/Structs/UtilitySelection.h"

namespace Nexus::Utility
{
bool FUtilitySelectionPolicy::IsBetter(const FUtilitySelection& Candidate, const FUtilitySelection& CurrentBest)
{
	if (Candidate.Rank != CurrentBest.Rank)
	{
		return Candidate.Rank > CurrentBest.Rank;
	}
	if (Candidate.AdjustedScore != CurrentBest.AdjustedScore)
	{
		return Candidate.AdjustedScore > CurrentBest.AdjustedScore;
	}
	return Candidate.Key < CurrentBest.Key;
}

FUtilitySelection FUtilitySelectionPolicy::ApplyCommitment(
	const FUtilitySelection& Best, const FUtilitySelection& Incumbent, const FUtilityCommitment& Commitment)
{
	if (Best.Key == Incumbent.Key)
	{
		return Best;
	}
	if (Best.Rank > Incumbent.Rank)
	{
		return WithReason(Best, EUtilitySelectionReason::HigherRank);
	}
	if (Commitment.ElapsedTicks < Commitment.MinimumTicks)
	{
		return WithReason(Incumbent, EUtilitySelectionReason::MinimumDuration);
	}

	const FUtilityScore RequiredScore =
		Incumbent.AdjustedScore * (1.0 + static_cast<FUtilityScore>(Commitment.SwitchMargin));
	if (Best.AdjustedScore <= RequiredScore)
	{
		return WithReason(Incumbent, EUtilitySelectionReason::SwitchMargin);
	}
	return Best;
}

FUtilitySelection FUtilitySelectionPolicy::WithReason(
	const FUtilitySelection& Selection, EUtilitySelectionReason Reason)
{
	return {Selection.Key, Selection.Rank, Selection.AdjustedScore, Reason};
}
}
