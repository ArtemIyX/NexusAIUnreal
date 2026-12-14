#include "ConditionInterpreter.h"

#include "ConditionVM/Bytecode/ConditionInstruction.h"

namespace Nexus::ConditionVM
{
FConditionInterpreter::FConditionInterpreter(const FConditionContext& InContext) noexcept
	: Context(InContext)
{
}

FConditionEvalDiagnostic FConditionInterpreter::Evaluate(
	const std::span<const FConditionInstruction> Instructions, FConditionValue& OutValue) noexcept
{
	return Run<false>(Instructions, OutValue, {}).Diagnostic;
}

FConditionTraceResult FConditionInterpreter::EvaluateTraced(const std::span<const FConditionInstruction> Instructions,
	FConditionValue& OutValue, const std::span<FConditionTraceEntry> Trace) noexcept
{
	return Run<true>(Instructions, OutValue, Trace);
}

template <bool bIsTraced>
FConditionTraceResult FConditionInterpreter::Run(const std::span<const FConditionInstruction> Instructions,
	FConditionValue& OutValue, const std::span<FConditionTraceEntry> Trace) noexcept
{
	FConditionTraceResult Result;
	FConditionInstructionIndex Index = 0;
	for (;;)
	{
		// Verification guarantees strictly increasing successors and a unique terminal return.
		NEXUS_CHECKF(Index < Instructions.size(), "Condition instruction index is out of bounds");
		const FConditionInstruction& Instruction = Instructions[Index];
		FConditionInstructionIndex Next = Index + 1;
		FConditionEvalDiagnostic Diagnostic = Step(Instruction, Next);
		if constexpr (bIsTraced)
		{
			++Result.Executed;
			if (Result.Written < Trace.size())
			{
				const bool bIsBranch = Instruction.Target != FConditionInstruction::InvalidTarget;
				const FConditionByteOffset NextOffset =
					bIsBranch ? Instructions[Next].Offset : FConditionAbi::InvalidByteOffset;
				Trace[Result.Written] = MakeTraceEntry(Instruction, NextOffset, Diagnostic);
				++Result.Written;
			}
			Result.bIsTruncated = Result.Written != Result.Executed;
		}
		if (Diagnostic.Error != EConditionEvalError::None)
		{
			Diagnostic.Offset = Instruction.Offset;
			Diagnostic.Opcode = Instruction.Opcode;
			Result.Diagnostic = Diagnostic;
			return Result;
		}
		if (Instruction.Opcode == EConditionOpcode::Return)
		{
			NEXUS_CHECKF(Depth == 1, "Condition return requires one stack value");
			OutValue = Stack[0];
			return Result;
		}
		Index = Next;
	}
}

FConditionTraceEntry FConditionInterpreter::MakeTraceEntry(const FConditionInstruction& Instruction,
	const FConditionByteOffset NextOffset, const FConditionEvalDiagnostic& Diagnostic) const noexcept
{
	FConditionTraceEntry Entry{
		Instruction.Offset, Instruction.Opcode, NextOffset, {}, Diagnostic.Error, Diagnostic.BlackboardError};
	if (Diagnostic.Error == EConditionEvalError::None && Depth != 0)
	{
		Entry.Value = Stack[Depth - 1];
	}
	return Entry;
}
}
