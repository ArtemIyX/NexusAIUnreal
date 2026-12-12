#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
std::atomic_uint64_t NextInstanceIdentity{1};

[[nodiscard]] std::uint64_t AcquireInstanceIdentity() noexcept
{
	std::uint64_t Candidate = NextInstanceIdentity.load(std::memory_order_relaxed);
	while (Candidate != std::numeric_limits<std::uint64_t>::max())
	{
		if (NextInstanceIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

class FInstanceOperation
{
public:
	explicit FInstanceOperation(std::atomic_flag& InOperation) noexcept
		: Operation(InOperation), bAcquired(!Operation.test_and_set(std::memory_order_acquire))
	{
	}

	~FInstanceOperation()
	{
		if (bAcquired)
		{
			Operation.clear(std::memory_order_release);
		}
	}

	[[nodiscard]] bool IsAcquired() const noexcept { return bAcquired; }

private:
	std::atomic_flag& Operation;
	bool bAcquired;
};
}

FRuntimeInstance::FRuntimeInstance() noexcept : Identity(AcquireInstanceIdentity()) {}
FRuntimeInstance::~FRuntimeInstance() noexcept = default;

ERuntimeStatus FRuntimeInstance::Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out) noexcept
{
	if (Config.MaxStages == 0 || FRuntimeClock::ValidateConfiguration(Config.RateNumerator, Config.RateDenominator,
		Config.MaxCatchUpSteps) != ERuntimeStatus::Ready)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	constexpr std::uint64_t MaxCount = std::numeric_limits<std::uint32_t>::max();
	constexpr std::uint64_t MaxBytes = std::numeric_limits<std::ptrdiff_t>::max();
	if (Config.MaxAgents > MaxCount || Config.MaxStages > MaxCount
		|| Config.MaxAgents > MaxBytes / sizeof(FInstanceAgentSlot)
		|| Config.MaxStages > MaxBytes / sizeof(FInstanceStageSlot))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FRuntimeCapacity Candidate;
	Candidate.StateBytes = sizeof(FInstanceState);
	const std::uint64_t Budget = (std::min)(Config.MaxReservedBytes, MaxBytes);
	if (Candidate.StateBytes > Budget || Config.MaxAgents > (Budget - Candidate.StateBytes) / sizeof(FInstanceAgentSlot))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Candidate.AgentBytes = Config.MaxAgents * sizeof(FInstanceAgentSlot);
	const std::uint64_t Remaining = Budget - Candidate.StateBytes - Candidate.AgentBytes;
	if (Config.MaxStages > Remaining / sizeof(FInstanceStageSlot))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Candidate.StageBytes = Config.MaxStages * sizeof(FInstanceStageSlot);
	Candidate.ReservedBytes = Candidate.StateBytes + Candidate.AgentBytes + Candidate.StageBytes;
	Out = Candidate;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Prepare(const FRuntimeConfig& Config) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	if (Identity == 0)
	{
		return ERuntimeStatus::GenerationExhausted;
	}
	FRuntimeCapacity Capacity;
	const ERuntimeStatus Measured = Measure(Config, Capacity);
	if (Measured != ERuntimeStatus::Ready)
	{
		return Measured;
	}
	RuntimeSupport::TUnique<FInstanceState> Candidate = RuntimeSupport::TryMakeUnique<FInstanceState>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Candidate->Config = Config;
	Candidate->Capacity = Capacity;
	const ERuntimeStatus ClockReady = Candidate->Clock.Prepare(Config.RateNumerator, Config.RateDenominator, Config.MaxCatchUpSteps);
	if (ClockReady != ERuntimeStatus::Ready)
	{
		return ClockReady;
	}
	if ((Config.MaxAgents != 0 && !Candidate->Agents.TryResize(static_cast<std::size_t>(Config.MaxAgents)))
		|| !Candidate->Stages.TryResize(static_cast<std::size_t>(Config.MaxStages)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	State.swap(Candidate);
	Lifecycle = ERuntimeLifecycle::Prepared;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Start(FRuntimeOwner& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!State)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::OwnerConflict;
	}
	if (Identity == 0 || Epoch == std::numeric_limits<std::uint64_t>::max())
	{
		return ERuntimeStatus::GenerationExhausted;
	}
	++Epoch;
	Lifecycle = ERuntimeLifecycle::Running;
	Out = FRuntimeOwner(Identity, Epoch);
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::ValidateOwner(FRuntimeOwner Owner) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? ERuntimeStatus::Ready : ERuntimeStatus::StaleOwner;
}

bool FRuntimeInstance::HasOwner(FRuntimeOwner Owner) const noexcept
{
	return Lifecycle == ERuntimeLifecycle::Running && Owner.Instance == Identity && Owner.Epoch == Epoch;
}

ERuntimeStatus FRuntimeInstance::Advance(FRuntimeOwner Owner, double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.Advance(DeltaSeconds, Out) : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.StepTicks(Count, Out) : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::Pause(FRuntimeOwner Owner) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.Pause() : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::Resume(FRuntimeOwner Owner) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	return HasOwner(Owner) ? State->Clock.Resume() : ERuntimeStatus::StaleOwner;
}

ERuntimeStatus FRuntimeInstance::Stop() noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (State)
	{
		Lifecycle = ERuntimeLifecycle::Stopped;
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::Reset() noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (Lifecycle == ERuntimeLifecycle::Running)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	State.reset();
	Lifecycle = ERuntimeLifecycle::Unprepared;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::TryObserve(FRuntimeObservation& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	FRuntimeObservation Candidate;
	Candidate.Lifecycle = Lifecycle;
	Candidate.Generation = Epoch;
	if (State)
	{
		Candidate.Config = State->Config;
		Candidate.Capacity = State->Capacity;
		Candidate.Clock = State->Clock.Observe();
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
