#include "HearingReadyQueue.h"

#include "HearingListenerSnapshot.h"

#include <algorithm>
#include <limits>

namespace Nexus::Hearing::Tests
{
void FHearingReadyQueue::Prepare(const FHearingCount InCapacity)
{
	Pending.reserve(InCapacity);
	Pending.clear();
	Capacity = InCapacity;
	OverflowGroups = 0;
}

bool FHearingReadyQueue::IsEarlier(const FHearingArrival& Left, const FHearingArrival& Right) noexcept
{
	if (Left.Result.ArrivalUs != Right.Result.ArrivalUs)
	{
		return Left.Result.ArrivalUs < Right.Result.ArrivalUs;
	}
	return Left.Key < Right.Key;
}

EHearingFixtureStatus FHearingReadyQueue::Push(
	const std::span<const FHearingWork> Work, const std::span<const FHearingPropagationResult> Results) noexcept
{
	if (Results.size() != Work.size())
	{
		return EHearingFixtureStatus::InvalidInput;
	}
	std::size_t Count = 0;
	for (const FHearingPropagationResult& Result : Results)
	{
		Count += Result.Status == EHearingStatus::Ok ? 1U : 0U;
	}
	if (Count > Capacity - Pending.size())
	{
		if (OverflowGroups != (std::numeric_limits<std::uint64_t>::max)())
		{
			++OverflowGroups;
		}
		return EHearingFixtureStatus::QueueCap;
	}
	for (std::size_t Index = 0; Index < Results.size(); ++Index)
	{
		if (Results[Index].Status == EHearingStatus::Ok)
		{
			Pending.push_back({Work[Index].Key, Results[Index]});
		}
	}
	std::sort(Pending.begin(), Pending.end(), IsEarlier);
	return EHearingFixtureStatus::Ok;
}

EHearingFixtureStatus FHearingReadyQueue::Release(const FHearingTimeUs Now, const FHearingListenerSnapshot& Current,
	const std::span<FHearingArrival> Output, FHearingArrivalStats& Stats) noexcept
{
	Stats = {};
	std::size_t Ready = 0;
	std::size_t Live = 0;
	while (Ready < Pending.size() && Pending[Ready].Result.ArrivalUs <= Now)
	{
		Live += Current.IsCurrent(Pending[Ready].Key.Listener) ? 1U : 0U;
		++Ready;
	}
	if (Live > Output.size())
	{
		return EHearingFixtureStatus::OutputTooSmall;
	}
	for (std::size_t Index = 0; Index < Ready; ++Index)
	{
		if (Current.IsCurrent(Pending[Index].Key.Listener))
		{
			Output[Stats.Released] = Pending[Index];
			++Stats.Released;
		}
	}
	Pending.erase(Pending.begin(), Pending.begin() + static_cast<std::ptrdiff_t>(Ready));
	Stats.Stale = Ready - Live;
	return EHearingFixtureStatus::Ok;
}
} // namespace Nexus::Hearing::Tests
