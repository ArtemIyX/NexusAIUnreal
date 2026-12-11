#include "Utility/Profile/UtilityProfileChoice.h"

#include "../UtilitySelectionPolicy.h"
#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Profile/UtilityProfileLimits.h"

#include <algorithm>
#include <array>

namespace Nexus::Utility
{
FUtilityResult FUtilityProfileChoice::Select(
	const FUtilityRequest& Request, const FUtilityProfileSettings& Settings, std::uint64_t Seed, FUtilityResult Result) noexcept
{
	if (Settings.Selection != EUtilitySelectionMode::WeightedTopN || !Result.Selection
		|| Request.Diagnostics.size() != Request.Candidates.size()
		|| Result.Selection->Reason == EUtilitySelectionReason::MinimumDuration
		|| Result.Selection->Reason == EUtilitySelectionReason::SwitchMargin)
	{
		return Result;
	}

	std::array<FUtilitySelection, FUtilityProfileLimits::MaxOptions> Top;
	const FUtilityIndex Limit = (std::min)(Top.size(), static_cast<FUtilityIndex>(Settings.TopCount));
	const FUtilityScore Floor = Result.Selection->AdjustedScore * (1.0 - Settings.TopWindow);
	FUtilityIndex Count = 0;
	std::optional<FUtilitySelection> Incumbent;
	for (FUtilityIndex Index = 0; Index < Request.Candidates.size(); ++Index)
	{
		const FUtilityCandidateDiagnostic& Diagnostic = Request.Diagnostics[Index];
		if (Diagnostic.Disposition != EUtilityCandidateDisposition::Qualified || !Diagnostic.Scores)
		{
			continue;
		}
		const FUtilityIndex Bucket = Request.Candidates[Index].BucketIndex;
		if (Bucket >= Request.Buckets.size())
		{
			return Result;
		}
		const FUtilityBucketRank Rank = Request.Buckets[Bucket].Rank;
		const FUtilitySelection Candidate{Diagnostic.Key, Rank, Diagnostic.Scores->Adjusted};
		if (Request.Commitment && Candidate.Key == Request.Commitment->CurrentKey)
		{
			Incumbent = Candidate;
		}
		if (Rank != Result.Selection->Rank || Candidate.AdjustedScore < Floor)
		{
			continue;
		}
		FUtilityIndex Insert = 0;
		while (Insert < Count && !FUtilitySelectionPolicy::IsBetter(Candidate, Top[Insert]))
		{
			++Insert;
		}
		if (Insert < Limit)
		{
			Count = (std::min)(Count + 1, Limit);
			for (FUtilityIndex Move = Count - 1; Move > Insert; --Move)
			{
				Top[Move] = Top[Move - 1];
			}
			Top[Insert] = Candidate;
		}
	}
	if (Count < 2)
	{
		return Result;
	}

	const std::span<const FUtilitySelection> Choices = std::span{Top}.first(Count);
	FUtilityScore Total = 0.0;
	for (const FUtilitySelection& Choice : Choices)
	{
		Total += Choice.AdjustedScore;
	}
	FUtilityScore Threshold = Draw(Seed) * Total;
	FUtilitySelection Selected = Choices.back();
	for (const FUtilitySelection& Choice : Choices)
	{
		Threshold -= Choice.AdjustedScore;
		if (Threshold < 0.0)
		{
			Selected = Choice;
			break;
		}
	}
	if (Incumbent)
	{
		Selected = FUtilitySelectionPolicy::ApplyCommitment(Selected, *Incumbent, *Request.Commitment);
	}
	Result.Selection = Selected;
	return Result;
}

double FUtilityProfileChoice::Draw(std::uint64_t Seed) noexcept
{
	// SplitMix64 followed by an exact conversion of the top 53 bits to [0, 1).
	constexpr std::uint64_t Increment = 0x9E3779B97F4A7C15ULL;
	constexpr std::uint64_t FirstMix = 0xBF58476D1CE4E5B9ULL;
	constexpr std::uint64_t SecondMix = 0x94D049BB133111EBULL;
	Seed += Increment;
	Seed = (Seed ^ (Seed >> 30)) * FirstMix;
	Seed = (Seed ^ (Seed >> 27)) * SecondMix;
	Seed ^= Seed >> 31;
	return static_cast<double>(Seed >> 11) * 0x1.0p-53;
}
}
