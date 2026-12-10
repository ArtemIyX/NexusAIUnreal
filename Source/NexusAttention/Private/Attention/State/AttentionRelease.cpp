#include "AttentionListenerStorage.h"

#include "../AttentionInsights.h"
#include "AttentionDelayQueue.h"
#include "AttentionSpan.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"

namespace Nexus::Attention
{
FAttentionResult FAttentionListenerStorage::Release(const FAttentionReleaseRequest& Request) noexcept
{
	NEXUSATTENTION_CPU_SCOPE(NexusAttention_Release);
	if (Request.Binding != Binding)
	{
		return {EAttentionStatus::StaleBinding};
	}
	if (Request.NowUs < ClockUs)
	{
		return {EAttentionStatus::ClockRegression};
	}

	const std::size_t ReflexDue = Request.bIsReflexService ? FAttentionDelayQueue::CountDue(Reflex, Request.NowUs) : 0;
	const std::size_t CognitiveDue =
		Request.bIsCognitiveService ? FAttentionDelayQueue::CountDue(Cognitive, Request.NowUs) : 0;
	if (ReflexDue > Request.Reflex.size() || CognitiveDue > Request.Cognitive.size())
	{
		return {EAttentionStatus::OutputCapacity};
	}
	if (FAttentionSpan::Overlaps(Request.Reflex.first(ReflexDue), Request.Cognitive.first(CognitiveDue)))
	{
		return {EAttentionStatus::OutputOverlap};
	}

	FAttentionDelayQueue::Release(Reflex, Request.Reflex, ReflexDue, &ReflexIndex);
	FAttentionDelayQueue::Release(Cognitive, Request.Cognitive, CognitiveDue, &CognitiveIndex);
	ClockUs = Request.NowUs;
	FAttentionResult Result{EAttentionStatus::Ok};
	Result.Reflex.Released = ReflexDue;
	Result.Cognitive.Released = CognitiveDue;
	Result.Reflex.Deferred = Reflex.size();
	Result.Cognitive.Deferred = Cognitive.size();
	return Result;
}
}
