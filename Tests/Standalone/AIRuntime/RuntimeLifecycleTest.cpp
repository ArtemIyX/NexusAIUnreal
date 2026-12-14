#include "AIRuntime/RuntimeInstance.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <array>
#include <barrier>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string_view>
#include <thread>
#include <type_traits>

namespace Nexus::AIRuntime::Tests
{
static_assert(!std::is_copy_constructible_v<FRuntimeInstance> && !std::is_move_constructible_v<FRuntimeInstance>);

[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] bool Lifecycle() noexcept
{
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	const FRuntimeOwner Empty;
	FRuntimeObservation Observation;
	if (!Check(Instance.TryObserve(Observation) == ERuntimeStatus::Ready
		&& Observation.Lifecycle == ERuntimeLifecycle::Unprepared && Observation.Generation == 0
		&& Observation.Capacity == FRuntimeCapacity{}, "new instance is observably unprepared")
		|| !Check(Instance.Start(Owner) == ERuntimeStatus::NotPrepared && Owner == Empty,
			"unprepared start preserves output")
		|| !Check(Instance.ValidateOwner(Empty) == ERuntimeStatus::StaleOwner, "empty token is invalid")
		|| !Check(Instance.Stop() == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready
			&& Instance.Reset() == ERuntimeStatus::Ready, "unprepared shutdown is repeatable"))
	{
		return false;
	}
	FRuntimeConfig Config;
	Config.MaxAgents = 2;
	Config.MaxStages = 3;
	if (!Check(Instance.Prepare(Config) == ERuntimeStatus::Ready
		&& Instance.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Config == Config
		&& Observation.Lifecycle == ERuntimeLifecycle::Prepared, "preparation publishes configuration and lifecycle")
		|| !Check(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.ValidateOwner(Owner) == ERuntimeStatus::Ready,
			"prepared instance acquires its first owner"))
	{
		return false;
	}
	const FRuntimeOwner First = Owner;
	if (!Check(Instance.Start(Owner) == ERuntimeStatus::OwnerConflict && Owner == First,
		"duplicate execution owner is rejected without changing caller token"))
	{
		return false;
	}
	FRuntimeObservation Running;
	if (!Check(Instance.TryObserve(Running) == ERuntimeStatus::Ready && Running.Generation == 1
		&& Running.Lifecycle == ERuntimeLifecycle::Running, "running state has its first epoch"))
	{
		return false;
	}
	FRuntimeConfig Invalid = Config;
	Invalid.MaxStages = 0;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Instance.Prepare(Invalid) == ERuntimeStatus::InvalidTransition
		&& Instance.Reset() == ERuntimeStatus::InvalidTransition
		&& Instance.TryObserve(Observation) == ERuntimeStatus::Ready && Observation == Running,
		"running rejects preparation and reset before changing state")
		|| !Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "rejected running changes allocate nothing")
		|| !Check(Instance.Stop() == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready
			&& Instance.ValidateOwner(First) == ERuntimeStatus::StaleOwner
			&& Instance.TryObserve(Observation) == ERuntimeStatus::Ready
			&& Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Config == Config
			&& Observation.Capacity == Running.Capacity && Observation.Generation == Running.Generation,
			"stop invalidates owner and preserves prepared storage and epoch")
		|| !Check(Instance.Start(Owner) == ERuntimeStatus::Ready && Owner != First
			&& Instance.ValidateOwner(Owner) == ERuntimeStatus::Ready
			&& Instance.ValidateOwner(First) == ERuntimeStatus::StaleOwner, "restart creates a fresh owner epoch")
		|| !Check(Instance.Stop() == ERuntimeStatus::Ready && Instance.Reset() == ERuntimeStatus::Ready
			&& Instance.TryObserve(Observation) == ERuntimeStatus::Ready
			&& Observation.Lifecycle == ERuntimeLifecycle::Unprepared && Observation.Generation == 2,
			"reset drops storage without resetting owner epochs"))
	{
		return false;
	}
	const FRuntimeOwner Second = Owner;
	return Check(Instance.Prepare(Config) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Owner != First && Owner != Second && Instance.TryObserve(Observation) == ERuntimeStatus::Ready
		&& Observation.Generation == 3 && Instance.Stop() == ERuntimeStatus::Ready, "reprepare cannot resurrect stale owners");
}

