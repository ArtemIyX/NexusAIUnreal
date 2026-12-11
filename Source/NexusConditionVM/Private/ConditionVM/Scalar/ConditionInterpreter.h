#pragma once

#include "ConditionVM/Data/Structs/ConditionContext.h"
#include "ConditionVM/Data/Structs/ConditionTraceEntry.h"
#include "ConditionVM/Data/Structs/ConditionTraceResult.h"

#include <array>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionInterpreter
{
public:
	explicit FConditionInterpreter(const FConditionContext& InContext) noexcept;

	[[nodiscard]] FConditionEvalDiagnostic Evaluate(
		std::span<const FConditionInstruction> Instructions, FConditionValue& OutValue) noexcept;
	[[nodiscard]] FConditionTraceResult EvaluateTraced(std::span<const FConditionInstruction> Instructions,
		FConditionValue& OutValue, std::span<FConditionTraceEntry> Trace) noexcept;

private:
	template <bool bIsTraced>
	[[nodiscard]] FConditionTraceResult Run(std::span<const FConditionInstruction> Instructions,
		FConditionValue& OutValue, std::span<FConditionTraceEntry> Trace) noexcept;
	[[nodiscard]] FConditionEvalDiagnostic Step(
		const FConditionInstruction& Instruction, FConditionInstructionIndex& Next) noexcept;
	[[nodiscard]] FConditionTraceEntry MakeTraceEntry(const FConditionInstruction& Instruction,
		FConditionByteOffset NextOffset, const FConditionEvalDiagnostic& Diagnostic) const noexcept;
	[[nodiscard]] const Blackboard::FBlackboardView& GetLoadView(EConditionOpcode Opcode) const noexcept;

	template <typename T>
	[[nodiscard]] FConditionEvalDiagnostic Load(const FConditionInstruction& Instruction) noexcept;
	template <typename T> [[nodiscard]] static bool Compare(EConditionOpcode Opcode, T Left, T Right) noexcept;
	void ApplyComparison(EConditionOpcode Opcode) noexcept;
	void ApplyBoolBinary(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] FConditionEvalDiagnostic ApplyFloatBinary(EConditionOpcode Opcode) noexcept;
	void ApplyFloatUnary(EConditionOpcode Opcode) noexcept;

	void Push(const FConditionValue& Value) noexcept
	{
		NEXUS_CHECKF(Depth < Stack.size(), "Condition stack overflow");
		Stack[Depth] = Value;
		++Depth;
	}

	[[nodiscard]] FConditionValue Pop() noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
		--Depth;
		return Stack[Depth];
	}

	const FConditionContext& Context;
	std::array<FConditionValue, FConditionAbi::MaxStackSlots> Stack{};
	FConditionStackDepth Depth = 0;
};
}
