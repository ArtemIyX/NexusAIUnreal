#include "ConditionVM/ConditionProgram.h"

#include "ConditionVM/Batch/ConditionBatchFusionPlanner.h"
#include "ConditionVM/Batch/ConditionBatchPlatform.h"
#include "ConditionVM/Bytecode/ConditionBlackboardBinder.h"
#include "ConditionVM/Bytecode/ConditionDecoder.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"
#include "ConditionVM/Bytecode/ConditionStackVerifier.h"
#include "ConditionVM/Scalar/ConditionInterpreter.h"

#include <algorithm>
#include <utility>

namespace Nexus::ConditionVM
{
FConditionProgram::FConditionProgram() = default;
FConditionProgram::~FConditionProgram() = default;

FConditionPrepareDiagnostic FConditionProgram::MeasurePreparation(
	const FConditionProgramDefinition& Definition, FConditionPreparation& OutPreparation) noexcept
{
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

	const std::size_t Capacity = std::min<std::size_t>(Definition.Bytes.size(), FConditionAbi::MaxInstructions);
	OutPreparation = {sizeof(FConditionProgram) + Capacity * sizeof(FConditionInstruction), 1};
	return {};
}

FConditionPrepareDiagnostic FConditionProgram::Prepare(
	const FConditionProgramDefinition& Definition, const FConditionLayoutBindings& Bindings) noexcept
{
	if (bIsPrepared)
	{
		return {EConditionPrepareError::AlreadyPrepared};
	}
	FConditionPreparation Preparation;
	FConditionPrepareDiagnostic Diagnostic = MeasurePreparation(Definition, Preparation);
	if (Diagnostic.Error != EConditionPrepareError::None)
	{
		return Diagnostic;
	}
	RuntimeSupport::FBuffer<FConditionInstruction> Pending;
	if (!Pending.TryReserve(std::min<std::size_t>(Definition.Bytes.size(), FConditionAbi::MaxInstructions)))
	{
		return {EConditionPrepareError::AllocationFailure};
	}
	Diagnostic = FConditionDecoder::Decode(Definition.Bytes, Pending);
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
#if NEXUSCONDITIONVM_BATCH_MODE == 2
	if (!bHasBranch && Definition.ResultKind == EConditionResultKind::Bool && PendingBindings.Agent == nullptr
		&& PendingBindings.Squad == nullptr)
	{
		BatchLiteralResult = FoldLiteralBoolean(Pending);
	}
#endif
	Instructions = std::move(Pending);
	Layouts = PendingBindings;
	ResultKind = Definition.ResultKind;
	MaxStackDepth = PendingMaxDepth;
	bIsBranchless = !bHasBranch;
	bIsPrepared = true;
	return {};
}

std::optional<bool> FConditionProgram::FoldLiteralBoolean(const std::span<const FConditionInstruction> Pending) noexcept
{
	// Preparation has no floating-point environment requirement.
	for (const FConditionInstruction& Instruction : Pending)
	{
		const EConditionOpcode Opcode = Instruction.Opcode;
		const bool bIsComparison =
			Opcode >= EConditionOpcode::CompareLess && Opcode <= EConditionOpcode::CompareNotEqual;
		const bool bIsLogical = Opcode >= EConditionOpcode::And && Opcode <= EConditionOpcode::Not;
		if (Opcode != EConditionOpcode::PushBool && Opcode != EConditionOpcode::PushInt32
			&& Opcode != EConditionOpcode::Return && !bIsComparison && !bIsLogical)
		{
			return std::nullopt;
		}
	}
	const FConditionContext Context;
	FConditionInterpreter Interpreter(Context);
	FConditionValue Value;
	if (Interpreter.Evaluate(Pending, Value).Error != EConditionEvalError::None)
	{
		return std::nullopt;
	}
	return std::get<bool>(Value);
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