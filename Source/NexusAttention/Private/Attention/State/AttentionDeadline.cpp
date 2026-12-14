#include "AttentionDeadline.h"

#include "../AttentionInsights.h"

#include "AttentionListenerStorage.h"
#include "../Scoring/AttentionScoringContext.h"
#include "Attention/Data/Structs/AttentionLatency.h"
#include "Attention/Data/Structs/AttentionCue.h"

#include <limits>

namespace Nexus::Attention
{
FAttentionTimeUs FAttentionDeadline::CalculateDelay(const FAttentionLatency& Limits, const double Factor) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_CalculateDelay);
	const double Offset = static_cast<double>(Limits.MaxUs - Limits.MinUs) * Factor;
	return Limits.MinUs + static_cast<FAttentionTimeUs>(Offset + 0.5);
}

bool FAttentionDeadline::TryAdd(
	const FAttentionTimeUs Delay, const FAttentionTimeUs ArrivalUs, FAttentionTimeUs& ReadyUs) noexcept
{
	if (ArrivalUs > (std::numeric_limits<FAttentionTimeUs>::max)() - Delay)
	{
		return false;
	}
	ReadyUs = ArrivalUs + Delay;
	return true;
}

bool FAttentionListenerStorage::ScheduleAdmission(
	const FAttentionScoringContext& Context, FAttentionAdmission& Entry) const noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_CheckDeadlines);
	return (!Entry.Score.bHasReflex
			   || FAttentionDeadline::TryAdd(Context.ReflexDelayUs, Entry.Cue->ArrivalUs, Entry.ReflexReadyUs))
		&& (!Entry.Score.bHasCognitive
			|| FAttentionDeadline::TryAdd(Context.CognitiveDelayUs, Entry.Cue->ArrivalUs, Entry.CognitiveReadyUs));
}
}
