#include "ConditionBatchStaging.h"

#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/ConditionVmInsights.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "Blackboard/BlackboardLayout.h"

#include <algorithm>
#include <cstring>
#include <functional>
#endif

#include <bit>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <limits>
#include <type_traits>
#include <variant>

namespace Nexus::ConditionVM
{
FConditionBatchPacket::FMask FConditionBatchStaging::Load(const FConditionInstruction& Instruction,
	FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
	const FConditionBatchPacket::FMask ActiveLanes) noexcept
{
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_BlackboardStaging);
	switch (Instruction.Opcode)
	{
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadSquadBool:
			return Read<bool>(Instruction, Inputs, OutWords, ActiveLanes);
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadSquadInt32:
			return Read<std::int32_t>(Instruction, Inputs, OutWords, ActiveLanes);
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadFloat32:
			return Read<float>(Instruction, Inputs, OutWords, ActiveLanes);
		default:
			return FConditionBatchPacket::AllLanes;
	}
}

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
FConditionBatchPacket::FMask FConditionBatchStaging::Bind(
	const FConditionLayoutBindings& Layouts, FConditionBatchBindings& Inputs) noexcept
{
	NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_PacketPreflight);
	const FConditionBatchPacket::FMask AgentFailures = BindBoard(Layouts.Agent, Inputs.Contexts, false, Inputs.Agent);
	const FConditionBatchPacket::FMask SquadFailures = BindBoard(Layouts.Squad, Inputs.Contexts, true, Inputs.Squad);
	Inputs.SharedSquad = nullptr;
	if (Layouts.Squad != nullptr && SquadFailures == 0
		&& std::adjacent_find(Inputs.Squad.begin(), Inputs.Squad.end(), std::not_equal_to<const std::byte*>{})
			   == Inputs.Squad.end())
	{
		Inputs.SharedSquad = Inputs.Squad.front();
	}
	Inputs.FailedLanes = AgentFailures | SquadFailures;
	return Inputs.FailedLanes;
}

FConditionBatchPacket::FMask FConditionBatchStaging::BindBoard(const Blackboard::FBlackboardLayout* const Layout,
	const FConditionBatchPacket::FContexts Contexts, const bool bIsSquad,
	FConditionBatchBindings::FBases& OutBases) noexcept
{
	if (Layout == nullptr)
	{
		return 0;
	}
	const std::size_t Stride = Layout->GetStride();
	if (Stride == 0)
	{
		return FConditionBatchPacket::AllLanes;
	}
	FConditionBatchPacket::FMask FailedLanes = 0;
	for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
	{
		const Blackboard::FBlackboardView& View = bIsSquad ? Contexts[Lane].Squad : Contexts[Lane].Agent;
		const std::span<const std::byte> Bytes = View.GetReadBytes(*Layout);
		if (Bytes.size() != Stride)
		{
			FailedLanes |= FConditionBatchPacket::LaneBit(Lane);
			continue;
		}
		OutBases[Lane] = Bytes.data();
	}
	return FailedLanes;
}

template <typename T>
FConditionBatchPacket::FMask FConditionBatchStaging::Read(const FConditionInstruction& Instruction,
	FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
	const FConditionBatchPacket::FMask ActiveLanes) noexcept
{
	if (ActiveLanes == FConditionBatchPacket::AllLanes)
	{
		return ReadBound<T, false>(Instruction, Inputs, OutWords, ActiveLanes);
	}
	return ReadBound<T, true>(Instruction, Inputs, OutWords, ActiveLanes);
}

template <typename T, bool bIsMasked>
FConditionBatchPacket::FMask FConditionBatchStaging::ReadBound(const FConditionInstruction& Instruction,
	FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
	const FConditionBatchPacket::FMask ActiveLanes) noexcept
{
	static_assert(std::endian::native == std::endian::little);
	const bool bIsSquad = Instruction.Opcode >= EConditionOpcode::LoadSquadBool
					   && Instruction.Opcode <= EConditionOpcode::LoadSquadFloat32;
	const FConditionBatchBindings::FBases& Bases = bIsSquad ? Inputs.Squad : Inputs.Agent;
	// Preparation proved the offset fits. Packet preflight proved the full stride for each active lane.
	const std::size_t Offset = Instruction.Immediate;
	if (bIsSquad && Inputs.SharedSquad != nullptr)
	{
		std::uint32_t Word;
		const bool bIsValid = ReadBoundWord<T>(Inputs.SharedSquad + Offset, Word);
		OutWords.fill(bIsValid ? Word : 0);
		return bIsValid ? 0 : ActiveLanes;
	}
	FConditionBatchPacket::FMask FailedLanes = 0;
	for (std::size_t Lane = 0; Lane < Bases.size(); ++Lane)
	{
		const FConditionBatchPacket::FMask LaneBit = FConditionBatchPacket::LaneBit(Lane);
		if constexpr (bIsMasked)
		{
			if ((ActiveLanes & LaneBit) == 0)
			{
				OutWords[Lane] = 0;
				continue;
			}
		}
		const std::byte* const Source = Bases[Lane] + Offset;
		std::uint32_t Bits;
		const bool bIsValid = ReadBoundWord<T>(Source, Bits);
		FailedLanes |= static_cast<FConditionBatchPacket::FMask>(!bIsValid) * LaneBit;
		OutWords[Lane] = bIsValid ? Bits : 0;
	}
	return FailedLanes;
}
template <typename T>
bool FConditionBatchStaging::ReadBoundWord(const std::byte* const Source, std::uint32_t& OutWord) noexcept
{
	static_assert(std::endian::native == std::endian::little);
	if constexpr (std::is_same_v<T, bool>)
	{
		const std::uint32_t Value = std::to_integer<std::uint32_t>(*Source);
		OutWord = 0U - Value;
		return Value <= 1;
	}
	else
	{
		std::memcpy(&OutWord, Source, sizeof(OutWord));
		if constexpr (std::is_same_v<T, float>)
		{
			constexpr std::uint32_t ExponentMask = 0x7F800000;
			return (OutWord & ExponentMask) != ExponentMask;
		}
		else
		{
			return true;
		}
	}
}
#else
template <typename T>
FConditionBatchPacket::FMask FConditionBatchStaging::Read(const FConditionInstruction& Instruction,
	const FConditionBatchPacket::FContexts Contexts, FConditionBatchPacket::FWords& OutWords,
	const FConditionBatchPacket::FMask ActiveLanes) noexcept
{
	NEXUS_CHECKF(ActiveLanes == FConditionBatchPacket::AllLanes, "Staging requires a full condition packet");
	static_cast<void>(ActiveLanes);
	return ReadCheckedColumn<T>(Instruction, Contexts, OutWords) ? 0 : FConditionBatchPacket::AllLanes;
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