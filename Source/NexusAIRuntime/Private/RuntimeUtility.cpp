#include "AIRuntime/RuntimeUtility.h"
#include "RuntimeUtilityState.h"
#include "RuntimeInstanceState.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint32_t MaxHistory = 256;
constexpr std::uint32_t NearSlice = 1;
constexpr std::uint32_t FarSlice = 2;

Scheduler::FSchedulerConfigView MakeView(const FRuntimeConfig& Config,
	std::array<Scheduler::FSchedulerOptionalPolicy, 2>& Policies,
	std::array<Scheduler::FSchedulerSliceView, 2>& Slices, std::size_t Budget) noexcept
{
	Policies = {{{true, Config.Utility.NearPeriodTicks}, {true, Config.Utility.FarPeriodTicks}}};
	Slices = {{{NearSlice, Config.Utility.NearPeriodTicks, false, std::span{Policies}.first(1)},
		{FarSlice, Config.Utility.FarPeriodTicks, false, std::span{Policies}.subspan(1)}}};
	return {.Slices = Slices, .MaxRequests = static_cast<std::uint32_t>(Config.MaxAgents),
		.Backend = Scheduler::ESchedulerBackend::ScalarFast, .MaxReservedBytes = Budget};
}
void Put(std::span<std::byte> Bytes, std::size_t& Offset, std::uint64_t Value, std::size_t Count) noexcept
{
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Bytes[Offset++] = static_cast<std::byte>((Value >> (Index * 8)) & 255);
	}
}
void Choice(std::span<std::byte> Bytes, std::size_t& Offset, const Utility::FUtilityAgentChoice& Value) noexcept
{
	Put(Bytes, Offset, Value.Identity.Option, 4);
	Put(Bytes, Offset, Value.Identity.Target.Subject, 4);
	Put(Bytes, Offset, Value.Identity.Target.Generation, 8);
	Put(Bytes, Offset, Value.HfsmBinding, 4);
	Put(Bytes, Offset, Value.Revision, 8);
	Put(Bytes, Offset, Value.Entered, 8);
}
}

