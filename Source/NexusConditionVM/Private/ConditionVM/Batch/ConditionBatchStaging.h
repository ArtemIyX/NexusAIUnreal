#pragma once

#include "ConditionBatchBindings.h"
#include "ConditionBatchPacket.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#endif

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionBatchStaging
{
public:
	[[nodiscard]] static FConditionBatchPacket::FMask Load(const FConditionInstruction& Instruction,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
		FConditionBatchPacket::FMask ActiveLanes = FConditionBatchPacket::AllLanes) noexcept;
	[[nodiscard]] static bool StageColumn(const FConditionInstruction& Instruction,
		std::span<const FConditionContext> Contexts, std::span<std::uint32_t> OutWords) noexcept;

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] static FConditionBatchPacket::FMask Bind(
		const FConditionLayoutBindings& Layouts, FConditionBatchBindings& Inputs) noexcept;
#endif

private:
	template <typename T>
	[[nodiscard]] static bool ReadCheckedColumn(const FConditionInstruction& Instruction,
		std::span<const FConditionContext> Contexts, std::span<std::uint32_t> OutWords) noexcept;

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] static FConditionBatchPacket::FMask BindBoard(const Blackboard::FBlackboardLayout* Layout,
		FConditionBatchPacket::FContexts Contexts, bool bIsSquad, FConditionBatchBindings::FBases& OutBases) noexcept;

	template <typename T>
	[[nodiscard]] static bool ReadBoundWord(const std::byte* Source, std::uint32_t& OutWord) noexcept;

	template <typename T, bool bIsMasked>
	[[nodiscard]] static FConditionBatchPacket::FMask ReadBound(const FConditionInstruction& Instruction,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
		FConditionBatchPacket::FMask ActiveLanes) noexcept;
#endif

	template <typename T>
	[[nodiscard]] static FConditionBatchPacket::FMask Read(const FConditionInstruction& Instruction,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords,
		FConditionBatchPacket::FMask ActiveLanes) noexcept;
};
}