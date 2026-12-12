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

ERuntimeStatus FRuntimeInstance::Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
	std::span<const FStageRegistration> Stages, std::span<const FStageEdge> Edges) noexcept
{
	return FInstanceState::Measure(Config, Out, Stages, Edges);
}

ERuntimeStatus FRuntimeInstance::Prepare(const FRuntimeConfig& Config, std::span<const FStageRegistration> Stages,
	std::span<const FStageEdge> Edges) noexcept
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
	const ERuntimeStatus Measured = Measure(Config, Capacity, Stages, Edges);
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
	if (Config.MaxAgents != 0 && !Candidate->Agents.TryResize(static_cast<std::size_t>(Config.MaxAgents)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	const ERuntimeStatus StagesReady = Candidate->PrepareStages(Stages, Edges);
	if (StagesReady != ERuntimeStatus::Ready)
	{
		return StagesReady;
	}
	const ERuntimeStatus AdmissionReady = Candidate->Admission.Prepare(Config.Admission);
	if (AdmissionReady != ERuntimeStatus::Ready) { return AdmissionReady; }
	const ERuntimeStatus Claimed = Candidate->ClaimStages(Identity, State.get());
	if (Claimed != ERuntimeStatus::Ready)
	{
		return Claimed;
	}
	Candidate->TransferClaims(State.get());
	State.swap(Candidate);
	for (std::size_t Index = 0; Index < State->StageCount; ++Index)
	{
		State->Stages[Index].Stage->ResetForInstance();
	}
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
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	const ERuntimeStatus Status = Candidate.Advance(DeltaSeconds, Result);
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick)) { return ERuntimeStatus::InvalidReplay; }
		State->Clock = Candidate;
		State->RunTicks(Result);
		if (State->Admission.ReplayStopsAt(Result.EndTick))
		{
			static_cast<void>(State->Admission.Stop(Result.EndTick, false));
			Lifecycle = ERuntimeLifecycle::Stopped;
		}
		Out = Result;
	}
	return Status;
}

ERuntimeStatus FRuntimeInstance::StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	FRuntimeAdvanceResult Result;
	FRuntimeClock Candidate = State->Clock;
	const ERuntimeStatus Status = Candidate.StepTicks(Count, Result);
	if (Status == ERuntimeStatus::Ready)
	{
		if (!State->Admission.ReplayRangeValid(Result.EndTick)) { return ERuntimeStatus::InvalidReplay; }
		State->Clock = Candidate;
		State->RunTicks(Result);
		if (State->Admission.ReplayStopsAt(Result.EndTick))
		{
			static_cast<void>(State->Admission.Stop(Result.EndTick, false));
			Lifecycle = ERuntimeLifecycle::Stopped;
		}
		Out = Result;
	}
	return Status;
}

ERuntimeStatus FRuntimeInstance::WakeStage(FRuntimeOwner Owner, std::uint64_t Id) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	const ERuntimeStatus Recorded = State->Admission.RecordWake(Id, State->Clock.Observe().Tick);
	if (Recorded != ERuntimeStatus::Ready) { return Recorded; }
	State->Stages[Index].Observation.bWakePending = true;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::SetStageBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const ERuntimeStatus Recorded = State->Admission.RecordBudget(Budget, State->Clock.Observe().Tick);
	if (Recorded != ERuntimeStatus::Ready) { return Recorded; }
	State->Config.StageBudget = Budget;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::ReadStageObservation(FRuntimeOwner Owner, std::uint64_t Id, FStageObservation& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	Out = State->Stages[Index].Observation;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::CopyStagePublication(FRuntimeOwner Owner, std::uint64_t Id,
	std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired())
	{
		return ERuntimeStatus::Busy;
	}
	if (!HasOwner(Owner))
	{
		return ERuntimeStatus::StaleOwner;
	}
	const std::size_t Index = State->FindStage(Id);
	if (Index == State->StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	const FInstanceStageSlot& Slot = State->Stages[Index];
	const FStagePublication Publication = Slot.Observation.Publication;
	if (Bytes.size() < Publication.ByteCount)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (Publication.ByteCount != 0)
	{
		const std::span<const std::byte> Source = State->PublicationBuffer(Index, Slot.Active).first(Publication.ByteCount);
		std::copy(Source.begin(), Source.end(), Bytes.begin());
	}
	Out = Publication;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeInstance::AttachRequestServer(FRuntimeOwner Owner, AITransport::FRequestReader&& Reader,
	AITransport::FReplyWriter&& Writer) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.Attach(std::move(Reader), std::move(Writer));
}

ERuntimeStatus FRuntimeInstance::DetachRequestServer(FRuntimeOwner Owner, std::uint64_t Source) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidReplay; }
	return State->Admission.Detach(Source, State->Clock.Observe().Tick);
}

ERuntimeStatus FRuntimeInstance::TryExtractAdmissionTrace(FRuntimeOwner Owner, std::uint64_t Source,
	FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!State || Owner.Instance != Identity || Owner.Epoch != Epoch
		|| (Lifecycle != ERuntimeLifecycle::Running && Lifecycle != ERuntimeLifecycle::Stopped)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.Extract(Source, Buffers, Out);
}

ERuntimeStatus FRuntimeInstance::TryExtractAdmissionControl(FRuntimeOwner Owner, FAdmissionControlRecord& Out) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!State || Owner.Instance != Identity || Owner.Epoch != Epoch
		|| (Lifecycle != ERuntimeLifecycle::Running && Lifecycle != ERuntimeLifecycle::Stopped)) { return ERuntimeStatus::StaleOwner; }
	return State->Admission.ExtractControl(Out);
}

ERuntimeStatus FRuntimeInstance::PrepareAdmissionReplay(FRuntimeOwner Owner, std::span<const FAdmissionReplayRecord> Records,
	std::span<const FAdmissionControlRecord> Controls) noexcept
{
	const FInstanceOperation Guard(Operation);
	if (!Guard.IsAcquired()) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (State->Clock.Observe().Tick != 0) { return ERuntimeStatus::InvalidTransition; }
	const ERuntimeStatus Status = State->Admission.PrepareReplay(Records, Controls);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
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
		static_cast<void>(State->Admission.Stop(State->Clock.Observe().Tick));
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
		Candidate.Admission = State->Admission.Observe();
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
