#include "UtilityPreparedScorer.h"

#include "../UtilitySelectionPolicy.h"
#include "../Data/Structs/UtilityPreparedData.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Data/Structs/UtilityPreparedInput.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"

#if !defined(NEXUSUTILITY_STANDALONE)
#include "Math/VectorRegister.h"
#elif !defined(NEXUSUTILITY_DISABLE_SIMD) && (defined(_M_X64) || defined(__x86_64__))
#include <emmintrin.h>
#define NEXUSUTILITY_PORTABLE_SSE2 1
#endif

#include <algorithm>
#include <cmath>

namespace Nexus::Utility
{
void FUtilityPreparedScorer::Score(const FUtilityPreparedData& Data, FLanes& Lanes, FUtilityIndex CandidateIndex,
	const FUtilityPreparedWork::FMask& Selected)
{
	const FUtilityPreparedCandidate& Candidate = Data.Candidates[CandidateIndex];
	FUtilityPreparedWork Work;
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
	{
		if (!Selected[LaneIndex])
		{
			continue;
		}

		const FUtilityPreparedInput& Input = *Lanes[LaneIndex].Input;
		const FUtilityCandidateState& State = Input.Candidates[CandidateIndex];
		if (!State.bIsEligible)
		{
			Work.Dispositions[LaneIndex] = EUtilityCandidateDisposition::Ineligible;
			continue;
		}
		if (State.bIsOnCooldown)
		{
			Work.Dispositions[LaneIndex] = EUtilityCandidateDisposition::OnCooldown;
			continue;
		}

		bool bHasFiniteInputs = true;
		for (const FUtilityValue Value : Input.Values.subspan(Candidate.FirstValue, Candidate.ValueCount))
		{
			if (!std::isfinite(Value))
			{
				bHasFiniteInputs = false;
				break;
			}
		}
		Work.Dispositions[LaneIndex] = bHasFiniteInputs ? EUtilityCandidateDisposition::ZeroPreference
														: EUtilityCandidateDisposition::NonFiniteInput;
		Work.Active[LaneIndex] = bHasFiniteInputs && Candidate.Weight > 0.0;
		Work.Product[LaneIndex] = Work.Active[LaneIndex] ? 1.0 : 0.0;
	}

	constexpr FUtilityIndex CommonSmallCount = 2;
	if (Candidate.ValueCount <= CommonSmallCount)
	{
		if (Candidate.ValueCount >= 1)
		{
			Accumulate(Data, Lanes, Candidate.FirstValue, Work);
		}
		if (Candidate.ValueCount == CommonSmallCount)
		{
			Accumulate(Data, Lanes, Candidate.FirstValue + 1, Work);
		}
	}
	else
	{
		for (FUtilityIndex Offset = 0; Offset < Candidate.ValueCount; ++Offset)
		{
			if (std::find(Work.Active.begin(), Work.Active.end(), true) == Work.Active.end())
			{
				break;
			}
			Accumulate(Data, Lanes, Candidate.FirstValue + Offset, Work);
		}
	}

	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
	{
		if (Selected[LaneIndex])
		{
			Finish(Data, Lanes[LaneIndex], CandidateIndex, Work, LaneIndex);
		}
	}
}

void FUtilityPreparedScorer::Accumulate(
	const FUtilityPreparedData& Data, const FLanes& Lanes, FUtilityIndex ValueIndex, FUtilityPreparedWork& Work)
{
	const FUtilityPreparedConsideration& Consideration = Data.Considerations[ValueIndex];
	FUtilityPreparedWork::FValues Values{};
	FUtilityIndex ActiveCount = 0;
	FUtilityIndex LastActive = 0;
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
	{
		if (Work.Active[LaneIndex])
		{
			Values[LaneIndex] = Lanes[LaneIndex].Input->Values[ValueIndex];
			LastActive = LaneIndex;
			++ActiveCount;
		}
	}
	if (ActiveCount == 0)
	{
		return;
	}
	if (ActiveCount == 1)
	{
		const FUtilityScore Delta = Values[LastActive] - Consideration.Minimum;
		const FUtilityScore RangeValue =
			Consideration.bUsesExactReciprocal ? Delta * Consideration.RangeFactor : Delta / Consideration.RangeFactor;
		const FUtilityScore Normalized = std::clamp(RangeValue, 0.0, 1.0);
		Work.Product[LastActive] *= Sample(Data, Consideration, Normalized);
		Work.Active[LastActive] = Work.Product[LastActive] > 0.0;
		return;
	}

#if !defined(NEXUSUTILITY_STANDALONE)
	const VectorRegister4Double Minimum = VectorLoadDouble1(&Consideration.Minimum);
	const VectorRegister4Double Factor = VectorLoadDouble1(&Consideration.RangeFactor);
	const VectorRegister4Double Zero = MakeVectorRegisterDouble(0.0, 0.0, 0.0, 0.0);
	const VectorRegister4Double One = MakeVectorRegisterDouble(1.0, 1.0, 1.0, 1.0);
	const VectorRegister4Double Delta = VectorSubtract(VectorLoad(Values.data()), Minimum);
	const VectorRegister4Double RangeValue =
		Consideration.bUsesExactReciprocal ? VectorMultiply(Delta, Factor) : VectorDivide(Delta, Factor);
	const VectorRegister4Double Normalized = VectorMin(One, VectorMax(Zero, RangeValue));

	VectorRegister4Double Factors = Normalized;
	if (Consideration.SampleCount != 0)
	{
		VectorStore(Normalized, Values.data());
		for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
		{
			if (Work.Active[LaneIndex])
			{
				Values[LaneIndex] = Sample(Data, Consideration, Values[LaneIndex]);
			}
		}
		Factors = VectorLoad(Values.data());
	}

	VectorStore(VectorMultiply(VectorLoad(Work.Product.data()), Factors), Work.Product.data());
#elif defined(NEXUSUTILITY_PORTABLE_SSE2)
	constexpr FUtilityIndex PairSize = 2;
	static_assert(FUtilityPreparedWork::LaneCount % PairSize == 0);
	const __m128d Minimum = _mm_set1_pd(Consideration.Minimum);
	const __m128d Factor = _mm_set1_pd(Consideration.RangeFactor);
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; LaneIndex += PairSize)
	{
		const __m128d Delta = _mm_sub_pd(_mm_loadu_pd(Values.data() + LaneIndex), Minimum);
		const __m128d RangeValue =
			Consideration.bUsesExactReciprocal ? _mm_mul_pd(Delta, Factor) : _mm_div_pd(Delta, Factor);
		const __m128d Normalized = _mm_min_pd(_mm_set1_pd(1.0), _mm_max_pd(_mm_setzero_pd(), RangeValue));
		_mm_storeu_pd(Values.data() + LaneIndex, Normalized);
	}
	if (Consideration.SampleCount != 0)
	{
		for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
		{
			if (Work.Active[LaneIndex])
			{
				Values[LaneIndex] = Sample(Data, Consideration, Values[LaneIndex]);
			}
		}
	}
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; LaneIndex += PairSize)
	{
		FUtilityScore* const Products = Work.Product.data() + LaneIndex;
		_mm_storeu_pd(Products, _mm_mul_pd(_mm_loadu_pd(Products), _mm_loadu_pd(Values.data() + LaneIndex)));
	}
