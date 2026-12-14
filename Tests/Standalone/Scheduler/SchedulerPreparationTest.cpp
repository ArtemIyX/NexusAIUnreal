#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace
{
thread_local std::size_t NewAttempts = 0;
void* Allocate(std::size_t Bytes)
{
	++NewAttempts;
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (Memory == nullptr)
	{
		std::abort();
	}
	return Memory;
}
}
void* operator new(std::size_t Bytes) { return Allocate(Bytes); }
void* operator new[](std::size_t Bytes) { return Allocate(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment)
{
	++NewAttempts;
#if defined(_MSC_VER)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, static_cast<std::size_t>(Alignment));
#else
	const std::size_t Align = static_cast<std::size_t>(Alignment);
	void* Memory = std::aligned_alloc(Align, ((Bytes == 0 ? 1 : Bytes) + Align - 1) / Align * Align);
#endif
	if (Memory == nullptr)
	{
		std::abort();
	}
	return Memory;
}
void* operator new[](std::size_t Bytes, std::align_val_t Alignment) { return ::operator new(Bytes, Alignment); }
void operator delete(void* Memory, std::align_val_t) noexcept
{
#if defined(_MSC_VER)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}
void operator delete[](void* Memory, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete(void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete[](void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }

namespace Nexus::Scheduler::Tests
{
using RuntimeSupport::FFallibleAllocation;
using RuntimeSupport::FAllocationFailureScope;
constexpr std::size_t Count = 521;

bool Equal(const FSchedulerDecision& A, const FSchedulerDecision& B)
{
	return A.WorkId == B.WorkId && A.Disposition == B.Disposition
		&& A.FirstEligibleTick == B.FirstEligibleTick && A.RunOrdinal == B.RunOrdinal;
}

bool Run(ESchedulerBackend Backend)
{
	const std::array<FSchedulerOptionalPolicy, 2> Policies{{{true, 1}, {false, 2}}};
	const std::array<FSchedulerSliceView, 1> Slices{{{7, 1, false, Policies}}};
	FSchedulerConfigView Config{Slices, Count};
	Config.Backend = Backend;
	Config.bUseSimdIdSort = Backend == ESchedulerBackend::AVX2 || Backend == ESchedulerBackend::AVX512;
	Config.bUseSimdCandidateSort = Config.bUseSimdIdSort;
	Config.Degradation.LevelCount = 2;
	FSchedulerPreparation Measured{123, 456};
	const std::size_t MeasureAttempts = FFallibleAllocation::AllocationAttempts();
	if (FScheduler::MeasureView(Config, Measured) != ESchedulerStatus::Success
		|| Measured.AllocationCount != 11 || FFallibleAllocation::AllocationAttempts() != MeasureAttempts)
	{
		return false;
	}
	FScheduler Scheduler;
	const std::size_t PrepareAttempts = FFallibleAllocation::AllocationAttempts();
	if (Scheduler.InitializeView(Config) != ESchedulerStatus::Success
		|| FFallibleAllocation::AllocationAttempts() - PrepareAttempts != Measured.AllocationCount
		|| Scheduler.ReadPreparation().ReservedBytes != Measured.ReservedBytes)
	{
		return false;
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	if (Scheduler.InitializeView(Config) != ESchedulerStatus::Success)
	{
		return false;
	}
	--Config.MaxReservedBytes;
	const std::size_t Before = FFallibleAllocation::AllocationAttempts();
	FSchedulerPreparation Untouched{123, 456};
	if (FScheduler::MeasureView(Config, Untouched) != ESchedulerStatus::CapacityExceeded
		|| Untouched.ReservedBytes != 123 || Untouched.AllocationCount != 456
		|| Scheduler.InitializeView(Config) != ESchedulerStatus::CapacityExceeded
		|| FFallibleAllocation::AllocationAttempts() != Before)
	{
		return false;
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	std::array<FSchedulerRequest, Count> Requests{};
	std::array<FSchedulerDecision, Count> Decisions{};
	std::array<FSchedulerDecision, Count> OtherDecisions{};
	std::array<FSchedulerSliceSummary, 1> Summaries{};
	std::array<FSchedulerSliceSummary, 1> OtherSummaries{};
	const std::array<FSchedulerSliceBudget, 1> Budgets{{{7, 1000}}};
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Requests[Index].WorkId = Index + 1;
		Requests[Index].SliceId = 7;
		Requests[Index].OwnerId = Index;
		Requests[Index].GlobalCost = 1;
		Requests[Index].SliceCost = 1;
	}
	FSchedulerTickInput Input{0, Requests, {1000, Budgets}};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	if (Scheduler.PlanTick(Input, Output).Status != ESchedulerStatus::Success
		|| Scheduler.ReadState().LastSuccessfulTick != 0)
	{
		return false;
	}
	for (std::size_t FailureIndex = 0; FailureIndex < Measured.AllocationCount; ++FailureIndex)
	{
		const FSchedulerState Saved = Scheduler.ReadState();
		{
			const FAllocationFailureScope Failure(FailureIndex);
			if (Scheduler.InitializeView(Config) != ESchedulerStatus::AllocationFailure)
			{
				return false;
			}
		}
		if (Scheduler.ReadState().LastSuccessfulTick != Saved.LastSuccessfulTick
			|| Decisions[0].WorkId != 1)
		{
			return false;
		}
		++Input.Tick;
		if (Scheduler.PlanTick(Input, Output).Status != ESchedulerStatus::Success)
		{
			return false;
		}
		FScheduler Clone;
		if (Clone.InitializeView(Config) != ESchedulerStatus::Success)
		{
			return false;
		}
		const auto CloneBefore = Clone.ReadState().LastSuccessfulTick;
		{
			const FAllocationFailureScope Failure(FailureIndex);
			if (Scheduler.TryClone(Clone) != ESchedulerStatus::AllocationFailure
				|| Clone.ReadState().LastSuccessfulTick != CloneBefore)
			{
				return false;
			}
		}
	}
	FScheduler Clone;
	if (Scheduler.TryClone(Clone) != ESchedulerStatus::Success)
	{
		return false;
	}
	const std::array<FSchedulerSliceDefinition, 1> LegacySlices{{{7, 1, false, {Policies.begin(), Policies.end()}}}};
	FSchedulerConfig LegacyConfig{LegacySlices, Count};
	LegacyConfig.Backend = Backend;
	LegacyConfig.bUseSimdIdSort = Config.bUseSimdIdSort;
	LegacyConfig.bUseSimdCandidateSort = Config.bUseSimdCandidateSort;
	LegacyConfig.Degradation = Config.Degradation;
	FScheduler Legacy;
	if (Legacy.Initialize(LegacyConfig) != ESchedulerStatus::Success)
	{
		return false;
	}
	// Calibrate the global allocation probe before checking prepared execution.
	const std::size_t Calibration = NewAttempts;
	void* Probe = ::operator new(17);
	::operator delete(Probe);
	void* AlignedProbe = ::operator new(64, std::align_val_t{64});
	::operator delete(AlignedProbe, std::align_val_t{64});
	if (NewAttempts != Calibration + 2)
	{
		return false;
	}
	const std::size_t NewBefore = NewAttempts;
	const std::size_t AttemptsBefore = FFallibleAllocation::AllocationAttempts();
	for (unsigned Iteration = 0; Iteration < 24; ++Iteration)
	{
		++Input.Tick;
		const std::size_t Active = Iteration % 2 == 0 ? Count : 11;
		Input.Requests = std::span{Requests}.first(Active);
		for (std::size_t Index = 0; Index < Active; ++Index)
		{
			const std::size_t Ordered = Iteration % 3 == 0 ? Index : Active - Index - 1;
			Requests[Index].WorkId = Iteration % 3 == 2
				? (std::numeric_limits<FSchedulerWorkId>::max)() - Ordered * 1000000007ULL : Ordered + 1;
			Requests[Index].BasePriority = static_cast<std::int32_t>(Index % 17);
			Requests[Index].FirstEligibleTick = Index % 3 == 0 ? std::optional<FSchedulerTick>{0} : std::nullopt;
		}
		const auto Result = Scheduler.PlanTick(Input, Output);
		const auto CloneResult = Clone.PlanTick(Input, {OtherDecisions, OtherSummaries});
		if (Result.Status != ESchedulerStatus::Success || CloneResult.Status != Result.Status
			|| Result.RunCount != CloneResult.RunCount)
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Active; ++Index)
		{
			if (!Equal(Decisions[Index], OtherDecisions[Index]))
			{
				return false;
			}
		}
		if (Legacy.PlanTick(Input, {OtherDecisions, OtherSummaries}).Status != ESchedulerStatus::Success)
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Active; ++Index)
		{
			if (!Equal(Decisions[Index], OtherDecisions[Index]))
			{
				return false;
			}
		}
		if (Scheduler.TryClone(Scheduler) != ESchedulerStatus::Success)
		{
			return false;
		}
	}
	if (NewAttempts != NewBefore || FFallibleAllocation::AllocationAttempts() != AttemptsBefore)
	{
		return false;
	}
	FScheduler Empty;
	FSchedulerConfigView EmptyConfig{};
	if (Empty.InitializeView(EmptyConfig) != ESchedulerStatus::Success
		|| Empty.ReadPreparation().AllocationCount != 1
		|| Empty.PlanTick({}, {}).Status != ESchedulerStatus::Success)
	{
		return false;
	}
	FSchedulerConfigView Invalid = Config;
	Invalid.MaxRequests = FSchedulerLimits::MaxRequests + 1;
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::InvalidLimit)
	{
		return false;
	}
	Invalid = Config;
	Invalid.MaxRequests = FSchedulerLimits::MaxRequests;
	Invalid.MaxReservedBytes = (std::numeric_limits<std::size_t>::max)();
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::Success)
	{
		return false;
	}
	std::array<FSchedulerSliceView, FSchedulerLimits::MaxSlices> MaximumSlices{};
	for (std::size_t Index = 0; Index < MaximumSlices.size(); ++Index)
	{
		MaximumSlices[Index] = {static_cast<FSchedulerSliceId>(Index), 1, false, Policies};
	}
	Invalid.Slices = MaximumSlices;
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::Success
		|| Empty.InitializeView(Invalid) != ESchedulerStatus::Success)
	{
		return false;
	}
	MaximumSlices.back().SliceId = MaximumSlices.front().SliceId;
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::DuplicateSlice)
	{
		return false;
	}
	MaximumSlices.back().SliceId = FSchedulerLimits::MaxSlices - 1;
	MaximumSlices.back().OptionalPolicies = {};
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::InvalidSlicePolicy)
	{
		return false;
	}
	Invalid = Config;
	Invalid.Backend = static_cast<ESchedulerBackend>(255);
	if (FScheduler::MeasureView(Invalid, Untouched) != ESchedulerStatus::UnsupportedBackend)
	{
		return false;
	}
	++Input.Tick;
	Input.Requests = {};
	const auto CloneTick = Clone.ReadState().LastSuccessfulTick;
	return Scheduler.PlanTick(Input, Output).Status == ESchedulerStatus::Success
		&& Clone.ReadState().LastSuccessfulTick == CloneTick;
}
}

