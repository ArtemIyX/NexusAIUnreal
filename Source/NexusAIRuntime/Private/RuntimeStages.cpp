#include "RuntimeInstanceState.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
ERuntimeStatus FStageContext::PreflightSubject(FAgentRegistration Registration, FAgentLogicalKey& OutProposed, std::uint32_t& OutSlot) const noexcept
{
	for (const auto& Agent : State.Agents)
	{
		if (Agent.bOccupied && Agent.Key.Source == Registration.Source && Agent.Key.Id == Registration.LogicalId)
		{
			OutProposed = Agent.Key; return ERuntimeStatus::DuplicateAgent;
		}
	}
	std::size_t Slot = 0; const auto Status = State.FindAgentSlot(Registration, Slot);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	OutProposed = {Registration.Source, Registration.LogicalId, State.NextAgentOrdinal}; OutSlot = static_cast<std::uint32_t>(Slot);
	return ERuntimeStatus::Ready;
}
void FStageContext::CommitSubject(std::uint32_t Slot, FAgentRegistration Registration, FAgentLogicalKey& Out) noexcept
{
	FAgentRegistrationResult Result; State.CommitAgent(Slot, Registration, false, Result); State.Agents[Slot].bConnectionOwned = true; Out = Result.Key;
}
ERuntimeStatus FStageContext::ValidateSubject(FAgentLogicalKey Key) const noexcept
{
	std::size_t Index = 0; return State.FindAgentLogicalKey(Key, Index);
}
ERuntimeStatus FStageContext::RemoveSubject(FAgentLogicalKey Key) noexcept
{
	std::size_t Index = 0; const auto Status = State.FindAgentLogicalKey(Key, Index);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	State.RemoveAgentAt(Index, CurrentTick); return ERuntimeStatus::Ready;
}

bool FStageContext::IsSourceConnected(FAgentSourceKey Source) const noexcept
{
	for (const auto& Stream : State.Admission.Streams)
	{
		if (Stream.bAttached && !Stream.bClosed && Stream.Binding.Requester.Id == Source.Id
			&& Stream.Binding.Requester.Generation == Source.Generation && Stream.Binding.Pair.Generation == Source.Connection) { return true; }
	}
	return false;
}

std::size_t FInstanceState::FindStage(std::uint64_t Id) const noexcept
{
	for (std::size_t Index = 0; Index < StageCount; ++Index)
	{
		if (Stages[Index].Definition.Id == Id)
		{
			return Index;
		}
	}
	return StageCount;
}

std::span<std::byte> FInstanceState::PublicationBuffer(std::size_t Index, std::uint8_t Buffer) noexcept
{
	if (Config.MaxStageOutputBytes == 0)
	{
		return {};
	}
	const std::size_t Size = static_cast<std::size_t>(Config.MaxStageOutputBytes);
	return {Publications.data() + (2 * Index + Buffer) * Size, Size};
}

std::span<const std::byte> FInstanceState::PublicationBuffer(std::size_t Index, std::uint8_t Buffer) const noexcept
{
	if (Config.MaxStageOutputBytes == 0)
	{
		return {};
	}
	const std::size_t Size = static_cast<std::size_t>(Config.MaxStageOutputBytes);
	return {Publications.data() + (2 * Index + Buffer) * Size, Size};
}

std::span<const FRuntimeRequestView> FStageContext::Requests() const noexcept { return State.Admission.Requests(); }

AITransport::ETransportStatus FStageContext::CloneInputSnapshot(FRuntimeRequestKey Key, AITransport::FSnapshotLease& Out) const noexcept
{
	return State.Admission.CloneInput(Key, Out);
}

ERuntimeStatus FStageContext::CompleteRequest(FRuntimeRequestKey Key, std::uint32_t Schema, std::span<const std::byte> Reply,
	AITransport::FSnapshotLease&& Snapshot, AITransport::ERequestOutcome Outcome) noexcept
{
	return State.Admission.Intent(Key, Schema, Reply, std::move(Snapshot), Outcome);
}

std::uint32_t FStageContext::RateNumerator() const noexcept { return State.Config.RateNumerator; }
std::uint32_t FStageContext::RateDenominator() const noexcept { return State.Config.RateDenominator; }

