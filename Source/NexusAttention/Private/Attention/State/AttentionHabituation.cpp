#include "AttentionListenerStorage.h"

#include "../AttentionInsights.h"
#include "../Scoring/AttentionPrepared.h"
#include "../Scoring/AttentionRules.h"

#include <algorithm>
#include <cstdint>

namespace Nexus::Attention
{
FAttentionHabituation FAttentionListenerStorage::Recover(
	const FAttentionBucket& Bucket, const FAttentionTimeUs NowUs) const noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_RecoverHabituation);
	const FAttentionTimeUs Elapsed = NowUs - Bucket.LastStimulationUs;
	const FAttentionTimeUs Recovery = Profile->GetProfile().HabituationRecoveryUs;
	if (Elapsed >= Recovery)
	{
		return 0;
	}
	const FAttentionTimeUs Decay = Elapsed * FAttentionRules::MaxHabituation / Recovery;
	return Decay >= Bucket.Level ? 0 : static_cast<FAttentionHabituation>(Bucket.Level - Decay);
}

void FAttentionListenerStorage::ApplyHabituation(const FAttentionTimeUs NowUs) noexcept
{
	NEXUSATTENTION_CPU_SCOPE(NexusAttention_ApplyHabituation);
	for (const FAttentionAdmission& Entry : Admissions)
	{
		if (Entry.Bucket == FAttentionAdmission::NoBucket || Entry.Increment == 0)
		{
			continue;
		}
		FAttentionHabituation& Pending = PendingHabituation[Entry.Bucket];
		if (Pending == 0)
		{
			TouchedBuckets.push_back(Entry.Bucket);
		}
		const std::uint32_t Sum = static_cast<std::uint32_t>(Pending) + Entry.Increment;
		Pending = static_cast<FAttentionHabituation>(
			(std::min)(Sum, static_cast<std::uint32_t>(FAttentionRules::MaxHabituation)));
	}
	for (const std::size_t Index : TouchedBuckets)
	{
		FAttentionBucket& Bucket = Buckets[Index];
		const std::uint32_t Level = static_cast<std::uint32_t>(Recover(Bucket, NowUs)) + PendingHabituation[Index];
		Bucket.Level = static_cast<FAttentionHabituation>(
			(std::min)(Level, static_cast<std::uint32_t>(FAttentionRules::MaxHabituation)));
		Bucket.LastStimulationUs = NowUs;
		PendingHabituation[Index] = 0;
	}
	TouchedBuckets.clear();
}
}