#else
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
	{
		if (Work.Active[LaneIndex])
		{
			const FUtilityScore Delta = Values[LaneIndex] - Consideration.Minimum;
			const FUtilityScore RangeValue =
				Consideration.bUsesExactReciprocal ? Delta * Consideration.RangeFactor : Delta / Consideration.RangeFactor;
			Work.Product[LaneIndex] *= Sample(Data, Consideration, std::clamp(RangeValue, 0.0, 1.0));
		}
	}
#endif
	for (FUtilityIndex LaneIndex = 0; LaneIndex < FUtilityPreparedWork::LaneCount; ++LaneIndex)
	{
		Work.Active[LaneIndex] = Work.Active[LaneIndex] && Work.Product[LaneIndex] > 0.0;
	}
}

FUtilityScore FUtilityPreparedScorer::Sample(
	const FUtilityPreparedData& Data, const FUtilityPreparedConsideration& Consideration, FUtilityScore Normalized)
{
	if (Consideration.SampleCount == 0)
	{
		return Normalized;
	}

	const FUtilityIndex Last = Consideration.SampleCount - 1;
	const FUtilityScore Position = Normalized * static_cast<FUtilityScore>(Last);
	if (Position >= static_cast<FUtilityScore>(Last))
	{
		return Data.CurveSamples[Consideration.FirstSample + Last];
	}

	const FUtilityIndex Offset = static_cast<FUtilityIndex>(Position);
	const FUtilityIndex SampleIndex = Consideration.FirstSample + Offset;
	return std::lerp(static_cast<FUtilityScore>(Data.CurveSamples[SampleIndex]),
		static_cast<FUtilityScore>(Data.CurveSamples[SampleIndex + 1]), Position - static_cast<FUtilityScore>(Offset));
}

void FUtilityPreparedScorer::Finish(const FUtilityPreparedData& Data, FUtilityPreparedLane& Lane,
	FUtilityIndex CandidateIndex, const FUtilityPreparedWork& Work, FUtilityIndex LaneIndex)
{
	const FUtilityPreparedCandidate& Candidate = Data.Candidates[CandidateIndex];
	const FUtilityPreparedBucket& Bucket = Data.Buckets[Candidate.Bucket];
	EUtilityCandidateDisposition Disposition = Work.Dispositions[LaneIndex];
	const bool bWasScored = Disposition == EUtilityCandidateDisposition::ZeroPreference;
	const bool bIsIncumbent = Lane.IncumbentIndex == CandidateIndex;
	FUtilityScore Base = 0.0;
	FUtilityScore Adjusted = 0.0;

	if (bWasScored)
	{
		const FUtilityScore Raw = Work.Product[LaneIndex];
		Base = (Raw + (1.0 - Raw) * Candidate.Compensation * Raw) * Candidate.Weight;
		if (Base > 0.0)
		{
			Adjusted = Base * (1.0 + (bIsIncumbent ? Lane.Input->Commitment->InertiaBonus : 0.0));
			Disposition = Adjusted >= Bucket.Rule.Threshold ? EUtilityCandidateDisposition::Qualified
															: EUtilityCandidateDisposition::BelowThreshold;
		}
	}

	if (!Lane.Input->Diagnostics.empty())
	{
		const std::optional<FUtilityCandidateScores> Scores =
			bWasScored ? std::optional<FUtilityCandidateScores>{FUtilityCandidateScores{Base, Adjusted}} : std::nullopt;
		Lane.Input->Diagnostics[CandidateIndex] = {Candidate.Key, Disposition, Scores};
	}
	if (Disposition != EUtilityCandidateDisposition::Qualified)
	{
		return;
	}

	const FUtilitySelection Selection{Candidate.Key, Bucket.Rule.Rank, Adjusted};
	if (!Lane.Best || FUtilitySelectionPolicy::IsBetter(Selection, *Lane.Best))
	{
		Lane.Best = Selection;
	}
	if (bIsIncumbent)
	{
		Lane.Incumbent = Selection;
	}
}
}