ERuntimeStatus FStageContext::Read(std::uint64_t Producer, FStageReadView& Out) const noexcept
{
	const std::size_t Index = State.FindStage(Producer);
	if (Index == State.StageCount)
	{
		return ERuntimeStatus::UnknownStage;
	}
	for (std::size_t EdgeIndex = 0; EdgeIndex < State.Edges.size(); ++EdgeIndex)
	{
		const FStageEdge& Edge = State.Edges[EdgeIndex];
		if (Edge.Producer == Producer && Edge.Consumer == State.Stages[StageIndex].Definition.Id)
		{
			const FInstanceStageSlot& Source = State.Stages[Index];
			const std::uint8_t Buffer = Edge.Visibility == EStageVisibility::PriorTickFeedback ? Source.Entry : Source.Active;
			const FStagePublication Publication = Source.Publications[Buffer];
			Out = {Publication, State.PublicationBuffer(Index, Buffer).first(Publication.ByteCount), CurrentTick - Publication.Tick};
			return ERuntimeStatus::Ready;
		}
	}
	return ERuntimeStatus::InvalidConfiguration;
}

ERuntimeStatus FStageContext::Publish(std::span<const std::byte> Bytes) noexcept
{
	FInstanceStageSlot& Slot = State.Stages[StageIndex];
	if (Bytes.size() > State.Config.MaxStageOutputBytes)
	{
		Slot.PublishStatus = ERuntimeStatus::CapacityExceeded;
		return Slot.PublishStatus;
	}
	if (Slot.PublishStatus != ERuntimeStatus::Ready)
	{
		return Slot.PublishStatus;
	}
	if (!Bytes.empty())
	{
		std::copy(Bytes.begin(), Bytes.end(), State.PublicationBuffer(StageIndex, 1 - Slot.Active).begin());
	}
	Slot.PendingBytes = Bytes.size();
	Slot.bPublished = true;
	return ERuntimeStatus::Ready;
}

namespace
{
[[nodiscard]] Scheduler::ESchedulerWorkClass WorkClass(EStageWorkClass Class) noexcept
{
	switch (Class)
	{
		case EStageWorkClass::Emergency: return Scheduler::ESchedulerWorkClass::Emergency;
		case EStageWorkClass::Engaged: return Scheduler::ESchedulerWorkClass::Engaged;
		case EStageWorkClass::Background: return Scheduler::ESchedulerWorkClass::Background;
		default: return Scheduler::ESchedulerWorkClass::Normal;
	}
}

void RecordFailure(FRuntimeAdvanceResult& Result, ERuntimeStatus Status) noexcept
{
	++Result.StageFailures;
	if (Result.FirstFailure == ERuntimeStatus::Ready)
	{
		Result.FirstFailure = Status;
	}
}

[[nodiscard]] bool Increment(std::uint64_t& Counter) noexcept
{
	if (Counter == std::numeric_limits<std::uint64_t>::max())
	{
		return false;
	}
	++Counter;
	return true;
}
}

