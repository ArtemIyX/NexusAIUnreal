#include "Scheduler/Scheduler.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/SchedulerLimits.h"

#include <algorithm>
#include <utility>

namespace Nexus::Scheduler
{
FScheduler::FScheduler() noexcept = default;
FScheduler::~FScheduler() = default;
FScheduler::FScheduler(FScheduler&& Other) noexcept = default;
FScheduler& FScheduler::operator=(FScheduler&& Other) noexcept = default;

FScheduler::FScheduler(const FScheduler& Other)
	: Slices(Other.Slices)
	, Backend(Other.Backend)
	, bUseSimdIdSort(Other.bUseSimdIdSort)
	, bUseSimdCandidateSort(Other.bUseSimdCandidateSort)
	, bUseSimdFilters(Other.bUseSimdFilters)
	, bIsAutomaticSort(Other.bIsAutomaticSort)
	, MaxRequests(Other.MaxRequests)
	, AgingWaitTicks(Other.AgingWaitTicks)
	, Degradation(Other.Degradation)
	, State(Other.State)
	, bIsInitialized(Other.bIsInitialized)
{
}

FScheduler& FScheduler::operator=(const FScheduler& Other)
{
	if (this != &Other)
	{
		FScheduler Copy(Other);
		*this = std::move(Copy);
	}
	return *this;
}

bool FScheduler::SortBySliceId(const FSchedulerSliceDefinition& First, const FSchedulerSliceDefinition& Second) noexcept
{
	return First.SliceId < Second.SliceId;
}

bool FScheduler::IsPolicyValid(const FSchedulerSliceDefinition& Slice, const FSchedulerLevel LevelCount) noexcept
{
	if (Slice.OptionalPolicies.size() != LevelCount)
	{
		return false;
	}
	const FSchedulerOptionalPolicy& First = Slice.OptionalPolicies.front();
	if (!First.bIsEnabled || First.PeriodTicks != Slice.BasePeriodTicks)
	{
		return false;
	}
	for (const FSchedulerOptionalPolicy& Policy : Slice.OptionalPolicies)
	{
		if (Policy.PeriodTicks == 0)
		{
			return false;
		}
	}
	return true;
}

ESchedulerStatus FScheduler::ValidateConfig(const FSchedulerConfig& Config) noexcept
{
	if (Config.MaxRequests > FSchedulerLimits::MaxRequests || Config.Slices.size() > FSchedulerLimits::MaxSlices)
	{
		return ESchedulerStatus::InvalidLimit;
	}
	const FSchedulerDegradationConfig& Degradation = Config.Degradation;
	if (Degradation.LevelCount == 0 || Degradation.LevelCount > FSchedulerLimits::MaxLevels
		|| Degradation.ExitPermille >= Degradation.EnterPermille
		|| Degradation.EnterPermille > FSchedulerDegradationConfig::PermilleScale || Degradation.RecoveryTicks == 0)
	{
		return ESchedulerStatus::InvalidDegradation;
	}
	for (const FSchedulerSliceDefinition& Slice : Config.Slices)
	{
		if (Slice.BasePeriodTicks == 0)
		{
			return ESchedulerStatus::InvalidSlice;
		}
		if (!FScheduler::IsPolicyValid(Slice, Degradation.LevelCount))
		{
			return ESchedulerStatus::InvalidSlicePolicy;
		}
	}
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::Initialize(const FSchedulerConfig& Config)
{
	const ESchedulerStatus Status = FScheduler::ValidateConfig(Config);
	if (Status != ESchedulerStatus::Success)
	{
		return Status;
	}

	std::vector<FSchedulerSliceDefinition> Candidate;
	Candidate.reserve(Config.Slices.size());
	for (const FSchedulerSliceDefinition& Slice : Config.Slices)
	{
		Candidate.push_back(Slice);
	}
	std::ranges::sort(Candidate, FScheduler::SortBySliceId);
	for (std::size_t Index = 1; Index < Candidate.size(); ++Index)
	{
		if (Candidate[Index - 1].SliceId == Candidate[Index].SliceId)
		{
			return ESchedulerStatus::DuplicateSlice;
		}
	}

	if (!IsBackendAvailable(Config.Backend))
	{
		return ESchedulerStatus::UnsupportedBackend;
	}

	const bool bIsAutoBackend = Config.Backend == ESchedulerBackend::Auto;
	const bool bHasExplicitSorts = Config.bUseSimdIdSort || Config.bUseSimdCandidateSort;
	ESchedulerBackend Selected = Config.Backend;
	if (bIsAutoBackend)
	{
		Selected = ESchedulerBackend::ScalarFast;
		if (IsBackendAvailable(ESchedulerBackend::AVX512))
		{
			Selected = ESchedulerBackend::AVX512;
		}
		else if (bHasExplicitSorts && IsBackendAvailable(ESchedulerBackend::AVX2))
		{
			Selected = ESchedulerBackend::AVX2;
		}
	}
	Slices = std::move(Candidate);
	Backend = Selected;
	bIsAutomaticSort = bIsAutoBackend && !bHasExplicitSorts;
	bUseSimdIdSort = bIsAutomaticSort || Config.bUseSimdIdSort;
	bUseSimdCandidateSort = bIsAutomaticSort || Config.bUseSimdCandidateSort;
	bUseSimdFilters = !bIsAutoBackend && Config.bUseSimdFilters;
	MaxRequests = Config.MaxRequests;
	AgingWaitTicks = Config.AgingWaitTicks;
	Degradation = Config.Degradation;
	State = {};
	TickScratch.reset();
	bIsInitialized = true;
	return ESchedulerStatus::Success;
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
	const std::vector<FSchedulerSliceDefinition>::const_iterator Search =
		std::ranges::lower_bound(Slices, SliceId, {}, &FSchedulerSliceDefinition::SliceId);
	if (Search == Slices.end() || Search->SliceId != SliceId)
	{
		return Slices.size();
	}
	return static_cast<std::size_t>(Search - Slices.begin());
}
}
