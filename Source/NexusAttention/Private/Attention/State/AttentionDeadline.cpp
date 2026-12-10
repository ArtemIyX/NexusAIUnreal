#include "AttentionDeadline.h"

#include "AttentionListenerStorage.h"
#include "../Scoring/AttentionPrepared.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <limits>

namespace Nexus::Attention
{
bool FAttentionDeadline::TryCalculate(const FAttentionLatency& Limits, const double Factor,
	const FAttentionTimeUs ArrivalUs, FAttentionTimeUs& ReadyUs) noexcept
{
	const double Offset = static_cast<double>(Limits.MaxUs - Limits.MinUs) * Factor;
	const FAttentionTimeUs Delay = Limits.MinUs + static_cast<FAttentionTimeUs>(Offset + 0.5);
	if (ArrivalUs > (std::numeric_limits<FAttentionTimeUs>::max)() - Delay)
	{
		return false;
	}
	ReadyUs = ArrivalUs + Delay;
	return true;
}

bool FAttentionListenerStorage::ScheduleAdmission(
	const FAttentionSnapshot& Snapshot, FAttentionAdmission& Entry) const noexcept
{
	const FAttentionProfile& Values = Profile->GetProfile();
	return (!Entry.Score.bHasReflex
			   || FAttentionDeadline::TryCalculate(
				   Values.ReflexLatency, Snapshot.ReflexDelayFactor, Entry.Cue->ArrivalUs, Entry.ReflexReadyUs))
		&& (!Entry.Score.bHasCognitive
			|| FAttentionDeadline::TryCalculate(
				Values.CognitiveLatency, Snapshot.CognitiveDelayFactor, Entry.Cue->ArrivalUs, Entry.CognitiveReadyUs));
}
}
