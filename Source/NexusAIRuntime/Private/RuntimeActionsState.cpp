#include "RuntimeActionsState.h"
#include "RuntimeActionsData.h"
#include "RuntimeActionsWire.h"
#include "RuntimeInstanceState.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include <algorithm>
#include <atomic>
#include <limits>
#include <tuple>

namespace Nexus::AIRuntime
{
namespace RuntimeActionsPreparation
{
std::atomic_uint64_t NextTable{1};
std::uint64_t Issuer() noexcept
{
	auto Value = NextTable.load(std::memory_order_relaxed);
	while (Value != UINT64_MAX)
	{
		if (NextTable.compare_exchange_weak(Value, Value + 1, std::memory_order_relaxed)) { return Value; }
	}
	return 0;
}
Reservations::FReservationConfig TableConfig(const FRuntimeActionsConfig& C) noexcept
{
	Reservations::FReservationConfig R;
	R.Incarnation = 1; R.Mode = Reservations::EReservationMode::Serial;
	R.MaxResources = static_cast<std::uint32_t>((std::max)(std::size_t{1}, C.Resources ? C.Resources->GetDefinitions().size() : 0));
	R.MaxTotalSlots = (std::max)(1u, C.Resources ? C.Resources->GetSlotCount() : 0u);
	R.MaxSlotsPerResource = 8; R.MaxLeaseTicks = ActionsMaxLeaseTicks; R.MaxReservedBytes = C.MaxReservedBytes;
	return R;
}
template<class T> bool Charge(std::size_t& Total, std::size_t Count) noexcept
{
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Maximum - Total) / sizeof(T)) { return false; }
	Total += Count * sizeof(T); return true;
}
bool SeedsValid(FRuntimeActionsSeeds S) noexcept { return S.NextMachine && S.NextLease && S.NextInvocation && S.NextEvent; }
}
bool FRuntimeActionsConfig::operator==(const FRuntimeActionsConfig& B) const noexcept
{
	const bool Scalars = std::tie(bHfsmEnabled, bReservationsEnabled, MaxSources, MaxMachines, MaxMachinesPerSource, MaxBindingsPerMachine,
		MaxInvocations, MaxInvocationsPerSource, BeginJournalPerPeer, MachineStepsPerSource, MachineStepsPerTick, GuardInstructionsPerTick, MaxOutputBytes, MaxReservedBytes) ==
		std::tie(B.bHfsmEnabled, B.bReservationsEnabled, B.MaxSources, B.MaxMachines, B.MaxMachinesPerSource, B.MaxBindingsPerMachine,
		B.MaxInvocations, B.MaxInvocationsPerSource, B.BeginJournalPerPeer, B.MachineStepsPerSource, B.MachineStepsPerTick, B.GuardInstructionsPerTick, B.MaxOutputBytes, B.MaxReservedBytes);
	if (!Scalars || bool(Resources) != bool(B.Resources)) { return false; }
	return !Resources || std::equal(Resources->GetCanonicalBytes().begin(), Resources->GetCanonicalBytes().end(), B.Resources->GetCanonicalBytes().begin(), B.Resources->GetCanonicalBytes().end());
}
FRuntimeActionsState::FRuntimeActionsState() noexcept = default;
FRuntimeActionsState::~FRuntimeActionsState() noexcept { static_cast<void>(Shutdown(Data ? Data->Tick : 0)); }
ERuntimeStatus FRuntimeActionsState::Measure(const FRuntimeActionsConfig& C, std::size_t& Out) noexcept
{
	using namespace RuntimeActionsPreparation;
	if (!C.bHfsmEnabled && !C.bReservationsEnabled) { Out = 0; return ERuntimeStatus::Ready; }
	if (!C.MaxSources || C.MaxSources > 32 || !C.MaxReservedBytes || C.MaxOutputBytes > ActionsMaxFrameBytes ||
		(C.bHfsmEnabled && (!C.MaxMachines || C.MaxMachines > 128 || !C.MaxMachinesPerSource || C.MaxMachinesPerSource > C.MaxMachines ||
		C.MaxBindingsPerMachine > 64 || C.MaxInvocations > 4096 || C.MaxInvocationsPerSource > C.MaxInvocations ||
		C.MaxBindingsPerMachine > C.MaxInvocationsPerSource || C.BeginJournalPerPeer < C.MaxBindingsPerMachine || C.BeginJournalPerPeer > 4096 ||
		!C.MachineStepsPerSource || !C.MachineStepsPerTick || !C.GuardInstructionsPerTick))) { return ERuntimeStatus::InvalidConfiguration; }
	if (C.bReservationsEnabled && !C.Resources) { return ERuntimeStatus::InvalidConfiguration; }
	const auto MachineCount = C.bHfsmEnabled ? C.MaxMachines : 0u;
	const auto Slots = C.bReservationsEnabled ? C.Resources->GetSlotCount() : 0u;
	const auto FrameBytes = RuntimeActionsWire::FrameHeaderBytes + std::size_t(MachineCount) * RuntimeActionsWire::MachineBytes + std::size_t(Slots) * RuntimeActionsWire::ReservationBytes;
	if (FrameBytes > C.MaxOutputBytes) { return ERuntimeStatus::CapacityExceeded; }
	std::size_t Total = sizeof(FRuntimeActionsState) + sizeof(FRuntimeActionsData);
	if (!Charge<FRuntimeActionSource>(Total, C.MaxSources) || !Charge<FRuntimeActionMachine>(Total, MachineCount) ||
		!Charge<FRuntimeActionInvocation>(Total, C.bHfsmEnabled ? C.MaxInvocations : 0u) ||
		!Charge<FRuntimeActionJournalRow>(Total, C.bHfsmEnabled ? std::size_t(C.MaxSources) * C.BeginJournalPerPeer : 0u) ||
		!Charge<std::uint32_t>(Total, std::size_t(MachineCount) * C.MaxBindingsPerMachine) ||
		!Charge<FRuntimeCallbackBinding>(Total, C.bHfsmEnabled ? C.MaxBindingsPerMachine : 0u) ||
		!Charge<FRuntimeCachedGuard>(Total, C.bHfsmEnabled ? 32u : 0u) ||
		!Charge<FRuntimeDeferredAction>(Total, C.bHfsmEnabled ? 2 * C.MaxBindingsPerMachine : 0u) ||
		!Charge<FRuntimeActionLeaseRow>(Total, Slots) || !Charge<Reservations::FReservationSlotSnapshot>(Total, Slots) ||
		!Charge<FRuntimeMachineObservation>(Total, MachineCount) || !Charge<FRuntimeReservationObservation>(Total, Slots) || !Charge<std::byte>(Total, C.MaxOutputBytes))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (C.bHfsmEnabled)
	{
		HFSM::FHfsmPreparationCapacity Capacity;
		if (HFSM::FHfsmInstance::MeasurePreparation(C.MaxBindingsPerMachine, C.MaxReservedBytes, Capacity) != HFSM::EHfsmStatus::Ready ||
			!Charge<std::byte>(Total, (std::size_t(MachineCount) + 1) * (Capacity.ReservedBytes - sizeof(HFSM::FHfsmInstance)))) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (C.bReservationsEnabled)
	{
		Reservations::FReservationPreparation Capacity;
		if (Reservations::FReservationTable::MeasurePreparation(TableConfig(C), C.Resources->GetDefinitions(), Capacity) != Reservations::EReservationStatus::Success ||
			!Charge<std::byte>(Total, Capacity.ReservedBytes - sizeof(Reservations::FReservationTable))) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Total > C.MaxReservedBytes) { return ERuntimeStatus::CapacityExceeded; }
	Out = Total; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeActionsState::Prepare(const FRuntimeActionsConfig& C, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
	const RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>& Programs, const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& Conditions,
	FRuntimeActionsSeeds Seeds) noexcept
{
	std::size_t Bytes = 0; const auto Status = Measure(C, Bytes);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (!Instance || !DirectoryEpoch || !RuntimeActionsPreparation::SeedsValid(Seeds)) { return ERuntimeStatus::InvalidConfiguration; }
	if (!C.bHfsmEnabled && !C.bReservationsEnabled) { Data.reset(); return ERuntimeStatus::Ready; }
	if (C.bHfsmEnabled && !Programs) { return ERuntimeStatus::InvalidConfiguration; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeActionsData>();
	if (!Candidate) { return ERuntimeStatus::AllocationFailure; }
	auto& D = *Candidate; D.Owner = this; D.Config = C; D.Seeds = Seeds; D.Programs = Programs.get(); D.Conditions = Conditions.get();
	const auto Machines = C.bHfsmEnabled ? C.MaxMachines : 0u, Slots = C.bReservationsEnabled ? C.Resources->GetSlotCount() : 0u;
	if (!D.Sources.TryResize(C.MaxSources) || !D.Machines.TryResize(Machines) || !D.Invocations.TryResize(C.bHfsmEnabled ? C.MaxInvocations : 0u) ||
		!D.Begins.TryResize(C.bHfsmEnabled ? std::size_t(C.MaxSources) * C.BeginJournalPerPeer : 0u) || !D.BindingInvocations.TryResize(std::size_t(Machines) * C.MaxBindingsPerMachine) ||
		!D.CallbackBindings.TryResize(C.bHfsmEnabled ? C.MaxBindingsPerMachine : 0u) || !D.CachedGuards.TryResize(C.bHfsmEnabled ? 32u : 0u) ||
		!D.Operations.TryResize(C.bHfsmEnabled ? 2 * C.MaxBindingsPerMachine : 0u) || !D.Leases.TryResize(Slots) || !D.Snapshots.TryResize(Slots) ||
		!D.OutputMachines.TryResize(Machines) || !D.OutputReservations.TryResize(Slots) || !D.Output.TryResize(C.MaxOutputBytes)) { return ERuntimeStatus::AllocationFailure; }
	std::fill(D.BindingInvocations.begin(), D.BindingInvocations.end(), NoActionIndex);
	if (C.bHfsmEnabled && D.CandidateKernel.Prepare(C.MaxBindingsPerMachine, C.MaxReservedBytes) != HFSM::EHfsmStatus::Ready) { return ERuntimeStatus::AllocationFailure; }
	for (auto& Machine : D.Machines)
	{
		if (Machine.Kernel.Prepare(C.MaxBindingsPerMachine, C.MaxReservedBytes) != HFSM::EHfsmStatus::Ready) { return ERuntimeStatus::AllocationFailure; }
	}
	if (C.bReservationsEnabled)
	{
		auto Config = RuntimeActionsPreparation::TableConfig(C); Config.Incarnation = RuntimeActionsPreparation::Issuer();
		if (!Config.Incarnation) { return ERuntimeStatus::GenerationExhausted; }
		const auto Prepared = D.Table.Initialize(Config, C.Resources->GetDefinitions());
		if (Prepared != Reservations::EReservationStatus::Success) { return Prepared == Reservations::EReservationStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration; }
	}
	Data = std::move(Candidate); return ERuntimeStatus::Ready;
}
void FRuntimeActionsState::BeginShutdown() noexcept { if (Data) { Data->bStopping = true; } }
ERuntimeStatus FRuntimeActionsState::Shutdown(std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed) { return ERuntimeStatus::Ready; }
	auto& D = *Data; D.bStopping = true; D.Tick = Tick;
	for (std::uint32_t Index = 0; Index < D.Machines.size(); ++Index) { if (D.Machines[Index].bUsed) { D.Stop(Index, ERuntimeActionCancelReason::Shutdown, false); } }
	D.bClosed = true; return ERuntimeStatus::Ready;
}
void FRuntimeActionsState::OnAgentRemoved(FAgentLogicalKey Key, std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed) { return; }
	Data->Tick = Tick; Data->RemoveSubject(Key);
}
void FRuntimeActionsState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed) { return; }
	auto& D = *Data; D.Tick = Tick;
	for (std::uint32_t Index = 0; Index < D.Machines.size(); ++Index)
	{
		auto& M = D.Machines[Index]; if (!M.bUsed) { continue; }
		if (M.Observation.Key.Subject.Source == Source || M.Peer == Source)
		{
			D.Stop(Index, D.bStopping ? ERuntimeActionCancelReason::Shutdown : ERuntimeActionCancelReason::SourceClosed, M.Observation.Key.Subject.Source == Source);
		}
	}
	for (const auto& Row : D.Leases) { if (Row.Key.Ordinal && Row.Key.Subject.Source == Source) { D.RemoveSubject(Row.Key.Subject); } }
	const auto Slot = D.Source(Source, false);
	if (Slot != NoActionIndex) { D.Sources[Slot].bClosed = true; if (!D.bStopping) { D.DropClosedSource(Slot); } }
}
void FRuntimeActionsState::SetVisiblePrefix(std::uint32_t Prefix) noexcept { if (Data) { Data->VisiblePrefix = Prefix; } }
FRuntimeActionsSeeds FRuntimeActionsState::GetSeeds() const noexcept { return Data ? Data->Seeds : FRuntimeActionsSeeds{}; }
bool FRuntimeActionsState::IsPristine() const noexcept { return !Data || Data->bPristine; }
ERuntimeStatus FRuntimeActionsState::SetSeeds(FRuntimeActionsSeeds Seeds) noexcept
{
	if (!Data || !Data->bPristine || !RuntimeActionsPreparation::SeedsValid(Seeds) || Seeds.NextMachine < Data->Seeds.NextMachine ||
		Seeds.NextLease < Data->Seeds.NextLease || Seeds.NextInvocation < Data->Seeds.NextInvocation || Seeds.NextEvent < Data->Seeds.NextEvent)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Data->Seeds = Seeds; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeActionsState::PreflightSubject(FStageContext& C, FAgentRegistration R, FAgentLogicalKey& Out, std::uint32_t& Slot) const noexcept { return C.PreflightSubject(R, Out, Slot); }
void FRuntimeActionsState::CommitSubject(FStageContext& C, std::uint32_t Slot, FAgentRegistration R, FAgentLogicalKey& Out) noexcept { C.CommitSubject(Slot, R, Out); }
ERuntimeStatus FRuntimeActionsState::ValidateSubject(FStageContext& C, FAgentLogicalKey K) const noexcept { return C.ValidateSubject(K); }
ERuntimeStatus FRuntimeActionsState::RemoveSubject(FStageContext& C, FAgentLogicalKey K) noexcept { return C.RemoveSubject(K); }
bool FRuntimeActionsState::IsSourceConnected(FStageContext& C, FAgentSourceKey K) const noexcept { return C.IsSourceConnected(K); }
EActionDisposition FRuntimeActionsState::ResolveConditions(FStageContext& C, ConditionVM::FConditionBundleKey Key, ConditionVM::FConditionBundleLease& Out) const noexcept
{
	return C.State.ConditionBundles && C.State.ConditionBundles->Find(Key, C.State.ConditionBundleVisiblePrefix, Out) == EConditionBundlePublicationStatus::Ready ? EActionDisposition::Ready : EActionDisposition::InvalidBinding;
}
EBlackboardDisposition FRuntimeActionsState::ValidateGuard(FStageContext& C, FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::uint64_t Program, std::uint64_t Expected, std::uint64_t& Epoch) const noexcept
{
	const auto* P = Bundle ? Bundle->FindProgram(Program) : nullptr;
	if (!P || P->GetResultKind() != ConditionVM::EConditionResultKind::Bool) { return EBlackboardDisposition::InvalidBinding; }
	const auto Bindings = P->GetLayoutBindings();
	if (!Bindings.Agent && !Bindings.Squad && Agent == FRuntimeBoardKey{} && Squad == FRuntimeBoardKey{})
	{
		if (Expected) { return EBlackboardDisposition::StaleRevision; }
		Epoch = 0; return EBlackboardDisposition::Ready;
	}
	return C.State.Blackboard ? C.State.Blackboard->ValidateTrustedGuardContext(Source, Agent, Squad, Bundle, Program, C.Tick(), Expected, Epoch) : EBlackboardDisposition::InvalidBinding;
}
EBlackboardDisposition FRuntimeActionsState::EvaluateGuard(FStageContext& C, FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::uint64_t Program, std::uint32_t Events, std::uint64_t Expected, FRuntimeBlackboardEvaluation& Out) const noexcept
{
	std::uint64_t Epoch = 0; const auto Valid = ValidateGuard(C, Source, Agent, Squad, Bundle, Program, Expected, Epoch);
	if (Valid != EBlackboardDisposition::Ready) { return Valid; }
	const auto* P = Bundle->FindProgram(Program); const auto Bindings = P->GetLayoutBindings();
	if (Bindings.Agent || Bindings.Squad || Agent != FRuntimeBoardKey{} || Squad != FRuntimeBoardKey{})
	{
		return C.State.Blackboard->EvaluateTrustedGuard(Source, Agent, Squad, Bundle, Program, Events, C.Tick(), Expected, Out);
	}
	ConditionVM::FConditionContext Context; Context.PendingEvents = Events;
	FRuntimeBlackboardEvaluation E; E.Program = Program; E.ResultKind = ConditionVM::EConditionResultKind::Bool;
	bool Value = false; E.Diagnostic = P->Evaluate(Context, Value); E.ResultBits = Value ? 1 : 0;
	E.Disposition = E.Diagnostic.Error == ConditionVM::EConditionEvalError::None ? EBlackboardDisposition::Ready : EBlackboardDisposition::EvaluationFailed;
	Out = E; return E.Disposition;
}
}
