#include "AttentionListenerStorage.h"

#include "../AttentionInsights.h"
#include "AttentionDelayQueue.h"
#include "../Scoring/AttentionPrepared.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <algorithm>

namespace Nexus::Attention
{
void FAttentionListenerStorage::Admit(const FAttentionSnapshot& Snapshot, FAttentionResult& Result) noexcept
{
	const FAttentionProfile& Values = Profile->GetProfile();
	const std::size_t Capacity = Snapshot.Tier == EAttentionTier::Near ? Values.NearInboxSlots : Values.FarInboxSlots;
	std::vector<FAttentionAdmission>::iterator KeptEnd;
	{
		NEXUSATTENTION_CPU_SCOPE(NexusAttention_RankInbox);
		const std::vector<FAttentionAdmission>::iterator EligibleEnd =
			std::partition(Admissions.begin(), Admissions.end(), HasResponse);
		const std::size_t Eligible = static_cast<std::size_t>(EligibleEnd - Admissions.begin());
		KeptEnd = EligibleEnd;
		if (Eligible > Capacity)
		{
			KeptEnd = Admissions.begin() + static_cast<std::ptrdiff_t>(Capacity);
			std::partial_sort(Admissions.begin(), KeptEnd, EligibleEnd, IsInboxBefore);
			Result.InboxDropped = Eligible - Capacity;
		}
		else
		{
			std::sort(Admissions.begin(), KeptEnd, IsInboxBefore);
		}
	}

	NEXUSATTENTION_CPU_SCOPE(NexusAttention_AdmitAndPush);
	ReflexIndex.clear();
	CognitiveIndex.clear();
	for (std::vector<FAttentionAdmission>::const_iterator It = Admissions.begin(); It != KeptEnd; ++It)
	{
		QueueAdmission(*It, Result);
	}
}

void FAttentionListenerStorage::QueueAdmission(const FAttentionAdmission& Entry, FAttentionResult& Result) noexcept
{
	const FAttentionCue& Cue = *Entry.Cue;
	const FAttentionScore& Score = Entry.Score;
	const bool bIsStartle = Score.Band == EAttentionBand::Startle;
	if (Score.bHasReflex)
	{
		const double Rank = bIsStartle ? Score.Raw : Score.Effective;
		const FAttentionReflex Item{Binding.Listener, Cue.Key, Cue.ArrivalUs, Entry.ReflexReadyUs, Score.Band,
			Score.Quadrant, Rank, bIsStartle};
		FAttentionDelayQueue::Insert(Reflex, Config.ReflexCapacity, Item, Result.Reflex, &ReflexIndex);
	}
	if (Score.bHasCognitive)
	{
		const FAttentionCognitive Item{
			Binding.Listener, Cue.Key, Cue.ArrivalUs, Entry.CognitiveReadyUs, Score.Band, Score.Effective};
		FAttentionDelayQueue::Insert(Cognitive, Config.CognitiveCapacity, Item, Result.Cognitive, &CognitiveIndex);
	}
}

bool FAttentionListenerStorage::HasResponse(const FAttentionAdmission& Entry) noexcept
{
	return Entry.Score.bHasReflex || Entry.Score.bHasCognitive;
}

bool FAttentionListenerStorage::IsInboxBefore(
	const FAttentionAdmission& Left, const FAttentionAdmission& Right) noexcept
{
	// A startle bypasses focus at admission as well as when competing for the reflex lane.
	const double LeftRank = Left.Score.Band == EAttentionBand::Startle
							  ? (std::max)(Left.Score.Raw, Left.Score.Effective)
							  : Left.Score.Effective;
	const double RightRank = Right.Score.Band == EAttentionBand::Startle
							   ? (std::max)(Right.Score.Raw, Right.Score.Effective)
							   : Right.Score.Effective;
	if (LeftRank != RightRank)
	{
		return LeftRank > RightRank;
	}
	if (Left.Cue->ArrivalUs != Right.Cue->ArrivalUs)
	{
		return Left.Cue->ArrivalUs < Right.Cue->ArrivalUs;
	}
	return IsCueBefore(Left, Right);
}
}
