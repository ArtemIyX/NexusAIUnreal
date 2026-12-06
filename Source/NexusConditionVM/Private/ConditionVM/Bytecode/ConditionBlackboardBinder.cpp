#include "ConditionBlackboardBinder.h"

#include "Blackboard/BlackboardLayout.h"
#include "ConditionInstruction.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace Nexus::ConditionVM
{
FConditionPrepareDiagnostic FConditionBlackboardBinder::Bind(const std::span<FConditionInstruction> Instructions,
	const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Requested,
	FConditionLayoutBindings& OutBound) noexcept
{
	for (FConditionInstruction& Instruction : Instructions)
	{
		const std::optional<Blackboard::EBlackboardValueType> Type = GetLoadType(Instruction.Opcode);
		if (!Type.has_value())
		{
			continue;
		}
		const bool bIsSquad = Instruction.Opcode >= EConditionOpcode::LoadSquadBool
						   && Instruction.Opcode <= EConditionOpcode::LoadSquadFloat32;
		const Blackboard::FBlackboardLayout*& Bound = bIsSquad ? OutBound.Squad : OutBound.Agent;
		if (Bound == nullptr)
		{
			const Blackboard::FBlackboardLayout* const Layout = bIsSquad ? Requested.Squad : Requested.Agent;
			const EConditionPrepareError Error =
				VerifyLayout(Layout, bIsSquad ? Definition.SquadHash : Definition.AgentHash,
					bIsSquad ? Blackboard::EBlackboardKind::Squad : Blackboard::EBlackboardKind::Agent);
			if (Error != EConditionPrepareError::None)
			{
				return {Error, Instruction.Offset, Instruction.Opcode, Instruction.Immediate};
			}
			Bound = Layout;
		}
		const EConditionPrepareError Error = BindLoad(Instruction, *Bound, *Type);
		if (Error != EConditionPrepareError::None)
		{
			return {Error, Instruction.Offset, Instruction.Opcode, Instruction.Immediate};
		}
	}
	return {};
}

std::optional<Blackboard::EBlackboardValueType> FConditionBlackboardBinder::GetLoadType(
	const EConditionOpcode Opcode) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
			return Blackboard::EBlackboardValueType::Bool;
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return Blackboard::EBlackboardValueType::Int32;
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return Blackboard::EBlackboardValueType::Float32;
		default:
			return std::nullopt;
	}
}

EConditionPrepareError FConditionBlackboardBinder::VerifyLayout(const Blackboard::FBlackboardLayout* const Layout,
	const std::optional<Blackboard::FBlackboardLayoutHash>& Hash, const Blackboard::EBlackboardKind Kind) noexcept
{
	if (!Hash.has_value())
	{
		return EConditionPrepareError::MissingExpectedLayoutHash;
	}
	if (Layout == nullptr)
	{
		return EConditionPrepareError::MissingLayout;
	}
	if (!Layout->IsPrepared())
	{
		return EConditionPrepareError::UnpreparedLayout;
	}
	if (Layout->GetKind() != Kind)
	{
		return EConditionPrepareError::LayoutKindMismatch;
	}
	return Layout->GetHash() == *Hash ? EConditionPrepareError::None : EConditionPrepareError::LayoutHashMismatch;
}

EConditionPrepareError FConditionBlackboardBinder::BindLoad(FConditionInstruction& Instruction,
	const Blackboard::FBlackboardLayout& Layout, const Blackboard::EBlackboardValueType Type) noexcept
{
	const Blackboard::FBlackboardOffset Offset = static_cast<Blackboard::FBlackboardOffset>(Instruction.Immediate);
	const std::span<const Blackboard::FBlackboardKeyMetadata> Keys = Layout.GetKeys();
	const std::span<const Blackboard::FBlackboardKeyMetadata>::iterator Found =
		std::lower_bound(Keys.begin(), Keys.end(), Offset, StartsBefore);
	if (Found == Keys.end() || Found->Offset != Offset)
	{
		return EConditionPrepareError::InvalidLoadOffset;
	}
	if (Found->Type != Type)
	{
		return EConditionPrepareError::LoadTypeMismatch;
	}
	const std::size_t Width = Type == Blackboard::EBlackboardValueType::Bool ? 1 : sizeof(std::uint32_t);
	const std::size_t Stride = Layout.GetStride();
	if (Found->Size != Width || Offset > Stride || Width > Stride - Offset)
	{
		return EConditionPrepareError::LoadOutsideLayout;
	}

	bool bIsResolved = false;
	switch (Type)
	{
		case Blackboard::EBlackboardValueType::Bool:
			bIsResolved = Resolve<bool>(Instruction, Layout, *Found);
			break;
		case Blackboard::EBlackboardValueType::Int32:
			bIsResolved = Resolve<std::int32_t>(Instruction, Layout, *Found);
			break;
		case Blackboard::EBlackboardValueType::Float32:
			bIsResolved = Resolve<float>(Instruction, Layout, *Found);
			break;
	}
	return bIsResolved ? EConditionPrepareError::None : EConditionPrepareError::KeyResolutionFailed;
}

template <typename T>
bool FConditionBlackboardBinder::Resolve(FConditionInstruction& Instruction,
	const Blackboard::FBlackboardLayout& Layout, const Blackboard::FBlackboardKeyMetadata& Metadata) noexcept
{
	Blackboard::TBlackboardKey<T>& Key = Instruction.Key.emplace<Blackboard::TBlackboardKey<T>>();
	return Layout.Resolve(Metadata.Name, Key) == Blackboard::EBlackboardAccessError::None;
}

bool FConditionBlackboardBinder::StartsBefore(
	const Blackboard::FBlackboardKeyMetadata& Metadata, const Blackboard::FBlackboardOffset Offset) noexcept
{
	return Metadata.Offset < Offset;
}
}
