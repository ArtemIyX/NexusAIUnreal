#include "ConditionBatchStaging.h"

#include "ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVmInsights.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "Blackboard/BlackboardLayout.h"

#include <cstring>
#endif

#include <bit>
#include <limits>
#include <type_traits>
#include <variant>

namespace Nexus::ConditionVM
{
bool FConditionBatchStaging::Load(const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_BlackboardStaging);
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
			return Read<bool>(Instruction, Inputs, OutWords);
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return Read<std::int32_t>(Instruction, Inputs, OutWords);
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return Read<float>(Instruction, Inputs, OutWords);
		default:
			return false;
	}
}

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
bool FConditionBatchStaging::Bind(const FConditionLayoutBindings& Layouts, FConditionBatchBindings& Inputs) noexcept
{
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_PacketPreflight);
	return BindBoard(Layouts.Agent, Inputs.Contexts, false, Inputs.Agent)
		&& BindBoard(Layouts.Squad, Inputs.Contexts, true, Inputs.Squad);
}

bool FConditionBatchStaging::BindBoard(const Blackboard::FBlackboardLayout* const Layout,
	const FConditionBatchPacket::FContexts Contexts, const bool bIsSquad,
	FConditionBatchBindings::FBases& OutBases) noexcept
{
	if (Layout == nullptr)
	{
		return true;
	}
	const std::size_t Stride = Layout->GetStride();
	if (Stride == 0)
	{
		return false;
	}
	for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
	{
		const Blackboard::FBlackboardView& View = bIsSquad ? Contexts[Lane].Squad : Contexts[Lane].Agent;
		const std::span<const std::byte> Bytes = View.GetReadBytes(*Layout);
		if (Bytes.size() != Stride)
		{
			return false;
		}
		OutBases[Lane] = Bytes.data();
	}
	return true;
}

template <typename T>
bool FConditionBatchStaging::Read(const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs,
	FConditionBatchPacket::FWords& OutWords) noexcept
{
	static_assert(std::endian::native == std::endian::little);
	const bool bIsSquad = Instruction.Opcode >= EConditionOpcode::LoadSquadBool
					   && Instruction.Opcode <= EConditionOpcode::LoadSquadFloat32;
	const FConditionBatchBindings::FBases& Bases = bIsSquad ? Inputs.Squad : Inputs.Agent;
	// Preparation proved the typed operand fits this exact layout and packet preflight verified every full stride.
	const std::size_t Offset = Instruction.Immediate;
	bool bAreValuesValid = true;
	for (std::size_t Lane = 0; Lane < Bases.size(); ++Lane)
	{
		const std::byte* const Source = Bases[Lane] + Offset;
		if constexpr (std::is_same_v<T, bool>)
		{
			const std::uint32_t Value = std::to_integer<std::uint32_t>(*Source);
			bAreValuesValid = Value <= 1 && bAreValuesValid;
			OutWords[Lane] = 0U - Value;
		}
		else
		{
			std::uint32_t Bits;
			std::memcpy(&Bits, Source, sizeof(Bits));
			if constexpr (std::is_same_v<T, float>)
			{
				constexpr std::uint32_t ExponentMask = 0x7F800000;
				bAreValuesValid = (Bits & ExponentMask) != ExponentMask && bAreValuesValid;
			}
			OutWords[Lane] = Bits;
		}
	}
	return bAreValuesValid;
}
#else
template <typename T>
bool FConditionBatchStaging::Read(const FConditionInstruction& Instruction,
	const FConditionBatchPacket::FContexts Contexts, FConditionBatchPacket::FWords& OutWords) noexcept
{
	return ReadCheckedColumn<T>(Instruction, Contexts, OutWords);
}
#endif

bool FConditionBatchStaging::StageColumn(const FConditionInstruction& Instruction,
	const std::span<const FConditionContext> Contexts, const std::span<std::uint32_t> OutWords) noexcept
{
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
			return ReadCheckedColumn<bool>(Instruction, Contexts, OutWords);
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return ReadCheckedColumn<std::int32_t>(Instruction, Contexts, OutWords);
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return ReadCheckedColumn<float>(Instruction, Contexts, OutWords);
		default:
			return false;
	}
}

template <typename T>
bool FConditionBatchStaging::ReadCheckedColumn(const FConditionInstruction& Instruction,
	const std::span<const FConditionContext> Contexts, const std::span<std::uint32_t> OutWords) noexcept
{
	const bool bIsSquad = Instruction.Opcode >= EConditionOpcode::LoadSquadBool
					   && Instruction.Opcode <= EConditionOpcode::LoadSquadFloat32;
	const Blackboard::TBlackboardKey<T>& Key = std::get<Blackboard::TBlackboardKey<T>>(Instruction.Key);
	for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
	{
		const FConditionContext& Context = Contexts[Lane];
		const Blackboard::FBlackboardView& View = bIsSquad ? Context.Squad : Context.Agent;
		T Value{};
		if (View.Read(Key, Value) != Blackboard::EBlackboardAccessError::None)
		{
			return false;
		}
		if constexpr (std::is_same_v<T, bool>)
		{
			OutWords[Lane] = Value ? std::numeric_limits<std::uint32_t>::max() : 0;
		}
		else
		{
			OutWords[Lane] = std::bit_cast<std::uint32_t>(Value);
		}
	}
	return true;
}
}
