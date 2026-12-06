#include "ConditionVM/ConditionProgram.h"

#include "ConditionVM/Batch/ConditionBatchFusionPlanner.h"
#include "ConditionVM/Bytecode/ConditionBlackboardBinder.h"
#include "ConditionVM/Bytecode/ConditionDecoder.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Bytecode/ConditionStackVerifier.h"

#include <utility>

namespace Nexus::ConditionVM
{
FConditionProgram::FConditionProgram() = default;
FConditionProgram::~FConditionProgram() = default;

FConditionPrepareDiagnostic FConditionProgram::Prepare(
	const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Bindings)
{
	if (bIsPrepared)
	{
		return {EConditionPrepareError::AlreadyPrepared};
	}
	if (Definition.Version != FConditionAbi::Version)
	{
		return {EConditionPrepareError::UnsupportedVersion, FConditionAbi::InvalidByteOffset, EConditionOpcode::Invalid,
			Definition.Version, FConditionAbi::Version};
	}
	if (Definition.ResultKind != EConditionResultKind::Bool && Definition.ResultKind != EConditionResultKind::Float32)
	{
		return {EConditionPrepareError::InvalidResultKind};
	}
	if (Definition.Bytes.empty())
	{
		return {EConditionPrepareError::EmptyBytecode};
	}
	if (Definition.Bytes.size() > FConditionAbi::MaxBytecodeBytes)
	{
		return {EConditionPrepareError::ByteLimitExceeded, FConditionAbi::InvalidByteOffset, EConditionOpcode::Invalid,
			0, FConditionAbi::MaxBytecodeBytes};
	}

	std::vector<FConditionInstruction> Pending;
	FConditionPrepareDiagnostic Diagnostic = FConditionDecoder::Decode(Definition.Bytes, Pending);
	if (Diagnostic.Error != EConditionPrepareError::None)
	{
		return Diagnostic;
	}
	FConditionStackDepth PendingMaxDepth = 0;
	Diagnostic = FConditionStackVerifier::Verify(Pending, Definition.ResultKind, PendingMaxDepth);
	if (Diagnostic.Error != EConditionPrepareError::None)
	{
		return Diagnostic;
	}
	FConditionLayoutBindings PendingBindings;
	Diagnostic = FConditionBlackboardBinder::Bind(Pending, Definition, Bindings, PendingBindings);
	if (Diagnostic.Error != EConditionPrepareError::None)
	{
		return Diagnostic;
	}

	bool bHasBranch = false;
	for (const FConditionInstruction& Instruction : Pending)
	{
		if (Instruction.Target != FConditionInstruction::InvalidTarget)
		{
			bHasBranch = true;
			break;
		}
	}
	BatchFusionCount = bHasBranch ? 0 : FConditionBatchFusionPlanner::Mark(Pending);
	BatchColumnCount = bHasBranch ? 0 : AssignBatchColumns(Pending);
	Instructions = std::move(Pending);
	Layouts = PendingBindings;
	ResultKind = Definition.ResultKind;
	MaxStackDepth = PendingMaxDepth;
	bIsBranchless = !bHasBranch;
	bIsPrepared = true;
	return {};
}

FConditionInstructionIndex FConditionProgram::GetInstructionCount() const noexcept
{
	return static_cast<FConditionInstructionIndex>(Instructions.size());
}

bool FConditionProgram::GetInstructionInfo(
	const FConditionInstructionIndex Index, FConditionInstructionInfo& OutInfo) const noexcept
{
	if (Index >= Instructions.size())
	{
		return false;
	}
	const FConditionInstruction& Instruction = Instructions[Index];
	const FConditionByteOffset TargetOffset = Instruction.Target == FConditionInstruction::InvalidTarget
												? FConditionAbi::InvalidByteOffset
												: Instructions[Instruction.Target].Offset;
	OutInfo = {Instruction.Offset, Instruction.Opcode, TargetOffset};
	return true;
}

std::size_t FConditionProgram::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Instructions.capacity() * sizeof(FConditionInstruction);
}
}