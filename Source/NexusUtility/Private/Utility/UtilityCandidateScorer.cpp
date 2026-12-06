#include "UtilityCandidateScorer.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityConsideration.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Utility
{
FUtilityCandidateDiagnostic FUtilityCandidateScorer::Score(
	const FUtilityCandidate& Candidate, const FUtilityBucket& Bucket, FUtilityValue InertiaBonus)
{
	if (!Candidate.bIsEligible)
	{
		return {Candidate.Key, EUtilityCandidateDisposition::Ineligible};
	}
	if (Candidate.bIsOnCooldown)
	{
		return {Candidate.Key, EUtilityCandidateDisposition::OnCooldown};
	}
	for (const FUtilityConsideration& Consideration : Candidate.Considerations)
	{
		if (!std::isfinite(Consideration.Value))
		{
			return {Candidate.Key, EUtilityCandidateDisposition::NonFiniteInput};
		}
	}

	const FUtilityScore Base = ScoreBase(Candidate);
	if (Base == 0.0)
	{
		return {Candidate.Key, EUtilityCandidateDisposition::ZeroPreference, FUtilityCandidateScores{0.0, 0.0}};
	}

	const FUtilityScore Adjusted = Base * (1.0 + static_cast<FUtilityScore>(InertiaBonus));
	const EUtilityCandidateDisposition Disposition = Adjusted >= Bucket.Threshold
													   ? EUtilityCandidateDisposition::Qualified
													   : EUtilityCandidateDisposition::BelowThreshold;
	return {Candidate.Key, Disposition, FUtilityCandidateScores{Base, Adjusted}};
}

FUtilityScore FUtilityCandidateScorer::ScoreBase(const FUtilityCandidate& Candidate)
{
	if (Candidate.Considerations.empty())
	{
		return static_cast<FUtilityScore>(Candidate.Weight);
	}

	FUtilityScore Raw = 1.0;
	for (const FUtilityConsideration& Consideration : Candidate.Considerations)
	{
		Raw *= SampleConsideration(Consideration);
	}

	const FUtilityScore Compensation = 1.0 - 1.0 / static_cast<FUtilityScore>(Candidate.Considerations.size());
	const FUtilityScore Combined = Raw + (1.0 - Raw) * Compensation * Raw;
	return Combined * static_cast<FUtilityScore>(Candidate.Weight);
}

FUtilityScore FUtilityCandidateScorer::SampleConsideration(const FUtilityConsideration& Consideration)
{
	const FUtilityScore Min = static_cast<FUtilityScore>(Consideration.Min);
	const FUtilityScore Max = static_cast<FUtilityScore>(Consideration.Max);
	const FUtilityScore Value = static_cast<FUtilityScore>(Consideration.Value);
	const FUtilityScore Normalized = std::clamp((Value - Min) / (Max - Min), 0.0, 1.0);
	if (Consideration.CurveSamples.empty())
	{
		return Normalized;
	}

	const FUtilityIndex LastIndex = Consideration.CurveSamples.size() - 1;
	const FUtilityScore Position = Normalized * static_cast<FUtilityScore>(LastIndex);
	if (Position >= static_cast<FUtilityScore>(LastIndex))
	{
		return static_cast<FUtilityScore>(Consideration.CurveSamples.back());
	}

	const FUtilityIndex Index = static_cast<FUtilityIndex>(Position);
	const FUtilityScore Fraction = Position - static_cast<FUtilityScore>(Index);
	return std::lerp(static_cast<FUtilityScore>(Consideration.CurveSamples[Index]),
		static_cast<FUtilityScore>(Consideration.CurveSamples[Index + 1]), Fraction);
}
}
