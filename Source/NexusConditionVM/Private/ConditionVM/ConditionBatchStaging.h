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
	[[nodiscard]] static bool Load(const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs,
		FConditionBatchPacket::FWords& OutWords) noexcept;

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] static bool Bind(const FConditionLayoutBindings& Layouts, FConditionBatchBindings& Inputs) noexcept;
#endif

private:
#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	[[nodiscard]] static bool BindBoard(const Blackboard::FBlackboardLayout* Layout,
		FConditionBatchPacket::FContexts Contexts, bool bIsSquad, FConditionBatchBindings::FBases& OutBases) noexcept;
#endif
	template <typename T>
	[[nodiscard]] static bool Read(const FConditionInstruction& Instruction, FConditionBatchPacket::FInputs Inputs,
		FConditionBatchPacket::FWords& OutWords) noexcept;
};
}
