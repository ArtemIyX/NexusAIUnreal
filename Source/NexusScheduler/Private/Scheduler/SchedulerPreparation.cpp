#include "Scheduler/Scheduler.h"
#include "SchedulerTickPlan.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include <algorithm>
#include <array>
#include <utility>

namespace Nexus::Scheduler
{
namespace
{
template <typename T>
bool AddBuffer(std::size_t Count, std::size_t Limit, FSchedulerPreparation& Preparation) noexcept
{
	if (Count > RuntimeSupport::FBuffer<T>::max_size()
		|| Count > (Limit - Preparation.ReservedBytes) / sizeof(T))
	{
		return false;
	}
	Preparation.ReservedBytes += Count * sizeof(T);
	Preparation.AllocationCount += Count != 0;
	return true;
}
}

ESchedulerStatus FScheduler::MeasureView(const FSchedulerConfigView& Config, FSchedulerPreparation& Out) noexcept
{
	if (Config.MaxRequests > FSchedulerLimits::MaxRequests || Config.Slices.size() > FSchedulerLimits::MaxSlices)
	{
		return ESchedulerStatus::InvalidLimit;
	}
	const FSchedulerDegradationConfig& Levels = Config.Degradation;
	if (Levels.LevelCount == 0 || Levels.LevelCount > FSchedulerLimits::MaxLevels
		|| Levels.ExitPermille >= Levels.EnterPermille
		|| Levels.EnterPermille > FSchedulerDegradationConfig::PermilleScale || Levels.RecoveryTicks == 0)
	{
		return ESchedulerStatus::InvalidDegradation;
	}
	for (std::size_t Index = 0; Index < Config.Slices.size(); ++Index)
	{
		const FSchedulerSliceView& Slice = Config.Slices[Index];
		if (Slice.BasePeriodTicks == 0)
		{
			return ESchedulerStatus::InvalidSlice;
		}
		if (Slice.OptionalPolicies.size() != Levels.LevelCount
			|| !Slice.OptionalPolicies.front().bIsEnabled
			|| Slice.OptionalPolicies.front().PeriodTicks != Slice.BasePeriodTicks)
		{
			return ESchedulerStatus::InvalidSlicePolicy;
		}
		for (const FSchedulerOptionalPolicy& Policy : Slice.OptionalPolicies)
		{
			if (Policy.PeriodTicks == 0)
			{
				return ESchedulerStatus::InvalidSlicePolicy;
			}
		}
		for (std::size_t Previous = 0; Previous < Index; ++Previous)
		{
			if (Config.Slices[Previous].SliceId == Slice.SliceId)
			{
				return ESchedulerStatus::DuplicateSlice;
			}
		}
	}
	if (!IsBackendAvailable(Config.Backend))
	{
		return ESchedulerStatus::UnsupportedBackend;
	}
	FSchedulerPreparation Candidate{sizeof(FSchedulerTickPlan), 1};
	if (Candidate.ReservedBytes > Config.MaxReservedBytes)
	{
		return ESchedulerStatus::CapacityExceeded;
	}
	const std::size_t N = Config.MaxRequests;
	const std::size_t S = Config.Slices.size();
	const std::size_t Limit = Config.MaxReservedBytes;
	if (!AddBuffer<FStoredSchedulerSlice>(S, Limit, Candidate)
		|| !AddBuffer<FSchedulerCandidate>(N, Limit, Candidate)
		|| !AddBuffer<FSchedulerCandidate>(N, Limit, Candidate)
		|| !AddBuffer<FSchedulerIdOrder>(N, Limit, Candidate)
		|| !AddBuffer<FSchedulerIdOrder>(N, Limit, Candidate)
		|| N > RuntimeSupport::FBuffer<FSchedulerCount>::max_size() / 2
		|| !AddBuffer<FSchedulerCount>(N * 2, Limit, Candidate)
		|| !AddBuffer<std::uint16_t>(N, Limit, Candidate)
		|| !AddBuffer<FSchedulerSliceTick>(S, Limit, Candidate)
		|| !AddBuffer<FSchedulerDecision>(N, Limit, Candidate)
		|| !AddBuffer<FSchedulerSliceSummary>(S, Limit, Candidate))
	{
		return ESchedulerStatus::CapacityExceeded;
	}
	Out = Candidate;
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::Initialize(const FSchedulerConfig& Config)
{
	if (Config.Slices.size() > FSchedulerLimits::MaxSlices)
	{
		return ESchedulerStatus::InvalidLimit;
	}
	std::array<FSchedulerSliceView, FSchedulerLimits::MaxSlices> Views{};
	for (std::size_t Index = 0; Index < Config.Slices.size(); ++Index)
	{
		const FSchedulerSliceDefinition& Slice = Config.Slices[Index];
		Views[Index] = {Slice.SliceId, Slice.BasePeriodTicks, Slice.bIsProtected, Slice.OptionalPolicies};
	}
	FSchedulerConfigView View{std::span{Views}.first(Config.Slices.size()), Config.MaxRequests, Config.AgingWaitTicks,
		Config.Degradation, Config.Backend, Config.bUseSimdIdSort, Config.bUseSimdCandidateSort, Config.bUseSimdFilters};
	return InitializeView(View);
}

ESchedulerStatus FScheduler::InitializeView(const FSchedulerConfigView& Config) noexcept
{
	FSchedulerPreparation Measured;
	const ESchedulerStatus Status = MeasureView(Config, Measured);
	if (Status != ESchedulerStatus::Success)
	{
		return Status;
	}
	FScheduler Candidate;
	Candidate.TickScratch = RuntimeSupport::TryMakeUnique<FSchedulerTickPlan>();
	if (!Candidate.TickScratch)
	{
		return ESchedulerStatus::AllocationFailure;
	}
	FSchedulerTickPlan& Plan = *Candidate.TickScratch;
	const std::size_t N = Config.MaxRequests;
	const std::size_t S = Config.Slices.size();
	if (!Candidate.Slices.TryResize(S)
		|| !Plan.Candidates.TryReserve(N) || !Plan.RankScratch.TryReserve(N)
		|| !Plan.WorkOrder.TryReserve(N) || !Plan.IdSortScratch.TryReserve(N)
		|| !Plan.DenseWorkOrder.TryReserve(N * 2) || !Plan.RequestSlices.TryReserve(N)
		|| !Plan.SliceFacts.TryReserve(S) || !Plan.Decisions.TryReserve(N) || !Plan.SliceSummaries.TryReserve(S))
	{
		return ESchedulerStatus::AllocationFailure;
	}
	for (std::size_t Index = 0; Index < S; ++Index)
	{
		const FSchedulerSliceView& Source = Config.Slices[Index];
		FStoredSchedulerSlice& Destination = Candidate.Slices[Index];
		Destination.SliceId = Source.SliceId;
		Destination.BasePeriodTicks = Source.BasePeriodTicks;
		Destination.bIsProtected = Source.bIsProtected;
		std::ranges::copy(Source.OptionalPolicies, Destination.OptionalPolicies.begin());
	}
	std::ranges::sort(Candidate.Slices, {}, &FStoredSchedulerSlice::SliceId);
	const bool bIsAutoBackend = Config.Backend == ESchedulerBackend::Auto;
	const bool bHasExplicitSorts = Config.bUseSimdIdSort || Config.bUseSimdCandidateSort;
	Candidate.Backend = Config.Backend;
	if (bIsAutoBackend)
	{
		Candidate.Backend = ESchedulerBackend::ScalarFast;
		if (IsBackendAvailable(ESchedulerBackend::AVX512))
		{
			Candidate.Backend = ESchedulerBackend::AVX512;
		}
		else if (bHasExplicitSorts && IsBackendAvailable(ESchedulerBackend::AVX2))
		{
			Candidate.Backend = ESchedulerBackend::AVX2;
		}
	}
	Candidate.bIsAutomaticSort = bIsAutoBackend && !bHasExplicitSorts;
	Candidate.bUseSimdIdSort = Candidate.bIsAutomaticSort || Config.bUseSimdIdSort;
	Candidate.bUseSimdCandidateSort = Candidate.bIsAutomaticSort || Config.bUseSimdCandidateSort;
	Candidate.bUseSimdFilters = !bIsAutoBackend && Config.bUseSimdFilters;
	Candidate.MaxRequests = Config.MaxRequests;
	Candidate.AgingWaitTicks = Config.AgingWaitTicks;
	Candidate.Degradation = Config.Degradation;
	Candidate.Preparation = Measured;
	Candidate.bIsInitialized = true;
	*this = std::move(Candidate);
	return ESchedulerStatus::Success;
}

ESchedulerStatus FScheduler::TryClone(FScheduler& Out) const noexcept
{
	if (this == &Out)
	{
		return ESchedulerStatus::Success;
	}
	FScheduler Candidate;
	if (bIsInitialized)
	{
		std::array<FSchedulerSliceView, FSchedulerLimits::MaxSlices> Views{};
		for (std::size_t Index = 0; Index < Slices.size(); ++Index)
		{
			const FStoredSchedulerSlice& Slice = Slices[Index];
			Views[Index] = {Slice.SliceId, Slice.BasePeriodTicks, Slice.bIsProtected,
				std::span{Slice.OptionalPolicies}.first(Degradation.LevelCount)};
		}
		FSchedulerConfigView View{std::span{Views}.first(Slices.size()), MaxRequests, AgingWaitTicks, Degradation,
			Backend, bUseSimdIdSort, bUseSimdCandidateSort, bUseSimdFilters};
		const ESchedulerStatus Status = Candidate.InitializeView(View);
		if (Status != ESchedulerStatus::Success)
		{
			return Status;
		}
		Candidate.bIsAutomaticSort = bIsAutomaticSort;
		Candidate.State = State;
	}
	Out = std::move(Candidate);
	return ESchedulerStatus::Success;
}
}
