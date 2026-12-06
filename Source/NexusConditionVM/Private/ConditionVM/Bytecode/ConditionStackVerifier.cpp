#include "ConditionStackVerifier.h"

#include "ConditionInstruction.h"

#include <algorithm>

namespace Nexus::ConditionVM
{
FConditionPrepareDiagnostic FConditionStackVerifier::Verify(const std::span<FConditionInstruction> Instructions,
	const EConditionResultKind ResultKind, FConditionStackDepth& OutMaxDepth) noexcept
{
	FIncoming Incoming{};
	Incoming.front().bIsReachable = true;
	const EConditionValueType ReturnType =
		ResultKind == EConditionResultKind::Bool ? EConditionValueType::Bool : EConditionValueType::Float32;
	FConditionStackDepth MaxDepth = 0;
	for (FConditionInstructionIndex Index = 0; Index < Instructions.size(); ++Index)
	{
		FConditionInstruction& Instruction = Instructions[Index];
		FConditionStackState State = Incoming[Index];
		if (!State.bIsReachable)
		{
			return {EConditionPrepareError::UnreachableInstruction, Instruction.Offset, Instruction.Opcode};
		}
		Instruction.EntryDepth = State.Depth;
		const EConditionPrepareError Error = Apply(Instruction, ReturnType, State);
		if (Error != EConditionPrepareError::None)
		{
			const FConditionStackDepth Limit =
				Error == EConditionPrepareError::StackOverflow ? FConditionAbi::MaxStackSlots : 0;
			return {Error, Instruction.Offset, Instruction.Opcode, Instruction.Immediate, Limit};
		}
		MaxDepth = std::max(MaxDepth, State.Depth);
		const FConditionPrepareDiagnostic Diagnostic = Propagate(Instruction, Index, State, Incoming);
		if (Diagnostic.Error != EConditionPrepareError::None)
		{
			return Diagnostic;
		}
	}
	OutMaxDepth = MaxDepth;
	return {};
}

FConditionPrepareDiagnostic FConditionStackVerifier::Propagate(const FConditionInstruction& Instruction,
	const FConditionInstructionIndex Index, const FConditionStackState& Source, FIncoming& Incoming) noexcept
{
	if (Instruction.Target != FConditionInstruction::InvalidTarget && !Merge(Source, Incoming[Instruction.Target]))
	{
		return {EConditionPrepareError::StackJoinMismatch, Instruction.Offset, Instruction.Opcode, Instruction.Target};
	}
	if (Instruction.Opcode != EConditionOpcode::Jump && Instruction.Opcode != EConditionOpcode::Return)
	{
		const FConditionInstructionIndex Next = Index + 1;
		if (!Merge(Source, Incoming[Next]))
		{
			return {EConditionPrepareError::StackJoinMismatch, Instruction.Offset, Instruction.Opcode, Next};
		}
	}
	return {};
}

bool FConditionStackVerifier::Merge(const FConditionStackState& Source, FConditionStackState& Destination) noexcept
{
	// Processing in ascending byte order guarantees that all predecessors arrive before the instruction executes.
	if (!Destination.bIsReachable)
	{
		Destination = Source;
		return true;
	}
	return Source.Depth == Destination.Depth
		&& std::equal(Source.Types.begin(), Source.Types.begin() + Source.Depth, Destination.Types.begin());
}
}