[[nodiscard]] bool Capacity() noexcept
{
	FRuntimeConfig Config;
	Config.MaxAgents = 2;
	Config.MaxStages = 3;
	FRuntimeCapacity Measured;
	if (!Check(FRuntimeInstance::Measure(Config, Measured) == ERuntimeStatus::Ready
		&& Measured.StateBytes != 0 && Measured.AgentBytes != 0 && Measured.StageBytes != 0
		&& Measured.ReservedBytes == Measured.StateBytes + Measured.AgentBytes + Measured.StageBytes
			+ Measured.EdgeBytes + Measured.PublicationBytes + Measured.SchedulerBytes + Measured.RetainedStageBytes + Measured.AdmissionBytes,
		"capacity includes one state allocation and actual slot payload storage"))
	{
		return false;
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	FRuntimeCapacity Exact;
	FRuntimeInstance Instance;
	if (!Check(FRuntimeInstance::Measure(Config, Exact) == ERuntimeStatus::Ready && Exact == Measured
		&& Instance.Prepare(Config) == ERuntimeStatus::Ready, "exact reserved byte budget is accepted"))
	{
		return false;
	}
	const FRuntimeCapacity Sentinel{11, 12, 13, 14};
	FRuntimeCapacity Untouched = Sentinel;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	--Config.MaxReservedBytes;
	if (!Check(FRuntimeInstance::Measure(Config, Untouched) == ERuntimeStatus::CapacityExceeded && Untouched == Sentinel
		&& Instance.Prepare(Config) == ERuntimeStatus::CapacityExceeded, "one-byte budget deficit preserves capacity output"))
	{
		return false;
	}
	Config.MaxReservedBytes = Measured.StateBytes - 1;
	if (!Check(FRuntimeInstance::Measure(Config, Untouched) == ERuntimeStatus::CapacityExceeded && Untouched == Sentinel,
		"budget below state size is checked before subtraction"))
	{
		return false;
	}
	Config = {};
	Config.MaxStages = 0;
	if (!Check(Instance.Prepare(Config) == ERuntimeStatus::InvalidConfiguration
		&& FRuntimeInstance::Measure(Config, Untouched) == ERuntimeStatus::InvalidConfiguration && Untouched == Sentinel,
		"zero stage capacity is invalid"))
	{
		return false;
	}
	Config = {};
	Config.MaxAgents = static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) + 1;
	if (!Check(Instance.Prepare(Config) == ERuntimeStatus::CapacityExceeded, "unrepresentable agent count is rejected"))
	{
		return false;
	}
	Config.MaxAgents = std::numeric_limits<std::uint64_t>::max();
	Config.MaxReservedBytes = std::numeric_limits<std::uint64_t>::max();
	if (!Check(FRuntimeInstance::Measure(Config, Untouched) == ERuntimeStatus::CapacityExceeded && Untouched == Sentinel,
		"overflowing agent byte product is rejected before multiplication"))
	{
		return false;
	}
	Config = {};
	Config.MaxStages = std::numeric_limits<std::uint64_t>::max();
	if (!Check(Instance.Prepare(Config) == ERuntimeStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
		"all invalid capacity checks complete before allocation"))
	{
		return false;
	}
	Config = {};
	Config.MaxAgents = 0;
	FRuntimeCapacity SpatialOnly;
	return Check(FRuntimeInstance::Measure(Config, SpatialOnly) == ERuntimeStatus::Ready && SpatialOnly.AgentBytes == 0
		&& SpatialOnly.StageBytes != 0 && Instance.Prepare(Config) == ERuntimeStatus::Ready,
		"spatial-only instances need no agent slots");
}

