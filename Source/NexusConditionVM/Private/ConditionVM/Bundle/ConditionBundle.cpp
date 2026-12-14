#include "ConditionVM/ConditionBundle.h"
#include "ConditionBundleCodec.h"
#include <algorithm>
#include <limits>

namespace Nexus::ConditionVM
{
namespace ConditionBundlePreparationDetail
{
FConditionBundleDiagnostic Error(EConditionBundleStatus Status) noexcept { FConditionBundleDiagnostic D; D.Status = Status; return D; }
FConditionBundleDiagnostic LayoutError(Blackboard::EBlackboardKind Kind, Blackboard::FBlackboardLayoutDiagnostic Result) noexcept
{
	FConditionBundleDiagnostic D; D.Status = Result.Error == Blackboard::EBlackboardLayoutError::AllocationFailure ? EConditionBundleStatus::AllocationFailure : EConditionBundleStatus::LayoutFailure;
	D.LayoutKind = Kind; D.Layout = Result; return D;
}
FConditionBundleDiagnostic ProgramError(std::uint64_t Id, FConditionPrepareDiagnostic Result) noexcept
{
	FConditionBundleDiagnostic D; D.Status = Result.Error == EConditionPrepareError::AllocationFailure ? EConditionBundleStatus::AllocationFailure : EConditionBundleStatus::ProgramFailure;
	D.ProgramId = Id; D.Program = Result; return D;
}
Blackboard::FBlackboardLayoutDefinition Definition(Blackboard::EBlackboardKind Kind, std::span<const Blackboard::FBlackboardKeyDefinition> Keys, const FConditionBundleLimits& Limits) noexcept
{
	return {Kind, Keys, {Limits.MaxFieldsPerLayout, Limits.MaxAgentBytes, Limits.MaxSquadBytes, Limits.MaxPreparedBytes}};
}
bool Add(std::size_t& Total, std::size_t Extra, std::size_t Limit) noexcept
{
	if (Total > Limit || Extra > Limit - Total) { return false; } Total += Extra; return true;
}
}
FConditionBundle::~FConditionBundle() = default;
FConditionBundleDiagnostic FConditionBundle::Measure(const FConditionBundleInput& Input, const FConditionBundleLimits& Limits, FConditionBundleCapacity& Out) noexcept
{
	using ConditionBundlePreparationDetail::Error;
	if (!ConditionBundleCodecDetail::ValidLimits(Limits)) { return Error(EConditionBundleStatus::InvalidConfiguration); }
	if (Input.Key.Id == 0 || Input.Key.Revision == 0) { return Error(EConditionBundleStatus::InvalidInput); }
	if (Input.AgentFields.size() > Limits.MaxFieldsPerLayout || Input.SquadFields.size() > Limits.MaxFieldsPerLayout || Input.Programs.size() > Limits.MaxPrograms) { return Error(EConditionBundleStatus::CapacityExceeded); }
	Blackboard::FBlackboardPreparation Agent, Squad;
	const auto A = Blackboard::FBlackboardLayout::MeasurePreparation(ConditionBundlePreparationDetail::Definition(Blackboard::EBlackboardKind::Agent, Input.AgentFields, Limits), Agent);
	if (A.Error != Blackboard::EBlackboardLayoutError::None) { return ConditionBundlePreparationDetail::LayoutError(Blackboard::EBlackboardKind::Agent, A); }
	const auto S = Blackboard::FBlackboardLayout::MeasurePreparation(ConditionBundlePreparationDetail::Definition(Blackboard::EBlackboardKind::Squad, Input.SquadFields, Limits), Squad);
	if (S.Error != Blackboard::EBlackboardLayoutError::None) { return ConditionBundlePreparationDetail::LayoutError(Blackboard::EBlackboardKind::Squad, S); }
	std::size_t Names = 0, Canonical = ConditionBundleCodecDetail::HeaderBytes, Total = RuntimeSupport::SharedAllocationSize<FConditionBundle>();
	std::size_t Allocations = 2 + Agent.AllocationCount + Squad.AllocationCount;
	if (!ConditionBundlePreparationDetail::Add(Total, Agent.ReservedBytes - sizeof(Blackboard::FBlackboardLayout), Limits.MaxPreparedBytes)
		|| !ConditionBundlePreparationDetail::Add(Total, Squad.ReservedBytes - sizeof(Blackboard::FBlackboardLayout), Limits.MaxPreparedBytes)) { return Error(EConditionBundleStatus::CapacityExceeded); }
	for (auto Fields : {Input.AgentFields, Input.SquadFields})
	{
		for (const auto& Field : Fields)
		{
			if (!ConditionBundlePreparationDetail::Add(Names, Field.Name.size(), Limits.MaxNameBytes)
				|| !ConditionBundlePreparationDetail::Add(Canonical, ConditionBundleCodecDetail::FieldBytes + Field.Name.size(), Limits.MaxCanonicalBytes)) { return Error(EConditionBundleStatus::CapacityExceeded); }
		}
	}
	for (std::size_t Index = 0; Index < Input.Programs.size(); ++Index)
	{
		const auto& P = Input.Programs[Index];
		if (P.Id == 0) { return Error(EConditionBundleStatus::InvalidInput); }
		for (std::size_t Previous = 0; Previous < Index; ++Previous) { if (Input.Programs[Previous].Id == P.Id) { return Error(EConditionBundleStatus::InvalidInput); } }
		FConditionPreparation Capacity; const auto Diagnostic = FConditionProgram::MeasurePreparation(P.Definition, Capacity);
		if (Diagnostic.Error != EConditionPrepareError::None) { return ConditionBundlePreparationDetail::ProgramError(P.Id, Diagnostic); }
		if (!ConditionBundlePreparationDetail::Add(Total, Capacity.ReservedBytes - sizeof(FConditionProgram), Limits.MaxPreparedBytes)
			|| !ConditionBundlePreparationDetail::Add(Canonical, ConditionBundleCodecDetail::ProgramBytes + P.Definition.Bytes.size(), Limits.MaxCanonicalBytes)) { return Error(EConditionBundleStatus::CapacityExceeded); }
		Allocations += Capacity.AllocationCount;
	}
	if (!ConditionBundlePreparationDetail::Add(Total, Canonical, Limits.MaxPreparedBytes)) { return Error(EConditionBundleStatus::CapacityExceeded); }
	Out = {Canonical, Total, Total, Allocations}; return {};
}
FConditionBundleDiagnostic FConditionBundle::Prepare(const FConditionBundleInput& Input, const FConditionBundleLimits& Limits, FConditionBundleLease& Out) noexcept
{
	FConditionBundleCapacity Capacity; const auto Measured = Measure(Input, Limits, Capacity);
	if (Measured.Status != EConditionBundleStatus::Ready) { return Measured; }
	auto Candidate = RuntimeSupport::TryMakeShared<FConditionBundle>(FConstructionToken{});
	if (!Candidate) { return ConditionBundlePreparationDetail::Error(EConditionBundleStatus::AllocationFailure); }
	const auto A = Candidate->AgentLayout.Prepare(ConditionBundlePreparationDetail::Definition(Blackboard::EBlackboardKind::Agent, Input.AgentFields, Limits));
	if (A.Error != Blackboard::EBlackboardLayoutError::None) { return ConditionBundlePreparationDetail::LayoutError(Blackboard::EBlackboardKind::Agent, A); }
	const auto S = Candidate->SquadLayout.Prepare(ConditionBundlePreparationDetail::Definition(Blackboard::EBlackboardKind::Squad, Input.SquadFields, Limits));
	if (S.Error != Blackboard::EBlackboardLayoutError::None) { return ConditionBundlePreparationDetail::LayoutError(Blackboard::EBlackboardKind::Squad, S); }
	Candidate->Key = Input.Key; Candidate->Stats.AgentFields = Input.AgentFields.size(); Candidate->Stats.SquadFields = Input.SquadFields.size();
	Candidate->Stats.ProgramCount = Input.Programs.size();
	std::uint64_t PreviousId = 0;
	for (std::size_t Index = 0; Index < Input.Programs.size(); ++Index)
	{
		const FConditionBundleProgramInput* Next = nullptr;
		for (const auto& P : Input.Programs) { if (P.Id > PreviousId && (!Next || P.Id < Next->Id)) { Next = &P; } }
		const auto& D = Next->Definition;
		if ((D.AgentHash && *D.AgentHash != Candidate->AgentLayout.GetHash()) || (D.SquadHash && *D.SquadHash != Candidate->SquadLayout.GetHash()))
		{
			return ConditionBundlePreparationDetail::ProgramError(Next->Id, {EConditionPrepareError::LayoutHashMismatch});
		}
		auto& P = Candidate->Slots[Index].Program;
		const auto Status = P.Prepare(D, Candidate->GetLayouts());
		if (Status.Error != EConditionPrepareError::None) { return ConditionBundlePreparationDetail::ProgramError(Next->Id, Status); }
		Candidate->Programs[Index] = {Next->Id, P.GetResultKind(), P.GetInstructionCount(), P.GetMaxStackDepth(), D.Bytes.size(), P.GetLayoutBindings()};
		Candidate->Stats.InstructionCount += P.GetInstructionCount(); PreviousId = Next->Id;
	}
	if (!Candidate->Canonical.TryResize(Capacity.CanonicalBytes)) { return ConditionBundlePreparationDetail::Error(EConditionBundleStatus::AllocationFailure); }
	ConditionBundleCodecDetail::FWriter W{Candidate->Canonical};
	const auto AgentBytes = ConditionBundleCodecDetail::LayoutBytes(Candidate->AgentLayout), SquadBytes = ConditionBundleCodecDetail::LayoutBytes(Candidate->SquadLayout);
	W.Put(ConditionBundleCodecDetail::Magic, 4); W.Put(ConditionBundleFormatVersion, 2); W.Put(0, 2); W.Put(Capacity.CanonicalBytes, 4);
	W.Put(Input.Key.Id, 8); W.Put(Input.Key.Revision, 8); W.Put(Blackboard::FBlackboardAbi::Version, 2); W.Put(FConditionAbi::Version, 2);
	W.Put(Input.AgentFields.size(), 2); W.Put(Input.SquadFields.size(), 2); W.Put(Input.Programs.size(), 2); W.Put(0, 2);
	W.Put(Candidate->AgentLayout.GetStride(), 2); W.Put(Candidate->SquadLayout.GetStride(), 2);
	W.Put(Candidate->AgentLayout.GetHash(), 4); W.Put(Candidate->SquadLayout.GetHash(), 4);
	W.Put(AgentBytes, 4); W.Put(SquadBytes, 4); W.Put(Capacity.CanonicalBytes - ConditionBundleCodecDetail::HeaderBytes - AgentBytes - SquadBytes, 4);
	ConditionBundleCodecDetail::WriteLayout(W, Candidate->AgentLayout); ConditionBundleCodecDetail::WriteLayout(W, Candidate->SquadLayout);
	for (std::size_t Index = 0; Index < Input.Programs.size(); ++Index)
	{
		const auto Id = Candidate->Programs[Index].Id;
		const auto P = std::find_if(Input.Programs.begin(), Input.Programs.end(), [&](const auto& V) { return V.Id == Id; });
		const auto& D = P->Definition;
		W.Put(Id, 8); W.Put(D.Version, 2); W.Put(static_cast<std::uint8_t>(D.ResultKind), 1);
		W.Put((D.AgentHash ? 1 : 0) | (D.SquadHash ? 2 : 0), 1); W.Put(D.AgentHash.value_or(0), 4); W.Put(D.SquadHash.value_or(0), 4); W.Put(D.Bytes.size(), 4);
		Candidate->Slots[Index].ByteOffset = W.Offset; Candidate->Slots[Index].ByteCount = D.Bytes.size(); W.Raw(D.Bytes);
	}
	for (const auto* Layout : {&Candidate->AgentLayout, &Candidate->SquadLayout}) { for (const auto& Field : Layout->GetKeys()) { Candidate->Stats.NameBytes += Field.Name.size(); } }
	Candidate->Stats.CanonicalBytes = Capacity.CanonicalBytes; Candidate->Stats.RetainedBytes = RuntimeSupport::SharedAllocationSize<FConditionBundle>() + Candidate->Canonical.capacity();
	Candidate->Stats.RetainedBytes += Candidate->AgentLayout.GetPreparedStorageBytes() + Candidate->SquadLayout.GetPreparedStorageBytes() - 2 * sizeof(Blackboard::FBlackboardLayout);
	for (std::size_t Index = 0; Index < Input.Programs.size(); ++Index) { Candidate->Stats.RetainedBytes += Candidate->Slots[Index].Program.GetPreparedStorageBytes() - sizeof(FConditionProgram); }
	Candidate->Stats.AllocationCount = Capacity.AllocationCount;
	Out = FConditionBundleLease(std::move(Candidate)); return {};
}
const FConditionProgram* FConditionBundle::FindProgram(std::uint64_t Id) const noexcept
{
	for (std::size_t Index = 0; Index < Stats.ProgramCount; ++Index) { if (Programs[Index].Id == Id) { return &Slots[Index].Program; } } return nullptr;
}
std::span<const std::byte> FConditionBundle::GetProgramBytecode(std::uint64_t Id) const noexcept
{
	for (std::size_t Index = 0; Index < Stats.ProgramCount; ++Index) { if (Programs[Index].Id == Id) { return std::span<const std::byte>{Canonical}.subspan(Slots[Index].ByteOffset, Slots[Index].ByteCount); } } return {};
}
}
