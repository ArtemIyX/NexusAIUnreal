#include "UtilityWorkloadAgent.h"

#include <limits>

namespace Nexus::Utility::Tests
{
void FUtilityWorkloadAgent::Initialize(const FUtilityWorkloadProfile& Profile, FUtilityIndex Ordinal,
	bool bIsReplay) noexcept
{
	ValueCount = 0;
	Commitment.reset();
	for (FUtilityIndex Index = 0; Index < Candidates.size(); ++Index)
	{
		SetCandidate(Profile, Index, Ordinal, bIsReplay);
	}
	if (bIsReplay && Ordinal % 2 == 0)
	{
		constexpr FUtilityIndex IncumbentIndex = 8;
		Commitment = {Candidates[IncumbentIndex].Key, Ordinal, 4, 0.25F, 0.125F};
	}
}

void FUtilityWorkloadAgent::SetCandidate(const FUtilityWorkloadProfile& Profile, FUtilityIndex Index,
	FUtilityIndex Ordinal, bool bIsReplay) noexcept
{
	const bool bIsBoundary = bIsReplay && Index == 0;
	const bool bIsFallback = bIsReplay && Index + 1 == Candidates.size();
	const FUtilityIndex FirstValue = ValueCount;
	FUtilityIndex Count = FUtilityWorkloadProfile::ConsiderationsPerCandidate;
	if (bIsBoundary || bIsFallback)
	{
		Count = bIsBoundary ? 1 : 0;
	}
	for (FUtilityIndex Offset = 0; Offset < Count; ++Offset)
	{
		constexpr FUtilityIndex Permutation = 17;
		constexpr FUtilityIndex Denominator = 8;
		constexpr FUtilityIndex PatternLength = 69;
		const FUtilityIndex Sample = (Index * Permutation + Offset + Ordinal) % PatternLength;
		const FUtilityValue Value = bIsBoundary ? 5.0F : static_cast<FUtilityValue>(Sample) / Denominator;
		const FUtilityValue Maximum = Offset % 2 == 0 ? 7.0F : 8.0F;
		const std::span<const FUtilityValue> Curve =
			Profile.bHasCurve && !bIsBoundary ? std::span{Profile.Curve} : std::span<const FUtilityValue>{};
		const bool bHasNonFiniteValue = bIsReplay && Index == 5 && Offset == 0 && Ordinal % 2 == 1;
		Values[ValueCount] = bHasNonFiniteValue ? std::numeric_limits<FUtilityValue>::quiet_NaN() : Value;
		Considerations[ValueCount] = {Values[ValueCount], 0.0F, Maximum, Curve};
		++ValueCount;
	}

	constexpr FUtilityIndex OptionsPerBucket = 7;
	constexpr FUtilityIndex TargetsPerOption = 2;
	const FUtilityCandidateKey Key{static_cast<FUtilityOptionId>(Index / TargetsPerOption + 1),
		static_cast<FUtilitySubjectId>(Index % TargetsPerOption)};
	const bool bIsEligible = bIsFallback || (Index + Ordinal) % 7 != 3;
	const bool bIsOnCooldown = !bIsFallback && (Index + Ordinal) % 9 == 4;
	const FUtilityValue Weight = bIsBoundary ? 1.0F : static_cast<FUtilityValue>(4 + Index % 5) / 8.0F;
	States[Index] = {bIsEligible, bIsOnCooldown};
	Candidates[Index] = {Key, Index / OptionsPerBucket, bIsEligible, bIsOnCooldown, Weight,
		std::span{Considerations}.subspan(FirstValue, Count)};
}

FUtilityRequest FUtilityWorkloadAgent::Direct(const FUtilityWorkloadProfile& Profile, bool bUseDiagnostics) noexcept
{
	return {Profile.Buckets, Candidates, Commitment,
		bUseDiagnostics ? std::span{Diagnostics} : std::span<FUtilityCandidateDiagnostic>{}};
}

FUtilityPreparedInput FUtilityWorkloadAgent::Prepared(bool bUseDiagnostics) noexcept
{
	return {States, std::span{Values}.first(ValueCount), Commitment,
		bUseDiagnostics ? std::span{Diagnostics} : std::span<FUtilityCandidateDiagnostic>{}};
}
}