[[nodiscard]] bool PreparationFailures() noexcept
{
	FRuntimeConfig Initial;
	Initial.MaxAgents = 2;
	Initial.MaxStages = 3;
	FRuntimeConfig Replacement = Initial;
	Replacement.MaxAgents = 7;
	Replacement.MaxStages = 5;
	FRuntimeInstance Measurement;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Measurement.Prepare(Replacement) == ERuntimeStatus::Ready, "allocation measurement prepares real state"))
	{
		return false;
	}
	const std::size_t AllocationCount = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	if (!Check(AllocationCount >= 3, "state, prepared stage storage and scheduler allocations are measured"))
	{
		return false;
	}
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	if (!Check(Instance.Prepare(Initial) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Instance.Stop() == ERuntimeStatus::Ready, "usable prior state is prepared before failure injection"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < AllocationCount; ++Index)
	{
		FRuntimeObservation Prior;
		if (!Check(Instance.TryObserve(Prior) == ERuntimeStatus::Ready, "prior state is observable"))
		{
			return false;
		}
		ERuntimeStatus Result;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Result = Instance.Prepare(Replacement);
		}
		FRuntimeObservation Current;
		if (!Check(Result == ERuntimeStatus::AllocationFailure && Instance.TryObserve(Current) == ERuntimeStatus::Ready
			&& Current == Prior, "failure at each allocation preserves config, capacity, lifecycle and generation")
			|| !Check(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.ValidateOwner(Owner) == ERuntimeStatus::Ready
				&& Instance.Stop() == ERuntimeStatus::Ready, "previous instance remains usable after failed replacement"))
		{
			return false;
		}
	}
	FRuntimeInstance Empty;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		if (!Check(Empty.Prepare(Initial) == ERuntimeStatus::AllocationFailure, "initial state allocation can fail cleanly"))
		{
			return false;
		}
	}
	FRuntimeObservation EmptyState;
	if (!Check(Empty.TryObserve(EmptyState) == ERuntimeStatus::Ready
		&& EmptyState.Lifecycle == ERuntimeLifecycle::Unprepared && EmptyState.Capacity == FRuntimeCapacity{},
		"initial failure publishes no state")
		|| !Check(Instance.Prepare(Replacement) == ERuntimeStatus::Ready, "replacement recovers after all fault sites"))
	{
		return false;
	}
	const std::size_t ControlBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FRuntimeObservation Observed;
	bool bControlsPassed;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		bControlsPassed = Instance.Start(Owner) == ERuntimeStatus::Ready
			&& Instance.TryObserve(Observed) == ERuntimeStatus::Ready && Observed.Config == Replacement
			&& Instance.ValidateOwner(Owner) == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready
			&& Instance.Stop() == ERuntimeStatus::Ready && Instance.Reset() == ERuntimeStatus::Ready;
	}
	return Check(bControlsPassed && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == ControlBefore,
		"start, observation, validation, repeated stop and reset are allocation-free");
}

