#include "AIRuntime/RuntimeHfsmProgram.h"
#include "RuntimeHfsmProgramCodec.h"
#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
namespace RuntimeHfsmPreparation
{
FRuntimeHfsmProgramDiagnostic Invalid(ERuntimeHfsmProgramStatus Status) noexcept { return {Status, {}, {}}; }
bool ValidLimits(const FRuntimeHfsmProgramLimits& L) noexcept
{
	return L.MaxStates && L.MaxStates <= 64 && L.MaxBindings <= 64 && L.MaxTasks <= 64 && L.MaxTransitions <= 128 && L.MaxGuards <= 32 &&
		L.MaxCanonicalBytes && L.MaxCanonicalBytes <= 256 * 1024 && L.MaxPreparedBytes && L.MaxPreparedBytes <= 256 * 1024 &&
		L.MaxColdPeakBytes && L.MaxColdPeakBytes <= 1024 * 1024;
}
bool Aliases(const FRuntimeHfsmProgramInput& I, const void* Out, std::size_t Bytes) noexcept
{
	using RuntimeHfsmCanonical::Overlap;
	if (Overlap(Out, Bytes, I.States.data(), I.States.size_bytes()) || Overlap(Out, Bytes, I.Bindings.data(), I.Bindings.size_bytes()) ||
		Overlap(Out, Bytes, I.Tasks.data(), I.Tasks.size_bytes()) || Overlap(Out, Bytes, I.Transitions.data(), I.Transitions.size_bytes()) ||
		Overlap(Out, Bytes, I.Guards.data(), I.Guards.size_bytes())) { return true; }
	for (const auto& Task : I.Tasks) { if (Overlap(Out, Bytes, Task.Parameters.data(), Task.Parameters.size())) { return true; } }
	return I.Conditions && Overlap(Out, Bytes, I.Conditions->GetCanonicalBytes().data(), I.Conditions->GetCanonicalBytes().size());
}
void Callbacks(std::span<HFSM::FHfsmTask> Tasks, std::span<HFSM::FHfsmGuard> Guards) noexcept
{
	for (auto& Task : Tasks) { Task = {RuntimeActionsTrusted::Enter, RuntimeActionsTrusted::Tick, RuntimeActionsTrusted::Exit}; }
	for (auto& Guard : Guards) { Guard = RuntimeActionsTrusted::Guard; }
}
HFSM::FHfsmPreparationLimits DomainLimits(const FRuntimeHfsmProgramLimits& L) noexcept
{
	HFSM::FHfsmPreparationLimits Result;
	Result.MaxStates = L.MaxStates; Result.MaxBindings = L.MaxBindings; Result.MaxTasks = L.MaxTasks;
	Result.MaxTransitions = L.MaxTransitions; Result.MaxGuards = L.MaxGuards;
	Result.MaxPreparedBytes = L.MaxPreparedBytes; Result.MaxColdPeakBytes = L.MaxColdPeakBytes;
	return Result;
}
FRuntimeHfsmProgramDiagnostic Measure(const FRuntimeHfsmProgramInput& I, const FRuntimeHfsmProgramLimits& L,
	std::size_t ConditionBytes, bool bEnvelope, FRuntimeHfsmProgramCapacity& Out, FRuntimeHfsmProgramStats& Stats) noexcept
{
	if (!ValidLimits(L)) { return Invalid(ERuntimeHfsmProgramStatus::InvalidConfiguration); }
	if (I.States.size() > L.MaxStates || I.Bindings.size() > L.MaxBindings || I.Tasks.size() > L.MaxTasks ||
		I.Transitions.size() > L.MaxTransitions || I.Guards.size() > L.MaxGuards) { return Invalid(ERuntimeHfsmProgramStatus::CapacityExceeded); }
	if (!I.Key.Id || !I.Key.Revision || (I.Guards.empty() != (ConditionBytes == 0)) || ConditionBytes > 128 * 1024)
	{
		return Invalid(ERuntimeHfsmProgramStatus::InvalidInput);
	}
	for (const auto& T : I.Tasks)
	{
		if (T.Kind > ERuntimeHfsmTask::ExternalAction || T.Parameters.size() > ActionParameterBytes ||
			(T.Events & ActionCompletionEvent)) { return Invalid(ERuntimeHfsmProgramStatus::InvalidInput); }
		if (T.Kind == ERuntimeHfsmTask::ExternalAction)
		{
			if (!T.Action || T.Events) { return Invalid(ERuntimeHfsmProgramStatus::InvalidInput); }
		}
		else if (T.Action || !T.Parameters.empty() || (T.Kind == ERuntimeHfsmTask::WaitEvent ? !T.Events : T.Events != 0))
		{
			return Invalid(ERuntimeHfsmProgramStatus::InvalidInput);
		}
	}
	for (const auto& B : I.Bindings) { if (B.Task >= I.Tasks.size()) { return Invalid(ERuntimeHfsmProgramStatus::InvalidInput); } }
	for (const auto& T : I.Transitions)
	{
		if ((T.EventMask & ActionCompletionEvent) || (T.Guard != HFSM::FHfsmLimits::InvalidId && T.Guard >= I.Guards.size()))
		{
			return Invalid(ERuntimeHfsmProgramStatus::InvalidInput);
		}
	}
	std::array<HFSM::FHfsmTask, 64> Tasks;
	std::array<HFSM::FHfsmGuard, 32> Guards;
	Callbacks(std::span{Tasks}.first(I.Tasks.size()), std::span{Guards}.first(I.Guards.size()));
	const HFSM::FHfsmProgramDefinition Definition{I.States, I.Bindings, std::span{Tasks}.first(I.Tasks.size()), std::span{Guards}.first(I.Guards.size()), I.Transitions};
	HFSM::FHfsmPreparationCapacity Domain;
	const auto Diagnostic = HFSM::FHfsmProgram::MeasurePreparation(Definition, DomainLimits(L), Domain);
	if (Diagnostic.Error != HFSM::EHfsmValidationError::None) { return {ERuntimeHfsmProgramStatus::HfsmFailure, Diagnostic, {}}; }
	FRuntimeHfsmProgramStats S;
	S.States = static_cast<std::uint32_t>(I.States.size()); S.Bindings = static_cast<std::uint32_t>(I.Bindings.size());
	S.Tasks = static_cast<std::uint32_t>(I.Tasks.size()); S.Transitions = static_cast<std::uint32_t>(I.Transitions.size()); S.Guards = static_cast<std::uint32_t>(I.Guards.size());
	for (const auto& Binding : I.Bindings) { S.ExternalBindings += I.Tasks[Binding.Task].Kind == ERuntimeHfsmTask::ExternalAction; }
	if (!bEnvelope)
	{
		for (const auto& G : I.Guards)
		{
			const auto* Program = I.Conditions->FindProgram(G.Program);
			if (!Program || Program->GetResultKind() != ConditionVM::EConditionResultKind::Bool)
			{
				FRuntimeHfsmProgramDiagnostic Result{ERuntimeHfsmProgramStatus::ConditionFailure, {}, {}}; Result.Condition.ProgramId = G.Program; return Result;
			}
			const auto Bindings = Program->GetLayoutBindings(); S.bUsesBoards |= Bindings.Agent || Bindings.Squad;
		}
		for (const auto& T : I.Transitions)
		{
			if (T.Guard == HFSM::FHfsmLimits::InvalidId) { continue; }
			const auto Cost = std::uint64_t(I.Conditions->FindProgram(I.Guards[T.Guard].Program)->GetInstructionCount()) * HFSM::FHfsmLimits::MaxDepth;
			if (Cost > UINT64_MAX - S.GuardInstructions) { return Invalid(ERuntimeHfsmProgramStatus::CapacityExceeded); }
			S.GuardInstructions += Cost;
		}
	}
	FRuntimeHfsmProgramCapacity C;
	using namespace RuntimeHfsmCanonical;
	C.CanonicalBytes = HeaderBytes + I.States.size() * StateBytes + I.Bindings.size() * BindingBytes + I.Tasks.size() * TaskBytes +
		I.Transitions.size() * TransitionBytes + I.Guards.size() * GuardBytes + ConditionBytes;
	C.ReservedBytes = RuntimeSupport::SharedAllocationSize<FRuntimeHfsmProgram>() + sizeof(FRuntimeHfsmProgramData) + C.CanonicalBytes +
		I.Tasks.size() * sizeof(FRuntimeOwnedHfsmTask) + I.Bindings.size() * sizeof(HFSM::FHfsmTaskId) + I.Guards.size() * sizeof(FRuntimeOwnedHfsmGuard) +
		Domain.ReservedBytes - sizeof(HFSM::FHfsmProgram);
	C.ColdScratchBytes = Domain.ColdScratchBytes;
	C.ColdPeakBytes = C.ReservedBytes + C.ColdScratchBytes;
	C.AllocationCount = 3 + !I.Tasks.empty() + !I.Bindings.empty() + !I.Guards.empty() + Domain.AllocationCount;
	if (C.CanonicalBytes > L.MaxCanonicalBytes || C.ReservedBytes > L.MaxPreparedBytes || C.ColdPeakBytes > L.MaxColdPeakBytes)
	{
		return Invalid(ERuntimeHfsmProgramStatus::CapacityExceeded);
	}
	Out = C; Stats = S; return {};
}
}
FRuntimeHfsmProgram::FRuntimeHfsmProgram(FConstructionToken) noexcept {}
FRuntimeHfsmProgram::~FRuntimeHfsmProgram() noexcept = default;
FRuntimeHfsmProgramKey FRuntimeHfsmProgram::GetKey() const noexcept { return Data->Key; }
FRuntimeHfsmProgramStats FRuntimeHfsmProgram::GetStats() const noexcept { return Data->Stats; }
std::span<const std::byte> FRuntimeHfsmProgram::GetCanonicalBytes() const noexcept { return Data->Canonical; }
std::size_t FRuntimeHfsmProgram::GetRetainedBytes() const noexcept { return Data->RetainedBytes; }
FRuntimeHfsmProgramDiagnostic FRuntimeHfsmProgram::Measure(const FRuntimeHfsmProgramInput& I, const FRuntimeHfsmProgramLimits& L,
	FRuntimeHfsmProgramCapacity& Out) noexcept
{
	FRuntimeHfsmProgramCapacity Capacity; FRuntimeHfsmProgramStats Stats;
	const auto Result = RuntimeHfsmPreparation::Measure(I, L, I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0, false, Capacity, Stats);
	if (Result.Status != ERuntimeHfsmProgramStatus::Ready) { return Result; }
	if (RuntimeHfsmPreparation::Aliases(I, &Out, sizeof(Out))) { return {ERuntimeHfsmProgramStatus::InvalidInput, {}, {}}; }
	Out = Capacity; return {};
}
FRuntimeHfsmProgramDiagnostic FRuntimeHfsmProgram::Prepare(const FRuntimeHfsmProgramInput& I, const FRuntimeHfsmProgramLimits& L,
	FRuntimeHfsmProgramLease& Out) noexcept
{
	FRuntimeHfsmProgramCapacity Capacity; FRuntimeHfsmProgramStats Stats;
	const auto Result = RuntimeHfsmPreparation::Measure(I, L, I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0, false, Capacity, Stats);
	if (Result.Status != ERuntimeHfsmProgramStatus::Ready) { return Result; }
	if (RuntimeHfsmPreparation::Aliases(I, &Out, sizeof(Out))) { return {ERuntimeHfsmProgramStatus::InvalidInput, {}, {}}; }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeHfsmProgram>(FConstructionToken{});
	if (!Candidate) { return {ERuntimeHfsmProgramStatus::AllocationFailure, {}, {}}; }
	Candidate->Data = RuntimeSupport::TryMakeUnique<FRuntimeHfsmProgramData>();
	if (!Candidate->Data) { return {ERuntimeHfsmProgramStatus::AllocationFailure, {}, {}}; }
	auto& D = *Candidate->Data;
	if (!D.Tasks.TryResize(I.Tasks.size()) || !D.Bindings.TryResize(I.Bindings.size()) || !D.Guards.TryResize(I.Guards.size()) || !D.Canonical.TryResize(Capacity.CanonicalBytes))
	{
		return {ERuntimeHfsmProgramStatus::AllocationFailure, {}, {}};
	}
	for (std::size_t Index = 0; Index < I.Tasks.size(); ++Index)
	{
		const auto& Input = I.Tasks[Index]; auto& Task = D.Tasks[Index]; Task.Kind = Input.Kind; Task.Action = Input.Action; Task.Events = Input.Events;
		Task.ParameterCount = static_cast<std::uint8_t>(Input.Parameters.size()); std::copy(Input.Parameters.begin(), Input.Parameters.end(), Task.Parameters.begin());
	}
	for (std::size_t Index = 0; Index < I.Bindings.size(); ++Index) { D.Bindings[Index] = I.Bindings[Index].Task; }
	for (std::size_t Index = 0; Index < I.Guards.size(); ++Index)
	{
		const auto* Program = I.Conditions->FindProgram(I.Guards[Index].Program); const auto Bindings = Program->GetLayoutBindings();
		D.Guards[Index] = {I.Guards[Index].Program, Program->GetInstructionCount(), Bindings.Agent || Bindings.Squad};
	}
	std::array<HFSM::FHfsmTask, 64> Tasks; std::array<HFSM::FHfsmGuard, 32> Guards;
	RuntimeHfsmPreparation::Callbacks(std::span{Tasks}.first(I.Tasks.size()), std::span{Guards}.first(I.Guards.size()));
	const HFSM::FHfsmProgramDefinition Definition{I.States, I.Bindings, std::span{Tasks}.first(I.Tasks.size()), std::span{Guards}.first(I.Guards.size()), I.Transitions};
	const auto Prepared = D.Kernel.Prepare(Definition, RuntimeHfsmPreparation::DomainLimits(L));
	if (Prepared.Error != HFSM::EHfsmValidationError::None)
	{
		return {Prepared.Error == HFSM::EHfsmValidationError::AllocationFailure ? ERuntimeHfsmProgramStatus::AllocationFailure : ERuntimeHfsmProgramStatus::HfsmFailure, Prepared, {}};
	}
	RuntimeHfsmCanonical::Encode(I, D.Canonical);
	D.Key = I.Key; D.ConditionKey = I.Conditions ? I.Conditions->GetKey() : ConditionVM::FConditionBundleKey{};
	D.Stats = Stats; D.RetainedBytes = Capacity.ReservedBytes;
	D.ConditionsBytes = I.Conditions ? I.Conditions->GetCanonicalBytes().size() : 0;
	D.ConditionsOffset = D.Canonical.size() - D.ConditionsBytes;
	Out = std::move(Candidate); return {};
}
FRuntimeHfsmProgramDiagnostic FRuntimeHfsmProgram::MeasureCanonical(std::span<const std::byte> Bytes, const FRuntimeHfsmProgramLimits& L,
	FRuntimeHfsmProgramCapacity& Out) noexcept
{
	if (!RuntimeHfsmPreparation::ValidLimits(L)) { return {ERuntimeHfsmProgramStatus::InvalidConfiguration, {}, {}}; }
	if (RuntimeHfsmCanonical::Overlap(Bytes.data(), Bytes.size(), &Out, sizeof(Out))) { return {ERuntimeHfsmProgramStatus::InvalidInput, {}, {}}; }
	RuntimeHfsmCanonical::FDecoded Decoded;
	auto Result = RuntimeHfsmCanonical::Parse(Bytes, L, Decoded);
	if (Result.Status != ERuntimeHfsmProgramStatus::Ready) { return Result; }
	FRuntimeHfsmProgramCapacity Capacity; FRuntimeHfsmProgramStats Stats;
	Result = RuntimeHfsmPreparation::Measure(Decoded.Input, L, Decoded.Conditions.size(), true, Capacity, Stats);
	if (Result.Status != ERuntimeHfsmProgramStatus::Ready) { return Result; }
	if (!Decoded.Conditions.empty())
	{
		ConditionVM::FConditionBundleCapacity Condition;
		const auto C = ConditionVM::FConditionBundle::MeasureCanonical(Decoded.Conditions, {}, Condition);
		if (C.Status != ConditionVM::EConditionBundleStatus::Ready) { return {ERuntimeHfsmProgramStatus::ConditionFailure, {}, C}; }
		Capacity.ColdPeakBytes = (std::max)(Condition.ColdPeakBytes, Condition.ReservedBytes + Capacity.ColdPeakBytes);
		Capacity.ColdScratchBytes += Condition.ReservedBytes; Capacity.AllocationCount += Condition.AllocationCount;
	}
	if (Capacity.ColdPeakBytes > L.MaxColdPeakBytes) { return {ERuntimeHfsmProgramStatus::CapacityExceeded, {}, {}}; }
	Out = Capacity; return {};
}
FRuntimeHfsmProgramDiagnostic FRuntimeHfsmProgram::Decode(std::span<const std::byte> Bytes, const FRuntimeHfsmProgramLimits& L,
	FRuntimeHfsmProgramLease& Out) noexcept
{
	FRuntimeHfsmProgramCapacity Capacity;
	const auto Measured = MeasureCanonical(Bytes, L, Capacity);
	if (Measured.Status != ERuntimeHfsmProgramStatus::Ready) { return Measured; }
	if (RuntimeHfsmCanonical::Overlap(Bytes.data(), Bytes.size(), &Out, sizeof(Out))) { return {ERuntimeHfsmProgramStatus::InvalidInput, {}, {}}; }
	RuntimeHfsmCanonical::FDecoded Decoded;
	auto Result = RuntimeHfsmCanonical::Parse(Bytes, L, Decoded);
	if (Result.Status != ERuntimeHfsmProgramStatus::Ready) { return Result; }
	if (!Decoded.Conditions.empty())
	{
		const auto C = ConditionVM::FConditionBundle::Decode(Decoded.Conditions, {}, Decoded.Input.Conditions);
		if (C.Status != ConditionVM::EConditionBundleStatus::Ready)
		{
			return {C.Status == ConditionVM::EConditionBundleStatus::AllocationFailure ? ERuntimeHfsmProgramStatus::AllocationFailure : ERuntimeHfsmProgramStatus::ConditionFailure, {}, C};
		}
	}
	return Prepare(Decoded.Input, L, Out);
}
}