namespace Nexus::Scheduler::Tests
{
bool MovePaths()
{
	const std::array<FSchedulerOptionalPolicy, 1> Policies{{{true, 1}}};
	const std::array<FSchedulerSliceView, 1> Slices{{{7, 1, false, Policies}}};
	const FSchedulerConfigView Config{Slices, 1};
	const std::array<FSchedulerSliceBudget, 1> Budgets{{{7, 1}}};
	FSchedulerRequest Request{};
	Request.WorkId = 99;
	Request.SliceId = 7;
	Request.GlobalCost = 1;
	Request.SliceCost = 1;
	FSchedulerDecision Decision{};
	FSchedulerSliceSummary Summary{};
	const FSchedulerTickOutput Output{{&Decision, 1}, {&Summary, 1}};
	FSchedulerTickInput Input{5, {&Request, 1}, {1, Budgets}};
	FScheduler Source;
	if (Source.InitializeView(Config) != ESchedulerStatus::Success
		|| Source.PlanTick(Input, Output).Status != ESchedulerStatus::Success)
	{
		return false;
	}
	const FSchedulerPreparation Prepared = Source.ReadPreparation();
	const auto Backend = Source.ReadBackend();
	const auto CheckMovedSource = [&](FScheduler& MovedSource)
	{
		Decision.WorkId = 123;
		Summary.SliceId = 456;
		if (MovedSource.IsInitialized() || MovedSource.ReadState().LastSuccessfulTick
			|| MovedSource.ReadPreparation().ReservedBytes != 0
			|| MovedSource.ReadPreparation().AllocationCount != 0
			|| MovedSource.PlanTick(Input, Output).Status != ESchedulerStatus::Uninitialized
			|| Decision.WorkId != 123 || Summary.SliceId != 456)
		{
			return false;
		}
		return MovedSource.InitializeView(Config) == ESchedulerStatus::Success
			&& MovedSource.PlanTick(Input, Output).Status == ESchedulerStatus::Success;
	};
	const std::size_t BeforeConstruction = FFallibleAllocation::AllocationAttempts();
	const std::size_t NewBeforeConstruction = NewAttempts;
	FScheduler Constructed(std::move(Source));
	if (FFallibleAllocation::AllocationAttempts() != BeforeConstruction || NewAttempts != NewBeforeConstruction
		|| Constructed.ReadState().LastSuccessfulTick != 5 || Constructed.ReadBackend() != Backend
		|| Constructed.ReadPreparation().ReservedBytes != Prepared.ReservedBytes || !CheckMovedSource(Source))
	{
		return false;
	}
	++Input.Tick;
	if (Constructed.PlanTick(Input, Output).Status != ESchedulerStatus::Success)
	{
		return false;
	}
	const std::size_t BeforeAssignment = FFallibleAllocation::AllocationAttempts();
	const std::size_t NewBeforeAssignment = NewAttempts;
	Source = std::move(Constructed);
	Source = std::move(Source);
	if (FFallibleAllocation::AllocationAttempts() != BeforeAssignment || NewAttempts != NewBeforeAssignment
		|| Source.ReadState().LastSuccessfulTick != Input.Tick || Source.ReadBackend() != Backend
		|| Source.ReadPreparation().ReservedBytes != Prepared.ReservedBytes || !CheckMovedSource(Constructed))
	{
		return false;
	}
	++Input.Tick;
	return Source.PlanTick(Input, Output).Status == ESchedulerStatus::Success;
}
}

int main()
{
	using namespace Nexus::Scheduler;
	using namespace Nexus::Scheduler::Tests;
	for (ESchedulerBackend Backend : {ESchedulerBackend::ScalarFast, ESchedulerBackend::Auto,
		ESchedulerBackend::AVX2, ESchedulerBackend::AVX512})
	{
		if (FScheduler::IsBackendAvailable(Backend) && !Run(Backend))
		{
			std::fprintf(stderr, "Scheduler preparation failed for backend %u\n", static_cast<unsigned>(Backend));
			return 1;
		}
	}
	return MovePaths() ? 0 : 1;
}
