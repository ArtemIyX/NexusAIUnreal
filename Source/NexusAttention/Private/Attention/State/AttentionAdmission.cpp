#include "AttentionListenerStorage.h"

#include "../AttentionInsights.h"
#include "AttentionDelayQueue.h"
#include "../Scoring/AttentionPrepared.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <algorithm>
#include <array>

namespace Nexus::Attention
{
void FAttentionListenerStorage::Admit(const FAttentionSnapshot& Snapshot, FAttentionResult& Result) noexcept
{
	const FAttentionProfile& Values = Profile->GetProfile();
	const std::size_t Capacity = Snapshot.Tier == EAttentionTier::Near ? Values.NearInboxSlots : Values.FarInboxSlots;
	if (Capacity <= MaxTinyInbox && Admissions.size() > Capacity)
	{
		AdmitTiny(Capacity, Result);
		return;
	}
	RuntimeSupport::FBuffer<FAttentionAdmission>::iterator KeptEnd;
	{
		NEXUSATTENTION_CPU_SCOPE(NexusAttention_RankInbox);
		RuntimeSupport::FBuffer<FAttentionAdmission>::iterator EligibleEnd;
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_CompactEligible);
			EligibleEnd = std::partition(Admissions.begin(), Admissions.end(), HasResponse);
		}
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_RankEligible);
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
	for (RuntimeSupport::FBuffer<FAttentionAdmission>::const_iterator It = Admissions.begin(); It != KeptEnd; ++It)
	{
		QueueAdmission(*It, Result);
	}
}

void FAttentionListenerStorage::AdmitTiny(const std::size_t Capacity, FAttentionResult& Result) noexcept
{
	std::array<const FAttentionAdmission*, MaxTinyInbox> Winners{};
	std::size_t Count = 0;
	{
		NEXUSATTENTION_CPU_SCOPE(NexusAttention_RankInbox);
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_RankTinyInbox);
		std::size_t Eligible = 0;
		for (const FAttentionAdmission& Entry : Admissions)
		{
			if (!HasResponse(Entry))
			{
				continue;
			}
			++Eligible;
			if (Capacity == 0)
			{
				continue;
			}
			if (Count == Capacity)
			{
				if (!IsInboxBefore(Entry, *Winners[Count - 1U]))
				{
					continue;
				}
				--Count;
			}
			std::size_t Position = Count;
			while (Position != 0 && IsInboxBefore(Entry, *Winners[Position - 1U]))
			{
				Winners[Position] = Winners[Position - 1U];
				--Position;
			}
			Winners[Position] = &Entry;
			++Count;
		}
		Result.InboxDropped = Eligible - Count;
	}

	NEXUSATTENTION_CPU_SCOPE(NexusAttention_AdmitAndPush);
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		QueueAdmission(*Winners[Index], Result);
	}
}

void FAttentionListenerStorage::QueueAdmission(const FAttentionAdmission& Entry, FAttentionResult& Result) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueLaneDispatch);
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