[[nodiscard]] bool OwnerIdentity() noexcept
{
	FRuntimeInstance First;
	FRuntimeInstance Second;
	FRuntimeConfig SpatialOnly;
	SpatialOnly.MaxAgents = 0;
	SpatialOnly.MaxStages = 2;
	FRuntimeOwner FirstOwner;
	FRuntimeOwner SecondOwner;
	if (!Check(First.Prepare({}) == ERuntimeStatus::Ready && Second.Prepare(SpatialOnly) == ERuntimeStatus::Ready
		&& First.Start(FirstOwner) == ERuntimeStatus::Ready && Second.Start(SecondOwner) == ERuntimeStatus::Ready,
		"two independent configurations acquire owners")
		|| !Check(FirstOwner != SecondOwner && First.ValidateOwner(SecondOwner) == ERuntimeStatus::StaleOwner
			&& Second.ValidateOwner(FirstOwner) == ERuntimeStatus::StaleOwner, "foreign instance tokens are rejected"))
	{
		return false;
	}
	FRuntimeObservation Observation;
	if (!Check(First.Stop() == ERuntimeStatus::Ready && First.Reset() == ERuntimeStatus::Ready
		&& Second.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Config == SpatialOnly
		&& Observation.Lifecycle == ERuntimeLifecycle::Running && Second.ValidateOwner(SecondOwner) == ERuntimeStatus::Ready
		&& Second.Stop() == ERuntimeStatus::Ready, "one instance teardown cannot change another instance"))
	{
		return false;
	}
	alignas(FRuntimeInstance) std::byte Storage[sizeof(FRuntimeInstance)];
	FRuntimeInstance* Prior = std::construct_at(reinterpret_cast<FRuntimeInstance*>(Storage));
	FRuntimeOwner OldOwner;
	bool bPassed = Prior->Prepare(SpatialOnly) == ERuntimeStatus::Ready && Prior->Start(OldOwner) == ERuntimeStatus::Ready
		&& Prior->Stop() == ERuntimeStatus::Ready;
	std::destroy_at(Prior);
	FRuntimeInstance* Reused = std::construct_at(reinterpret_cast<FRuntimeInstance*>(Storage));
	FRuntimeOwner NewOwner;
	bPassed &= Reused->Prepare(SpatialOnly) == ERuntimeStatus::Ready && Reused->Start(NewOwner) == ERuntimeStatus::Ready
		&& NewOwner != OldOwner && Reused->ValidateOwner(OldOwner) == ERuntimeStatus::StaleOwner
		&& Reused->ValidateOwner(NewOwner) == ERuntimeStatus::Ready && Reused->Stop() == ERuntimeStatus::Ready;
	std::destroy_at(Reused);
	return Check(bPassed, "same-address instance reconstruction cannot resurrect a prior owner's token");
}

[[nodiscard]] bool OperationGate()
{
	FRuntimeInstance Instance;
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.MaxStages = 1;
	if (!Check(Instance.Prepare(Config) == ERuntimeStatus::Ready, "concurrency fixture prepares"))
	{
		return false;
	}
	constexpr std::size_t Contenders = 8;
	std::barrier StartBarrier(static_cast<std::ptrdiff_t>(Contenders + 1));
	std::array<std::thread, Contenders> Threads;
	std::array<ERuntimeStatus, Contenders> Results;
	std::array<FRuntimeOwner, Contenders> Owners;
	for (std::size_t Index = 0; Index < Contenders; ++Index)
	{
		Threads[Index] = std::thread([&Instance, &StartBarrier, &Results, &Owners, Index]
		{
			StartBarrier.arrive_and_wait();
			Results[Index] = Instance.Start(Owners[Index]);
		});
	}
	StartBarrier.arrive_and_wait();
	for (std::thread& Thread : Threads)
	{
		Thread.join();
	}
	std::size_t Winners = 0;
	for (std::size_t Index = 0; Index < Contenders; ++Index)
	{
		if (Results[Index] == ERuntimeStatus::Ready)
		{
			++Winners;
			if (!Check(Instance.ValidateOwner(Owners[Index]) == ERuntimeStatus::Ready, "winning owner remains valid after join"))
			{
				return false;
			}
		}
		else if (!Check((Results[Index] == ERuntimeStatus::Busy || Results[Index] == ERuntimeStatus::OwnerConflict)
			&& Owners[Index] == FRuntimeOwner{}, "all losing starts reject without changing caller output"))
		{
			return false;
		}
	}
	return Check(Winners == 1 && Instance.Stop() == ERuntimeStatus::Ready, "barrier-synchronized starts admit exactly one execution owner");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "lifecycle" || Selected == "all")
	{
		bPassed &= Lifecycle();
	}
	if (Selected == "capacity" || Selected == "all")
	{
		bPassed &= Capacity();
	}
	if (Selected == "failures" || Selected == "all")
	{
		bPassed &= PreparationFailures();
	}
	if (Selected == "owners" || Selected == "all")
	{
		bPassed &= OwnerIdentity();
	}
	if (Selected == "concurrency" || Selected == "all")
	{
		bPassed &= OperationGate();
	}
	if (Selected != "all" && Selected != "lifecycle" && Selected != "capacity"
		&& Selected != "failures" && Selected != "owners" && Selected != "concurrency")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