ERuntimeStatus EncodeUtilityDecision(const FUtilityDecisionRecord& Record, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Bytes.size() < UtilityDecisionBytes) { return ERuntimeStatus::CapacityExceeded; }
	std::size_t Offset = 0;
	Put(Bytes, Offset, Record.Key.Source.Id, 8);
	Put(Bytes, Offset, Record.Key.Source.Generation, 8);
	Put(Bytes, Offset, Record.Key.Source.Connection, 8);
	Put(Bytes, Offset, Record.Key.Id, 8);
	Put(Bytes, Offset, Record.Key.Incarnation, 8);
	const Utility::FUtilityAgentObservation& Value = Record.Observation;
	Choice(Bytes, Offset, Value.Choice);
	Choice(Bytes, Offset, Value.LastEnter);
	Choice(Bytes, Offset, Value.LastExit);
	Put(Bytes, Offset, Value.EnterCount, 8);
	Put(Bytes, Offset, Value.ExitCount, 8);
	Put(Bytes, Offset, Value.EvaluationCount, 8);
	Put(Bytes, Offset, Value.LastEvaluation, 8);
	Put(Bytes, Offset, Value.FirstEligible, 8);
	Put(Bytes, Offset, Value.LastWakeDelay, 8);
	Put(Bytes, Offset, Value.bLastEvaluationWoke ? 1 : 0, 1);
	Put(Bytes, Offset, static_cast<std::uint8_t>(Record.Result), 1);
	Put(Bytes, Offset, std::bit_cast<std::uint64_t>(Record.AdjustedScore), 8);
	OutWritten = Offset;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeUtilityFrame(const FUtilityServiceFrame& Frame, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Bytes.size() < UtilityFrameBytes) { return ERuntimeStatus::CapacityExceeded; }
	std::size_t Offset = 0;
	Put(Bytes, Offset, Frame.Tick, 8);
	for (std::uint32_t Value : {Frame.Requests, Frame.Admitted, Frame.Deferred, Frame.Waiting, Frame.Evaluated, Frame.Candidates, Frame.Failures})
	{
		Put(Bytes, Offset, Value, 4);
	}
	OutWritten = Offset;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeUtilityState::Measure(const FRuntimeConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	if (!Config.Utility.bEnabled) { Out = 0; return ERuntimeStatus::Ready; }
	if (Config.Utility.NearPeriodTicks == 0 || Config.Utility.FarPeriodTicks == 0 || Config.Utility.HistoryPerAgent > MaxHistory
		|| Config.MaxStageOutputBytes < UtilityFrameBytes || Config.StageBudget == std::numeric_limits<std::uint32_t>::max())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	constexpr std::uint64_t MaxAgents = std::numeric_limits<std::uint32_t>::max() / Utility::FUtilityRuntimeEvaluator::MaxRows;
	if (Config.MaxAgents > MaxAgents) { return ERuntimeStatus::CapacityExceeded; }
	std::uint64_t CatalogBytes = 0;
	if (FUtilityCatalogState::Measure(Config.Utility.Catalog, CatalogBytes) != EUtilityPublicationStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	std::uint64_t Total = sizeof(FRuntimeUtilityState);
	if (Total > Budget) { return ERuntimeStatus::CapacityExceeded; }
	auto Add = [&](std::uint64_t Count, std::uint64_t Size)
	{
		if (Size != 0 && Count > (Budget - Total) / Size) { return false; }
		Total += Count * Size;
		return true;
	};
	if (!Add(1, CatalogBytes) || !Add(Config.Utility.Catalog.MaxRevisions, sizeof(FUtilityCatalogVisibility))
		|| !Add(static_cast<std::uint64_t>(Config.Admission.MaxStreams) * Config.Admission.MaxPendingPerStream, sizeof(FRuntimeUtilityCommandReply))
		|| !Add(Config.MaxAgents, sizeof(FRuntimeUtilitySlot) + sizeof(std::size_t)
		+ sizeof(Scheduler::FSchedulerRequest) + sizeof(Scheduler::FSchedulerDecision))
		|| !Add(Config.MaxAgents, static_cast<std::uint64_t>(Config.Utility.HistoryPerAgent) * sizeof(FUtilityDecisionRecord)))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (Config.Blackboard.bEnabled && Config.BlackboardBindings && Config.BlackboardBindings->HasUtilityMappings()
		&& !Add(Config.BlackboardBindings->GetTemplates().size(), sizeof(FRuntimeUtilityMappedSlot))) { return ERuntimeStatus::CapacityExceeded; }
	std::uint64_t CaptureBytes = 0;
	const auto CaptureReady = FRuntimeUtilityCaptureState::Measure(Config.Utility.Capture, Budget - Total, CaptureBytes);
	if (CaptureReady != ERuntimeStatus::Ready) { return CaptureReady; }
	Total += CaptureBytes;
	std::array<Scheduler::FSchedulerOptionalPolicy, 2> Policies;
	std::array<Scheduler::FSchedulerSliceView, 2> Slices;
	Scheduler::FSchedulerPreparation Capacity;
	const auto Status = Scheduler::FScheduler::MeasureView(MakeView(Config, Policies, Slices, static_cast<std::size_t>(Budget - Total)), Capacity);
	if (Status != Scheduler::ESchedulerStatus::Success) { return ERuntimeStatus::CapacityExceeded; }
	Out = Total + Capacity.ReservedBytes;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeUtilityState::Prepare(const FRuntimeConfig& Config, std::uint64_t Bytes) noexcept
{
	const auto CatalogReady = FUtilityCatalogState::Prepare(Config.Utility.Catalog, Catalog);
	if (CatalogReady != EUtilityPublicationStatus::Ready) { return ERuntimeStatus::AllocationFailure; }
	if (!Visibility.TryResize(Config.Utility.Catalog.MaxRevisions)
		|| (Config.Admission.MaxStreams != 0 && !CommandReplies.TryResize(static_cast<std::size_t>(Config.Admission.MaxStreams) * Config.Admission.MaxPendingPerStream)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	if (Config.Utility.Capture.MaxCaptures != 0)
	{
		Captures = RuntimeSupport::TryMakeUnique<FRuntimeUtilityCaptureState>();
		if (!Captures) { return ERuntimeStatus::AllocationFailure; }
		const auto CaptureReady = Captures->Prepare(Config.Utility.Capture);
		if (CaptureReady != ERuntimeStatus::Ready) { return CaptureReady; }
	}
	if (Config.Blackboard.bEnabled && Config.BlackboardBindings && Config.BlackboardBindings->HasUtilityMappings())
	{
		Bindings = Config.BlackboardBindings.get();
		if (!MappedSlots.TryResize(Bindings->GetTemplates().size())) { return ERuntimeStatus::AllocationFailure; }
	}
	const std::size_t Count = static_cast<std::size_t>(Config.MaxAgents);
	if (Count != 0 && (!Slots.TryResize(Count) || !Indices.TryResize(Count) || !Requests.TryResize(Count)
		|| !Decisions.TryResize(Count)
		|| (Config.Utility.HistoryPerAgent != 0 && !History.TryResize(Count * Config.Utility.HistoryPerAgent))))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	std::array<Scheduler::FSchedulerOptionalPolicy, 2> Policies;
	std::array<Scheduler::FSchedulerSliceView, 2> Slices;
	const auto Status = Planner.InitializeView(MakeView(Config, Policies, Slices, static_cast<std::size_t>(Bytes)));
	return Status == Scheduler::ESchedulerStatus::Success ? ERuntimeStatus::Ready
		: Status == Scheduler::ESchedulerStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::CapacityExceeded;
}
void FRuntimeUtilityState::Remove(std::size_t Index) noexcept
{
	if (Captures) { Captures->Remove(Index); }
	Slots[Index] = FRuntimeUtilitySlot{};
	for (auto& Cache : MappedSlots) { if (Cache.Slot == Index) { Cache = {}; } }
}

ERuntimeStatus FRuntimeUtilityState::Execute(FInstanceState& State, std::uint64_t Tick) noexcept
{
	Frame = {};
	Frame.Tick = Tick;
	std::size_t Count = 0;
	for (std::size_t Index = 0; Index < State.Agents.size(); ++Index)
	{
		if (State.Agents[Index].bOccupied && State.Agents[Index].bUtility) { Indices[Count++] = Index; }
	}
	if (Count == 0) { return ERuntimeStatus::Ready; }
	std::sort(Indices.data(), Indices.data() + Count, [&](std::size_t Left, std::size_t Right)
	{
		return State.Agents[Left].Key.Incarnation < State.Agents[Right].Key.Incarnation;
	});
	for (std::size_t Position = 0; Position < Count; ++Position)
	{
		const std::size_t Index = Indices[Position];
		const FRuntimeUtilitySlot& Slot = Slots[Index];
		const bool bWake = Slot.Kernel.HasWake(Tick, Slot.Preferred);
		const std::uint64_t Ordinal = State.Agents[Index].Key.Incarnation;
		Requests[Position] = {Ordinal, Ordinal, Slot.bFar ? FarSlice : NearSlice,
			bWake ? Scheduler::ESchedulerWorkClass::Engaged : Slot.bFar ? Scheduler::ESchedulerWorkClass::Background : Scheduler::ESchedulerWorkClass::Normal,
			0, 1, 1, bWake ? Scheduler::ESchedulerDispatchKind::ExplicitEvent : Scheduler::ESchedulerDispatchKind::Periodic, Slot.FirstEligible};
	}
	const std::array<Scheduler::FSchedulerSliceBudget, 2> Budgets{{{NearSlice, State.Config.Utility.DecisionBudget}, {FarSlice, State.Config.Utility.DecisionBudget}}};
	std::array<Scheduler::FSchedulerSliceSummary, 2> Summaries;
	const Scheduler::FSchedulerTickInput Input{.Tick = Tick, .Requests = {Requests.data(), Count},
		.Budget = {State.Config.Utility.DecisionBudget, Budgets}};
	const Scheduler::FSchedulerTickOutput Output{{Decisions.data(), Count}, Summaries};
	const auto Plan = Planner.PlanTick(Input, Output);
	if (Plan.Status != Scheduler::ESchedulerStatus::Success) { return ERuntimeStatus::SchedulerFailure; }
	Frame.Requests = static_cast<std::uint32_t>(Count);
	for (std::size_t Position = 0; Position < Count; ++Position)
	{
		const std::size_t Index = Indices[Position];
		FRuntimeUtilitySlot& Slot = Slots[Index];
		const auto& Decision = Decisions[Position];
		if (Decision.Disposition == Scheduler::ESchedulerDisposition::WaitingForCadence) { ++Frame.Waiting; continue; }
		const std::uint64_t Due = Slot.FirstEligible.value_or(Tick);
		Slot.FirstEligible = Decision.FirstEligibleTick;
		if (Slot.EligibilityCount == std::numeric_limits<std::uint64_t>::max())
		{
			Slot.LastError = {Utility::EUtilityProfileStatus::CountLimit};
			++Frame.Failures;
			Slot.FirstEligible = Due;
			continue;
		}
		++Slot.EligibilityCount;
		if (Decision.Disposition != Scheduler::ESchedulerDisposition::Run)
		{
			if (Slot.DeferralCount != std::numeric_limits<std::uint64_t>::max()) { ++Slot.DeferralCount; }
			else
			{
				Slot.LastError = {Utility::EUtilityProfileStatus::CountLimit};
				++Frame.Failures;
			}
			++Frame.Deferred;
			continue;
		}
		++Frame.Admitted;
		const auto MappingError = MappedError(Index, State.Agents[Index].Key);
		if (MappingError) { Slot.LastError = MappingError; ++Frame.Failures; Slot.FirstEligible = Due; continue; }
		Utility::FUtilityRuntimeResult Result;
		const std::size_t CaptureIndex = Captures ? Captures->Pending(Index) : FRuntimeUtilityCaptureState::NotFound;
		Slot.LastError = Slot.Kernel.Evaluate(Evaluator, Slot.Preferred, Tick, State.Agents[Index].Key.Incarnation ^ Tick,
			Due, Requests[Position].DispatchKind == Scheduler::ESchedulerDispatchKind::ExplicitEvent, Result, false,
			CaptureIndex == FRuntimeUtilityCaptureState::NotFound ? nullptr : &Captures->Scratch);
		if (Slot.LastError)
		{
			++Frame.Failures;
			Slot.FirstEligible = Due;
			continue;
		}
		Slot.FirstEligible.reset();
		++Frame.Evaluated;
		Frame.Candidates += static_cast<std::uint32_t>(Evaluator.GetRows().size());
		Slot.LastDecision = {State.Agents[Index].Key, Slot.Kernel.ReadObservation(), Result.Evaluation.Status,
			Result.Evaluation.Selection ? Result.Evaluation.Selection->AdjustedScore : 0.0};
		if (CaptureIndex != FRuntimeUtilityCaptureState::NotFound)
		{
			const auto Error = Captures->Complete(CaptureIndex, Slot.LastDecision);
			if (Error) { Slot.LastError = Error; ++Frame.Failures; }
		}
		const std::uint32_t HistoryCapacity = State.Config.Utility.HistoryPerAgent;
		if (HistoryCapacity != 0)
		{
			const std::uint32_t PositionInRing = (Slot.HistoryStart + Slot.HistoryCount) % HistoryCapacity;
			History[Index * HistoryCapacity + PositionInRing] = {State.Agents[Index].Key, Slot.Kernel.ReadObservation(),
				Result.Evaluation.Status, Result.Evaluation.Selection ? Result.Evaluation.Selection->AdjustedScore : 0.0};
			if (Slot.HistoryCount < HistoryCapacity) { ++Slot.HistoryCount; }
			else { Slot.HistoryStart = (Slot.HistoryStart + 1) % HistoryCapacity; }
		}
	}
	return Frame.Failures == 0 ? ERuntimeStatus::Ready : ERuntimeStatus::UtilityFailure;
}

ERuntimeStatus FUtilityAdapterStage::Execute(FStageContext& Context) noexcept
{
	const ERuntimeStatus Applied = Context.State.Utility->ApplyCommands(Context.State, Context);
	if (Applied != ERuntimeStatus::Ready) { return Applied; }
	Context.State.Utility->ApplyMappedFacts(Context.State, Context.Tick());
	const ERuntimeStatus Status = Context.State.Utility->Execute(Context.State, Context.Tick());
	const ERuntimeStatus Completed = Context.State.Utility->CompleteCommands(Context.State, Context);
	if (Completed != ERuntimeStatus::Ready) { return Completed; }
	// Agent failures are diagnostics of accepted per-agent work; command terminals still commit.
	if (Status != ERuntimeStatus::Ready && Context.Requests().empty()) { return Status; }
	std::array<std::byte, UtilityFrameBytes> Bytes;
	std::size_t Written = 0;
	const ERuntimeStatus Encoded = EncodeUtilityFrame(Context.State.Utility->Frame, Bytes, Written);
	return Encoded == ERuntimeStatus::Ready ? Context.Publish(Bytes) : Encoded;
}
}
