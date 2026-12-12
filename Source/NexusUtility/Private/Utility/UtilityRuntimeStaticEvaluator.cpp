#include "UtilityRuntimeBindings.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"

namespace Nexus::Utility
{
void FUtilityRuntimeBindings::PrepareStaticEvaluator(const FUtilityCookedProfile& Profile) noexcept
{
	const std::span<const FUtilityProfileOption> Options = Profile.GetOptions();
	for (const FUtilityProfileOption& Option : Options)
	{
		if (Option.Target != EUtilityTargetBinding::None || Option.PersonalityFactId != 0)
		{
			return;
		}
	}
	std::array<FUtilityBucket, FUtilityProfileLimits::MaxBuckets> Buckets;
	const std::span<const FUtilityProfileBucket> Rules = Profile.GetBuckets();
	for (FUtilityIndex Index = 0; Index < Rules.size(); ++Index)
	{
		Buckets[Index] = {Rules[Index].Rank, Rules[Index].Threshold};
	}
	std::array<FUtilityCandidate, FUtilityProfileLimits::MaxOptions> Candidates;
	constexpr FUtilityIndex MaxValues = FUtilityProfileLimits::MaxOptions * FUtilityProfileLimits::MaxConsiderations;
	std::array<FUtilityConsideration, MaxValues> Considerations;
	FUtilityIndex ValueCount = 0;
	for (FUtilityIndex Index = 0; Index < Options.size(); ++Index)
	{
		const FUtilityProfileOption& Option = Options[Index];
		const FUtilityIndex First = ValueCount;
		for (const FUtilityProfileConsideration& Spec : std::span{Option.Considerations}.first(Option.ConsiderationCount))
		{
			Considerations[ValueCount++] = {0.0F, Spec.Minimum, Spec.Maximum, Spec.Samples};
		}
		FUtilityIndex Bucket = 0;
		while (Rules[Bucket].Id != Option.BucketId)
		{
			++Bucket;
		}
		Candidates[Index] = {{Option.Id, 0}, Bucket, false, false, Option.Weight,
			std::span{Considerations}.subspan(First, ValueCount - First)};
	}
	const FUtilityRequest Request{std::span{Buckets}.first(Rules.size()), std::span{Candidates}.first(Options.size())};
	// The canonical descriptors remain usable through the direct evaluator if the optional accelerator cannot prepare.
	bHasStaticEvaluator = !StaticEvaluator.Prepare(Request);
}
}
