#include "HearingFixtureHost.h"

#include "HearingListenerSnapshot.h"
#include "HearingRangeCandidates.h"
#include "Hearing/Hearing.h"

namespace Nexus::Hearing::Tests
{
void FHearingFixtureHost::QueryVectorized(
	const FHearingQueryRequest& Request, const FHearingCount SoundIndex, FHearingQueryStats& Stats) noexcept
{
	FHearingRangeCandidates Candidates;
	const std::span<const FHearingListenerBucketMember> Members = Request.Listeners.GetMembers();
	const std::span<const FHearingListener> Snapshot = Request.Listeners.GetListeners();
	for (const FHearingListenerBucket& Bucket : Request.Listeners.GetBuckets())
	{
		if (CullBucket(Request, Bucket, SoundIndex, Stats))
		{
			continue;
		}
		for (FHearingCount Index = Bucket.Begin; Index < Bucket.End; ++Index)
		{
			const FHearingCount Listener = Members[Index].Listener;
			Candidates.Positions[Candidates.Count] = Snapshot[Listener].Position;
			Candidates.Listeners[Candidates.Count] = Listener;
			++Candidates.Count;
			if (Candidates.Count == Candidates.Chunk)
			{
				FlushCandidates(Request, SoundIndex, Candidates, Stats);
			}
		}
	}
	FlushCandidates(Request, SoundIndex, Candidates, Stats);
}

void FHearingFixtureHost::FlushCandidates(const FHearingQueryRequest& Request, const FHearingCount SoundIndex,
	FHearingRangeCandidates& Candidates, FHearingQueryStats& Stats) noexcept
{
	if (Candidates.Count == 0)
	{
		return;
	}
	const std::span<const FHearingPosition> Positions(Candidates.Positions.data(), Candidates.Count);
	const EHearingStatus RequestStatus = Request.Hearing.CheckRangeBatch(
		CategoryScratch[SoundIndex], Request.Sounds[SoundIndex].Sound, Positions, Candidates.Results);
	++Stats.RangeBatchCalls;
	if (RequestStatus == EHearingStatus::Ok)
	{
		constexpr std::size_t NativeLanes = 2;
		Stats.ExactRangeChecks += Candidates.Count;
		if (FHearing::HasNativeRangeBatch())
		{
			Stats.NativeRangePositions += Candidates.Count / NativeLanes * NativeLanes;
		}
		for (std::size_t Index = 0; Index < Candidates.Count; ++Index)
		{
			RecordRangeStatus(Request, SoundIndex, Candidates.Listeners[Index], Candidates.Results[Index], Stats);
		}
	}
	else
	{
		// A generic fixture caller can configure MaxPairs below the chunk size.
		for (std::size_t Index = 0; Index < Candidates.Count; ++Index)
		{
			CheckListener(Request, SoundIndex, Candidates.Listeners[Index], Stats);
		}
	}
	Candidates.Count = 0;
}
} // namespace Nexus::Hearing::Tests
