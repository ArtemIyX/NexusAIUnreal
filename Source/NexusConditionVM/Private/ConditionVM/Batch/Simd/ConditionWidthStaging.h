#pragma once

#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/ConditionVmInsights.h"
#include "ConditionWidthBindings.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace Nexus::ConditionVM
{
template <std::size_t LaneCount> class TConditionWidthStaging
{
public:
	using FBindings = TConditionWidthBindings<LaneCount>;
	using FContexts = std::span<const FConditionContext, LaneCount>;
	using FWords = std::array<std::uint32_t, LaneCount>;

	[[nodiscard]] static bool Bind(
		const FConditionLayoutBindings& Layouts, const FContexts Contexts, FBindings& OutBindings) noexcept
	{
		NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_PacketPreflight);
		if (!BindBoard(Layouts.Agent, Contexts, false, OutBindings.Agent)
			|| !BindBoard(Layouts.Squad, Contexts, true, OutBindings.Squad))
		{
			return false;
		}
		if (Layouts.Squad != nullptr)
		{
			OutBindings.bHasSharedSquad = HasSharedBase(OutBindings.Squad);
		}
		return true;
	}

	[[nodiscard]] static bool Load(
		const FConditionInstruction& Instruction, const FBindings& Bindings, FWords& OutWords) noexcept
	{
		NEXUSCONDITIONVM_CPU_DETAIL_SCOPE(NexusConditionVM_BlackboardStaging);
		const bool bIsSquad = Instruction.Opcode >= EConditionOpcode::LoadSquadBool
						   && Instruction.Opcode <= EConditionOpcode::LoadSquadFloat32;
		const typename FBindings::FBases& Bases = bIsSquad ? Bindings.Squad : Bindings.Agent;
		const std::span<const std::byte* const, LaneCount> Sources = Bases;
		const std::span<std::uint32_t, LaneCount> Words = OutWords;
		if (bIsSquad && Bindings.bHasSharedSquad)
		{
			if (!Read(
					Instruction.Opcode, Instruction.Immediate, Sources.template first<1>(), Words.template first<1>()))
			{
				return false;
			}
			OutWords.fill(OutWords.front());
			return true;
		}
		return Read(Instruction.Opcode, Instruction.Immediate, Sources, Words);
	}

private:
	template <std::size_t ReadCount>
	[[nodiscard]] static bool Read(const EConditionOpcode Opcode, const std::size_t Offset,
		const std::span<const std::byte* const, ReadCount> Sources,
		const std::span<std::uint32_t, ReadCount> OutWords) noexcept
	{
		switch (Opcode)
		{
			case EConditionOpcode::LoadAgentBool:
			case EConditionOpcode::LoadSquadBool:
				return ReadBool(Sources, Offset, OutWords);
			case EConditionOpcode::LoadAgentInt32:
			case EConditionOpcode::LoadSquadInt32:
				return ReadWords<false>(Sources, Offset, OutWords);
			case EConditionOpcode::LoadAgentFloat32:
			case EConditionOpcode::LoadSquadFloat32:
				return ReadWords<true>(Sources, Offset, OutWords);
			default:
				return false;
		}
	}

	[[nodiscard]] static bool HasSharedBase(const typename FBindings::FBases& Bases) noexcept
	{
		for (std::size_t Lane = 1; Lane < LaneCount; ++Lane)
		{
			if (Bases[Lane] != Bases.front())
			{
				return false;
			}
		}
		return true;
	}

	[[nodiscard]] static bool BindBoard(const Blackboard::FBlackboardLayout* const Layout, const FContexts Contexts,
		const bool bIsSquad, typename FBindings::FBases& OutBases) noexcept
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
		for (std::size_t Lane = 0; Lane < LaneCount; ++Lane)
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

	template <std::size_t ReadCount>
	[[nodiscard]] static bool ReadBool(const std::span<const std::byte* const, ReadCount> Bases,
		const std::size_t Offset, const std::span<std::uint32_t, ReadCount> OutWords) noexcept
	{
		bool bAreValuesValid = true;
		for (std::size_t Lane = 0; Lane < Bases.size(); ++Lane)
		{
			const std::uint32_t Value = std::to_integer<std::uint32_t>(Bases[Lane][Offset]);
			bAreValuesValid = Value <= 1 && bAreValuesValid;
			OutWords[Lane] = 0U - Value;
		}
		return bAreValuesValid;
	}

	template <bool bIsFloat, std::size_t ReadCount>
	[[nodiscard]] static bool ReadWords(const std::span<const std::byte* const, ReadCount> Bases,
		const std::size_t Offset, const std::span<std::uint32_t, ReadCount> OutWords) noexcept
	{
		static_assert(std::endian::native == std::endian::little);
		bool bAreValuesValid = true;
		for (std::size_t Lane = 0; Lane < Bases.size(); ++Lane)
		{
			std::uint32_t Bits;
			std::memcpy(&Bits, Bases[Lane] + Offset, sizeof(Bits));
			if constexpr (bIsFloat)
			{
				constexpr std::uint32_t ExponentMask = 0x7F800000;
				bAreValuesValid = (Bits & ExponentMask) != ExponentMask && bAreValuesValid;
			}
			OutWords[Lane] = Bits;
		}
		return bAreValuesValid;
	}
};
}
