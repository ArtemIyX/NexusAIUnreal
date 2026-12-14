#include "Utility/Prepared/UtilityPreparedProfile.h"

#include "../Data/Structs/UtilityPreparationCounts.h"
#include "../Data/Structs/UtilityPreparedData.h"
#include "../UtilityRequestValidator.h"
#include "UtilityPreparedCurves.h"
#include "UtilityPreparedOrder.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace Nexus::Utility
{
FUtilityPreparedProfile::FUtilityPreparedProfile() = default;
FUtilityPreparedProfile::~FUtilityPreparedProfile() = default;
FUtilityPreparedProfile::FUtilityPreparedProfile(FUtilityPreparedProfile&& Other) noexcept = default;
FUtilityPreparedProfile& FUtilityPreparedProfile::operator=(FUtilityPreparedProfile&& Other) noexcept = default;

std::size_t FUtilityPreparedProfile::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + (Data ? sizeof(FUtilityPreparedData)
		+ Data->Buckets.capacity() * sizeof(FUtilityPreparedBucket)
		+ Data->Candidates.capacity() * sizeof(FUtilityPreparedCandidate)
		+ Data->BucketOrder.capacity() * sizeof(FUtilityIndex)
		+ Data->Considerations.capacity() * sizeof(FUtilityPreparedConsideration)
		+ Data->CurveSamples.capacity() * sizeof(FUtilityValue) : 0);
}

std::optional<FUtilityValidationFailure> FUtilityPreparedProfile::Prepare(const FUtilityRequest& Configuration) noexcept
{
	const FUtilityRequest StaticConfiguration{.Buckets = Configuration.Buckets, .Candidates = Configuration.Candidates};
	FUtilityPreparationCounts Counts;
	if (const std::optional<FUtilityValidationFailure> Failure = Counts.Measure(StaticConfiguration))
	{
		return Failure;
	}
	if (const std::optional<FUtilityValidationFailure> Failure = FUtilityRequestValidator::Validate(StaticConfiguration))
	{
		return Failure;
	}

	RuntimeSupport::TUnique<FUtilityPreparedData> Prepared = RuntimeSupport::TryMakeUnique<FUtilityPreparedData>();
	RuntimeSupport::FBuffer<FUtilityPreparedCurveReference> Curves;
	if (!Prepared || !Prepared->Buckets.TryReserve(Configuration.Buckets.size())
		|| !Prepared->Candidates.TryReserve(Configuration.Candidates.size())
		|| !Prepared->Considerations.TryReserve(Counts.Values)
		|| !Prepared->BucketOrder.TryResize(Configuration.Candidates.size()) || !Curves.TryReserve(Counts.Curves))
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedAllocationFailure};
	}
	for (const FUtilityBucket& Bucket : Configuration.Buckets)
	{
		Prepared->Buckets.push_back({Bucket});
	}
	for (const FUtilityCandidate& Candidate : Configuration.Candidates)
	{
		const FUtilityIndex Count = Candidate.Considerations.size();
		const FUtilityScore Compensation = Count == 0 ? 0.0 : 1.0 - 1.0 / static_cast<FUtilityScore>(Count);
		Prepared->Candidates.push_back({Candidate.Key, Candidate.BucketIndex, Prepared->Considerations.size(), Count,
			Candidate.Weight, Compensation});
		++Prepared->Buckets[Candidate.BucketIndex].CandidateCount;

		for (const FUtilityConsideration& Consideration : Candidate.Considerations)
		{
			const std::span<const FUtilityValue> Samples = Consideration.CurveSamples;
			if (!Samples.empty())
			{
				Curves.push_back({Samples, Prepared->Considerations.size()});
			}

			const FUtilityScore Min = Consideration.Min;
			const FUtilityScore Width = static_cast<FUtilityScore>(Consideration.Max) - Min;
			int Exponent = 0;
			// A rounded reciprocal can move an otherwise equal score below its activation threshold.
			const bool bUsesExactReciprocal = std::frexp(Width, &Exponent) == 0.5;
			const FUtilityScore Factor = bUsesExactReciprocal ? 1.0 / Width : Width;
			Prepared->Considerations.push_back({Min, Factor, 0, Samples.size(), bUsesExactReciprocal});
		}
	}

	if (!FUtilityPreparedCurves::TryCopy(Curves, *Prepared))
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedAllocationFailure};
	}
	if (!Prepared->BucketOrder.empty())
	{
		std::iota(Prepared->BucketOrder.begin(), Prepared->BucketOrder.end(), FUtilityIndex{0});
		std::sort(Prepared->BucketOrder.begin(), Prepared->BucketOrder.end(), FUtilityPreparedOrder(*Prepared));
	}

	FUtilityIndex First = 0;
	for (FUtilityPreparedBucket& Bucket : Prepared->Buckets)
	{
		Bucket.FirstCandidate = First;
		First += Bucket.CandidateCount;
	}

	Data = std::move(Prepared);
	return std::nullopt;
}
}
