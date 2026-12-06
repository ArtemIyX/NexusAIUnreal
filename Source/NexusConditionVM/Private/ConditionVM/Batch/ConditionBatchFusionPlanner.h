#pragma once

#include "ConditionBatchFusion.h"
#include "ConditionVM/ConditionAbi.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <span>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;
enum class EConditionValueType : std::uint8_t;

class FConditionBatchFusionPlanner
{
public:
	[[nodiscard]] static FConditionInstructionIndex Mark(std::span<FConditionInstruction> Instructions) noexcept;

private:
	[[nodiscard]] static EConditionBatchFusion SelectPair(std::span<const FConditionInstruction> Instructions) noexcept;
	[[nodiscard]] static EConditionBatchFusion GetCompareFusion(EConditionValueType Type) noexcept;
	[[nodiscard]] static bool IsLoad(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static bool IsProducer(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static bool IsBoolProducer(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static bool IsBoolLogic(EConditionOpcode Opcode) noexcept;
};
}