void FInstanceState::RunTicks(FRuntimeAdvanceResult& Result) noexcept
{
	const FAdmissionObservation BeforeAdmission = Admission.Observe();
	for (std::uint32_t Step = 0; Step < Result.Steps; ++Step)
	{
		const std::uint64_t Tick = Result.StartTick + Step + 1;
		Admission.BeginTick(*this, Tick);
		if (StageCount == 0) { Admission.EndTick(*this, Tick); continue; }
		for (std::size_t Index = 0; Index < StageCount; ++Index)
		{
			FInstanceStageSlot& Slot = Stages[Index];
			Slot.Entry = Slot.Active;
			const FStageDefinition& Definition = Slot.Definition;
			Requests[Index] = {Definition.Id, Definition.OwnerKey, static_cast<std::uint32_t>(Index + 1), WorkClass(Definition.WorkClass),
				Definition.Priority, Definition.Cost, Definition.Cost, Slot.Observation.bWakePending
				? Scheduler::ESchedulerDispatchKind::ExplicitEvent : Scheduler::ESchedulerDispatchKind::Periodic, Slot.FirstEligible};
			Budgets[Index] = {static_cast<std::uint32_t>(Index + 1), IsEnabledBuiltinStage(Config, Definition.Id) ? 1u : Config.StageBudget};
		}
		const Scheduler::FSchedulerTickInput Input{.Tick = Tick, .Requests = {Requests.data(), StageCount},
			.Budget = {Config.StageBudget + EnabledBuiltinStageCount(Config), {Budgets.data(), StageCount}}};
		const Scheduler::FSchedulerTickOutput Output{{Decisions.data(), StageCount}, {Summaries.data(), StageCount}};
		const Scheduler::FSchedulerTickResult Plan = Planner.PlanTick(Input, Output);
		if (Plan.Status != Scheduler::ESchedulerStatus::Success)
		{
			++Result.SchedulerFailures;
			if (Result.FirstFailure == ERuntimeStatus::Ready)
			{
				Result.FirstFailure = ERuntimeStatus::SchedulerFailure;
			}
			Admission.EndTick(*this, Tick);
			continue;
		}
		for (std::size_t Position = 0; Position < StageCount; ++Position)
		{
			const std::size_t Index = Order[Position];
			FInstanceStageSlot& Slot = Stages[Index];
			FStageObservation& Observation = Slot.Observation;
			const Scheduler::FSchedulerDecision& Decision = Decisions[Index];
			if (Decision.Disposition == Scheduler::ESchedulerDisposition::WaitingForCadence)
			{
				continue;
			}
			const std::uint64_t Due = Slot.FirstEligible.value_or(Tick);
			Slot.FirstEligible = Decision.FirstEligibleTick;
			Observation.FirstEligibleTick = Slot.FirstEligible.value_or(0);
			if (!Increment(Observation.EligibilityCount))
			{
				Observation.LastStatus = ERuntimeStatus::CounterOverflow;
				RecordFailure(Result, Observation.LastStatus);
				Slot.FirstEligible = Due;
				Observation.FirstEligibleTick = Due;
				continue;
			}
			if (Decision.Disposition != Scheduler::ESchedulerDisposition::Run)
			{
				if (!Increment(Observation.DeferralCount))
				{
					Observation.LastStatus = ERuntimeStatus::CounterOverflow;
					RecordFailure(Result, Observation.LastStatus);
				}
				continue;
			}
			if (IsEnabledBuiltinStage(Config, Slot.Definition.Id)
				&& (Observation.ExecutionCount == UINT64_MAX || Observation.Publication.Revision == UINT64_MAX))
			{
				Observation.LastStatus = ERuntimeStatus::CounterOverflow;
				Slot.FirstEligible = Due;
				RecordFailure(Result, ERuntimeStatus::CounterOverflow);
				continue;
			}
			Slot.bPublished = false;
			Slot.PendingBytes = 0;
			Slot.PublishStatus = ERuntimeStatus::Ready;
			Observation.LastTick = Tick;
			Admission.PrepareStage(Slot.Definition.Id, Tick);
			FStageContext Context(*this, Index, Tick);
			ERuntimeStatus Status = Slot.Stage->Execute(Context);
			if (Utility && Slot.Definition.Id == UtilityStageId)
			{
				Result.UtilityFailures += Utility->Frame.Failures;
				if (Utility->Frame.Failures != 0 && Result.FirstFailure == ERuntimeStatus::Ready) { Result.FirstFailure = ERuntimeStatus::UtilityFailure; }
			}
			if (Status == ERuntimeStatus::Ready)
			{
				Status = Slot.PublishStatus;
			}
			if (Status == ERuntimeStatus::Ready && (Observation.ExecutionCount == std::numeric_limits<std::uint64_t>::max()
				|| (Slot.bPublished && Observation.Publication.Revision == std::numeric_limits<std::uint64_t>::max())))
			{
				Status = ERuntimeStatus::CounterOverflow;
			}
			if (Status == ERuntimeStatus::Ready) { Status = Admission.IntentStatus; }
			const ERuntimeStatus Completed = Admission.FinishStage(Status == ERuntimeStatus::Ready, Tick);
			if (Status == ERuntimeStatus::Ready) { Status = Completed; }
			Observation.LastStatus = Status;
			if (Status != ERuntimeStatus::Ready)
			{
				Slot.FirstEligible = Due;
				Observation.FirstEligibleTick = Due;
				if (!Increment(Observation.FailureCount))
				{
					Observation.LastStatus = ERuntimeStatus::CounterOverflow;
				}
				RecordFailure(Result, Observation.LastStatus);
				continue;
			}
			++Observation.ExecutionCount;
			Observation.bWakePending = false;
			Slot.FirstEligible.reset();
			Observation.FirstEligibleTick = 0;
			if (Slot.bPublished)
			{
				Slot.Active = 1 - Slot.Active;
				Observation.Publication = {Observation.Publication.Revision + 1, Tick, Slot.PendingBytes};
				Slot.Publications[Slot.Active] = Observation.Publication;
			}
		}
		Admission.EndTick(*this, Tick);
	}
	const FAdmissionObservation AfterAdmission = Admission.Observe();
	Result.AdmissionFailures = AfterAdmission.TransportFailures - BeforeAdmission.TransportFailures
		+ AfterAdmission.ReplayMismatches - BeforeAdmission.ReplayMismatches;
	if (Result.AdmissionFailures != 0 && Result.FirstFailure == ERuntimeStatus::Ready) { Result.FirstFailure = ERuntimeStatus::AdmissionFailure; }
}
}
