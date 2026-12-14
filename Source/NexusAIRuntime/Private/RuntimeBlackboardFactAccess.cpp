#include "RuntimeBlackboardState.h"
#include "RuntimeBlackboardData.h"
#include "AIRuntime/RuntimePlanning.h"
#include <array>
#include <cstdint>
#include <limits>

namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardFactAccess
{
inline constexpr std::size_t MaxFacts = 64;
inline constexpr auto MaxFieldId = std::numeric_limits<Blackboard::FBlackboardKeyId>::max();
bool Overlaps(std::span<const std::byte> Left, std::span<const std::byte> Right) noexcept
{
	if (Left.empty() || Right.empty()) { return false; }
	const auto A = reinterpret_cast<std::uintptr_t>(Left.data());
	const auto B = reinterpret_cast<std::uintptr_t>(Right.data());
	return A <= B ? B - A < Left.size() : A - B < Right.size();
}
bool ReadBool(const Blackboard::FBlackboardLayout& Layout, Blackboard::FBlackboardView View,
	std::uint32_t Field, bool& Out) noexcept
{
	if (Field > MaxFieldId) { return false; }
	const auto* Metadata = Layout.GetKey(static_cast<Blackboard::FBlackboardKeyId>(Field));
	Blackboard::TBlackboardKey<bool> Key;
	return Metadata && Layout.Resolve(Metadata->Name, Key) == Blackboard::EBlackboardAccessError::None
		&& View.Read(Key, Out) == Blackboard::EBlackboardAccessError::None;
}
struct FValidatedContext
{
	std::array<std::uint32_t, 2> Indices{};
	std::array<bool, 2> Used{};
	std::uint64_t BindingMask = 0;
};
EBlackboardDisposition Validate(const FRuntimeBlackboardData* Data, FAgentSourceKey Source, FRuntimeBoardKey Agent,
	FRuntimeBoardKey Squad, const ConditionVM::FConditionBundleLease& Bundle,
	std::span<const FRuntimePlanningFactBinding> Bindings, std::uint64_t RequiredTick,
	std::uint64_t ExpectedEpoch, std::span<const std::byte> OutputBytes, FValidatedContext& Out) noexcept
{
	if (!Data || Data->bClosed) { return EBlackboardDisposition::Closed; }
	if (!Source.Id || !Source.Generation || !Source.Connection
		|| (Agent != FRuntimeBoardKey{} && Agent.Subject.Source != Source)
		|| (Squad != FRuntimeBoardKey{} && Squad.Subject.Source != Source)) { return EBlackboardDisposition::Forbidden; }
	if (Bindings.size() > RuntimeBlackboardFactAccess::MaxFacts) { return EBlackboardDisposition::Capacity; }
	if (RuntimeBlackboardFactAccess::Overlaps(std::as_bytes(Bindings), OutputBytes)) { return EBlackboardDisposition::InvalidBinding; }
	if (!Bundle || !Data->Catalog) { return EBlackboardDisposition::UnknownBundle; }
	ConditionVM::FConditionBundleLease Canonical;
	if (Data->Catalog->Find(Bundle->GetKey(), Data->VisiblePrefix, Canonical) != EConditionBundlePublicationStatus::Ready)
	{ return EBlackboardDisposition::UnknownBundle; }
	if (Canonical.get() != Bundle.get()) { return EBlackboardDisposition::InvalidBinding; }
	if (!RequiredTick || Data->bCollecting || Data->Tick != RequiredTick || !Data->Epoch
		|| (ExpectedEpoch && ExpectedEpoch != Data->Epoch)) { return EBlackboardDisposition::StaleRevision; }
	const std::array<FRuntimeBoardKey, 2> Keys{Agent, Squad};
	const std::array<std::uint32_t, 2> Indices{Data->Find(Agent), Data->Find(Squad)};
	const std::array<const Blackboard::FBlackboardLayout*, 2> Layouts{&Bundle->GetAgentLayout(), &Bundle->GetSquadLayout()};
	std::array<bool, 2> Used{};
	for (std::size_t Index = 0; Index < Keys.size(); ++Index)
	{
		if (Keys[Index] == FRuntimeBoardKey{}) { continue; }
		if (Indices[Index] == UINT32_MAX) { return EBlackboardDisposition::StaleBoard; }
		const auto& Board = Data->Boards[Indices[Index]];
		const auto Kind = Index == 0 ? Blackboard::EBlackboardKind::Agent : Blackboard::EBlackboardKind::Squad;
		if (Board.Kind != Kind || Board.Bundle.get() != Bundle.get() || &Data->Layout(Board) != Layouts[Index])
		{ return EBlackboardDisposition::InvalidBinding; }
		if (Board.Revision.CommitTick != RequiredTick || Board.Revision.Epoch != Data->Epoch)
		{ return EBlackboardDisposition::StaleRevision; }
		if (RuntimeBlackboardFactAccess::Overlaps(Board.Boards[Board.Active].GetView().GetReadBytes(*Layouts[Index]), OutputBytes))
		{ return EBlackboardDisposition::InvalidBinding; }
	}
	FValidatedContext Candidate;
	Candidate.Indices = Indices;
	for (std::size_t Index = 0; Index < Bindings.size(); ++Index)
	{
		const auto& Binding = Bindings[Index];
		if (Binding.Role > EPlanningBoardRole::Squad || Binding.FactBit >= RuntimeBlackboardFactAccess::MaxFacts) { return EBlackboardDisposition::InvalidBinding; }
		const auto Role = static_cast<std::size_t>(Binding.Role);
		if (Indices[Role] == UINT32_MAX) { return EBlackboardDisposition::InvalidBinding; }
		if (Binding.LayoutHash != Layouts[Role]->GetHash()) { return EBlackboardDisposition::InvalidBinding; }
		if (Binding.FieldId > MaxFieldId || (Binding.ValidityFieldId != PlanningNoValidityField && Binding.ValidityFieldId > MaxFieldId))
		{ return EBlackboardDisposition::InvalidBinding; }
		const auto* Value = Layouts[Role]->GetKey(static_cast<Blackboard::FBlackboardKeyId>(Binding.FieldId));
		const auto* Validity = Binding.ValidityFieldId == PlanningNoValidityField ? nullptr
			: Layouts[Role]->GetKey(static_cast<Blackboard::FBlackboardKeyId>(Binding.ValidityFieldId));
		if (!Value || (Binding.ValidityFieldId != PlanningNoValidityField && !Validity)) { return EBlackboardDisposition::InvalidBinding; }
		if (Value->Type != Blackboard::EBlackboardValueType::Bool || (Validity && Validity->Type != Blackboard::EBlackboardValueType::Bool))
		{ return EBlackboardDisposition::TypeMismatch; }
		const auto Bit = std::uint64_t{1} << Binding.FactBit;
		if (Candidate.BindingMask & Bit) { return EBlackboardDisposition::DuplicateField; }
		for (std::size_t Prior = 0; Prior < Index; ++Prior)
		{
			if (Bindings[Prior].Role == Binding.Role && Bindings[Prior].FieldId == Binding.FieldId)
			{ return EBlackboardDisposition::DuplicateField; }
		}
		Candidate.BindingMask |= Bit; Used[Role] = true;
	}
	Candidate.Used = Used;
	Out = Candidate;
	return EBlackboardDisposition::Ready;
}
}
EBlackboardDisposition FRuntimeBlackboardState::ValidateTrustedBoolFactContext(FAgentSourceKey Source,
	FRuntimeBoardKey Agent, FRuntimeBoardKey Squad, const ConditionVM::FConditionBundleLease& Bundle,
	std::span<const FRuntimePlanningFactBinding> Bindings, std::uint64_t RequiredTick) const noexcept
{
	RuntimeBlackboardFactAccess::FValidatedContext Validated;
	return RuntimeBlackboardFactAccess::Validate(Data.get(), Source, Agent, Squad, Bundle, Bindings, RequiredTick, 0, {}, Validated);
}
EBlackboardDisposition FRuntimeBlackboardState::CaptureTrustedBoolFacts(FAgentSourceKey Source, FRuntimeBoardKey Agent,
	FRuntimeBoardKey Squad, const ConditionVM::FConditionBundleLease& Bundle,
	std::span<const FRuntimePlanningFactBinding> Bindings, std::uint64_t RequiredTick,
	std::uint64_t ExpectedEpoch, FRuntimePlanningFactSnapshot& Out) const noexcept
{
	RuntimeBlackboardFactAccess::FValidatedContext Validated;
	const auto Status = RuntimeBlackboardFactAccess::Validate(Data.get(), Source, Agent, Squad, Bundle, Bindings, RequiredTick,
		ExpectedEpoch, std::as_bytes(std::span{&Out, 1}), Validated);
	if (Status != EBlackboardDisposition::Ready) { return Status; }
	const std::array<FRuntimeBoardKey, 2> Keys{Agent, Squad};
	const std::array<const Blackboard::FBlackboardLayout*, 2> Layouts{&Bundle->GetAgentLayout(), &Bundle->GetSquadLayout()};
	FRuntimePlanningFactSnapshot Candidate;
	Candidate.CaptureTick = RequiredTick; Candidate.Epoch = Data->Epoch; Candidate.BindingMask = Validated.BindingMask;
	for (const auto& Binding : Bindings)
	{
		const auto Role = static_cast<std::size_t>(Binding.Role);
		const auto& Board = Data->Boards[Validated.Indices[Role]];
		const auto View = Board.Boards[Board.Active].GetView();
		bool Value = false, Valid = true;
		if (!RuntimeBlackboardFactAccess::ReadBool(*Layouts[Role], View, Binding.FieldId, Value)
			|| (Binding.ValidityFieldId != PlanningNoValidityField
				&& !RuntimeBlackboardFactAccess::ReadBool(*Layouts[Role], View, Binding.ValidityFieldId, Valid)))
		{ return EBlackboardDisposition::InvalidValue; }
		const auto Bit = std::uint64_t{1} << Binding.FactBit;
		if (Value) { Candidate.TrueBits |= Bit; }
		if (Valid) { Candidate.ValidBits |= Bit; }
	}
	for (std::size_t Role = 0; Role < Validated.Used.size(); ++Role)
	{
		if (Validated.Used[Role])
		{
			Candidate.Boards[Candidate.BoardCount++] = {static_cast<EPlanningBoardRole>(Role), Keys[Role], Data->Boards[Validated.Indices[Role]].Revision};
		}
	}
	Out = Candidate;
	return EBlackboardDisposition::Ready;
}
}
