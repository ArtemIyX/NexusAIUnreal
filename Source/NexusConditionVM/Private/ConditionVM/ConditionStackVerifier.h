#pragma once

#include "ConditionStackState.h"
#include "ConditionVM/Data/Enums/ConditionResultKind.h"
#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"

#include <array>
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionStackVerifier
{
public:
	[[nodiscard]] static FConditionPrepareDiagnostic Verify(std::span<const FConditionInstruction> Instructions,
		EConditionResultKind ResultKind, FConditionStackDepth& OutMaxDepth) noexcept;

private:
	using FIncoming = std::array<FConditionStackState, FConditionAbi::MaxInstructions>;
	static constexpr FConditionStackDepth Unary = 1;
	static constexpr FConditionStackDepth Binary = 2;

	[[nodiscard]] static EConditionPrepareError Apply(
		const FConditionInstruction& Instruction, EConditionValueType ReturnType, FConditionStackState& State) noexcept;
	[[nodiscard]] static EConditionPrepareError Push(FConditionStackState& State, EConditionValueType Type) noexcept;
	[[nodiscard]] static EConditionPrepareError ApplyTyped(
		FConditionStackState& State, EConditionValueType Type, FConditionStackDepth Arity) noexcept;
	[[nodiscard]] static EConditionPrepareError ApplyComparison(
		FConditionStackState& State, EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static FConditionPrepareDiagnostic Propagate(const FConditionInstruction& Instruction,
		FConditionInstructionIndex Index, const FConditionStackState& Source, FIncoming& Incoming) noexcept;
	[[nodiscard]] static bool Merge(const FConditionStackState& Source, FConditionStackState& Destination) noexcept;
};
}
