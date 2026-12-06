#include "Utility/Prepared/UtilityPreparedProfile.h"

#include "../UtilityRequestValidator.h"
#include "../Data/Structs/UtilityPreparedData.h"
#include "UtilityPreparedOrder.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <utility>

namespace Nexus::Utility
{
FUtilityPreparedProfile::FUtilityPreparedProfile() = default;
FUtilityPreparedProfile::~FUtilityPreparedProfile() = default;
FUtilityPreparedProfile::FUtilityPreparedProfile(FUtilityPreparedProfile&& Other) noexcept = default;
FUtilityPreparedProfile& FUtilityPreparedProfile::operator=(FUtilityPreparedProfile&& Other) noexcept = default;

std::optional<FUtilityValidationFailure> FUtilityPreparedProfile::Prepare(const FUtilityRequest& Configuration)
{
	const FUtilityRequest StaticConfiguration{.Buckets = Configuration.Buckets, .Candidates = Configuration.Candidates};
	if (const std::optional<FUtilityValidationFailure> Failure =
			FUtilityRequestValidator::Validate(StaticConfiguration))
	{
		return Failure;
	}

	std::unique_ptr<FUtilityPreparedData> Prepared = std::make_unique<FUtilityPreparedData>();
	Prepared->Buckets.reserve(Configuration.Buckets.size());
	Prepared->Candidates.reserve(Configuration.Candidates.size());
	for (const FUtilityBucket& Bucket : Configuration.Buckets)
	{
		Prepared->Buckets.push_back({Bucket});
	}

	FUtilityIndex ValueCount = 0;
	for (const FUtilityCandidate& Candidate : Configuration.Candidates)
	{
		ValueCount += Candidate.Considerations.size();
	}
	Prepared->Considerations.reserve(ValueCount);

	using FCurveSizes = std::map<FUtilityIndex, FUtilityIndex>;
	std::map<const FUtilityValue*, FCurveSizes> CurveOffsets;
	for (const FUtilityCandidate& Candidate : Configuration.Candidates)
	{
		const FUtilityIndex Count = Candidate.Considerations.size();
		const FUtilityScore Compensation = Count == 0 ? 0.0 : 1.0 - 1.0 / static_cast<FUtilityScore>(Count);
		Prepared->Candidates.push_back({Candidate.Key, Candidate.BucketIndex, Prepared->Considerations.size(), Count,
			Candidate.Weight, Compensation});
		++Prepared->Buckets[Candidate.BucketIndex].CandidateCount;

		for (const FUtilityConsideration& Consideration : Candidate.Considerations)
		{
			FUtilityIndex SampleOffset = 0;
			const std::span<const FUtilityValue> Samples = Consideration.CurveSamples;
			if (!Samples.empty())
			{
				FCurveSizes& Sizes = CurveOffsets[Samples.data()];
				const FCurveSizes::const_iterator Existing = Sizes.find(Samples.size());
				if (Existing != Sizes.end())
				{
					SampleOffset = Existing->second;
				}
				else
				{
					SampleOffset = Prepared->CurveSamples.size();
					Prepared->CurveSamples.insert(Prepared->CurveSamples.end(), Samples.begin(), Samples.end());
					Sizes.emplace(Samples.size(), SampleOffset);
				}
			}

			const FUtilityScore Min = Consideration.Min;
			const FUtilityScore Width = static_cast<FUtilityScore>(Consideration.Max) - Min;
			int Exponent = 0;
			// A rounded reciprocal can move an otherwise equal score below its activation threshold.
			const bool bUsesExactReciprocal = std::frexp(Width, &Exponent) == 0.5;
			const FUtilityScore Factor = bUsesExactReciprocal ? 1.0 / Width : Width;
			Prepared->Considerations.push_back({Min, Factor, SampleOffset, Samples.size(), bUsesExactReciprocal});
		}
	}

	Prepared->BucketOrder.resize(Prepared->Candidates.size());
	std::iota(Prepared->BucketOrder.begin(), Prepared->BucketOrder.end(), FUtilityIndex{0});
	std::sort(Prepared->BucketOrder.begin(), Prepared->BucketOrder.end(), FUtilityPreparedOrder(*Prepared));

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
