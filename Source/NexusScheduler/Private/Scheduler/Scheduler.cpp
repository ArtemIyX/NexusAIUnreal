#include "Scheduler/Scheduler.h"
#include "SchedulerTickPlan.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

namespace Nexus::Scheduler
{
FScheduler::FScheduler() noexcept = default;
FScheduler::~FScheduler() = default;
FScheduler::FScheduler(FScheduler&& Other) noexcept
	: FScheduler()
{
	*this = std::move(Other);
}

FScheduler& FScheduler::operator=(FScheduler&& Other) noexcept
{
	if (this != &Other)
	{
		Slices = std::move(Other.Slices);
		TickScratch = std::move(Other.TickScratch);
		Preparation = std::exchange(Other.Preparation, {});
		Backend = std::exchange(Other.Backend, ESchedulerBackend::ScalarFast);
		bUseSimdIdSort = std::exchange(Other.bUseSimdIdSort, false);
		bUseSimdCandidateSort = std::exchange(Other.bUseSimdCandidateSort, false);
		bUseSimdFilters = std::exchange(Other.bUseSimdFilters, false);
		bIsAutomaticSort = std::exchange(Other.bIsAutomaticSort, false);
		MaxRequests = std::exchange(Other.MaxRequests, 0);
		AgingWaitTicks = std::exchange(Other.AgingWaitTicks, 0);
		Degradation = std::exchange(Other.Degradation, {});
		State = std::exchange(Other.State, {});
		bIsInitialized = std::exchange(Other.bIsInitialized, false);
	}
	return *this;
}

FScheduler::FScheduler(const FScheduler& Other)
{
	if (Other.TryClone(*this) != ESchedulerStatus::Success)
	{
		std::abort();
	}
}

FScheduler& FScheduler::operator=(const FScheduler& Other)
{
	if (Other.TryClone(*this) != ESchedulerStatus::Success)
	{
		std::abort();
	}
	return *this;
}

ESchedulerBackend FScheduler::SortBackend(const std::size_t Count, const bool bIsEnabled) const noexcept
{
	// The measured AVX-512 partition gains were on large sorts. Small sorts avoid partition scratch and gathering.
	constexpr std::size_t AutoSortMinimum = 256;
	if (!bIsEnabled || (bIsAutomaticSort && Count < AutoSortMinimum))
	{
		return ESchedulerBackend::ScalarFast;
	}
	return Backend;
}

std::size_t FScheduler::FindSliceIndex(const FSchedulerSliceId SliceId) const noexcept
{
	if (Slices.empty() || SliceId < Slices.front().SliceId)
	{
		return Slices.size();
	}
	const std::size_t Offset = SliceId - Slices.front().SliceId;
	if (Offset < Slices.size() && Slices[Offset].SliceId == SliceId)
	{
		return Offset;
	}
	const auto Search =
		std::ranges::lower_bound(Slices, SliceId, {}, &FStoredSchedulerSlice::SliceId);
	if (Search == Slices.end() || Search->SliceId != SliceId)
	{
		return Slices.size();
	}
	return static_cast<std::size_t>(Search - Slices.begin());
}
}
