#pragma once

#include "Blackboard/Data/Enums/BlackboardKind.h"
#include "Blackboard/Data/Enums/BlackboardValueType.h"
#include "ConditionVM/Data/Structs/ConditionLayoutBindings.h"
#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"
#include "ConditionVM/Data/Structs/ConditionProgramDefinition.h"

#include <optional>
#include <span>

namespace Nexus::Blackboard
{
struct FBlackboardKeyMetadata;
}

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionBlackboardBinder
{
public:
	[[nodiscard]] static FConditionPrepareDiagnostic Bind(std::span<FConditionInstruction> Instructions,
		const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Requested,
		FConditionLayoutBindings& OutBound) noexcept;

private:
	[[nodiscard]] static std::optional<Blackboard::EBlackboardValueType> GetLoadType(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static EConditionPrepareError VerifyLayout(const Blackboard::FBlackboardLayout* Layout,
		const std::optional<Blackboard::FBlackboardLayoutHash>& Hash, Blackboard::EBlackboardKind Kind) noexcept;
	[[nodiscard]] static EConditionPrepareError BindLoad(FConditionInstruction& Instruction,
		const Blackboard::FBlackboardLayout& Layout, Blackboard::EBlackboardValueType Type) noexcept;
	[[nodiscard]] static bool StartsBefore(
		const Blackboard::FBlackboardKeyMetadata& Metadata, Blackboard::FBlackboardOffset Offset) noexcept;

	template <typename T>
	[[nodiscard]] static bool Resolve(FConditionInstruction& Instruction, const Blackboard::FBlackboardLayout& Layout,
		const Blackboard::FBlackboardKeyMetadata& Metadata) noexcept;
};
}
