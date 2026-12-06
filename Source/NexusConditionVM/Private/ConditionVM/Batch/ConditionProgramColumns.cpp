#include "ConditionVM/ConditionProgram.h"

#include "ConditionBatchStaging.h"
#include "ConditionVM/Bytecode/ConditionInstruction.h"

#include <limits>

namespace Nexus::ConditionVM
{
FConditionInstructionIndex FConditionProgram::AssignBatchColumns(
	const std::span<FConditionInstruction> Pending) noexcept
{
	FConditionInstructionIndex ColumnCount = 0;
	for (std::size_t Index = 0; Index < Pending.size(); ++Index)
	{
		FConditionInstruction& Instruction = Pending[Index];
		if (std::holds_alternative<std::monostate>(Instruction.Key))
		{
			continue;
		}
		for (const FConditionInstruction& Previous : Pending.first(Index))
		{
			if (Previous.Opcode == Instruction.Opcode && Previous.Immediate == Instruction.Immediate)
			{
				Instruction.Column = Previous.Column;
				break;
			}
		}
		if (Instruction.Column == FConditionInstruction::InvalidTarget)
		{
			Instruction.Column = ColumnCount;
			++ColumnCount;
		}
	}
	return ColumnCount;
}

bool FConditionProgram::GetBatchColumnWordCount(const std::size_t LaneCount, std::size_t& OutWordCount) const noexcept
{
	if (!bIsPrepared || !bIsBranchless)
	{
		return false;
	}
	if (BatchColumnCount != 0 && LaneCount > std::numeric_limits<std::size_t>::max() / BatchColumnCount)
	{
		return false;
	}
	OutWordCount = LaneCount * BatchColumnCount;
	return true;
}

bool FConditionProgram::PrepareBatchColumns(const std::span<const FConditionContext> Contexts,
	const std::span<std::uint32_t> Storage, FConditionBatchColumns& OutColumns) const noexcept
{
	OutColumns.Program = nullptr;
	OutColumns.Contexts = {};
	OutColumns.Words = {};
	std::size_t WordCount = 0;
	if (!GetBatchColumnWordCount(Contexts.size(), WordCount) || Storage.size() < WordCount)
	{
		return false;
	}

	FConditionInstructionIndex NextColumn = 0;
	for (const FConditionInstruction& Instruction : Instructions)
	{
		if (Instruction.Column != NextColumn)
		{
			continue;
		}
		const std::span<std::uint32_t> Column = Storage.subspan(NextColumn * Contexts.size(), Contexts.size());
		if (!FConditionBatchStaging::StageColumn(Instruction, Contexts, Column))
		{
			return false;
		}
		++NextColumn;
	}
	OutColumns.Program = this;
	OutColumns.Contexts = Contexts;
	OutColumns.Words = Storage.first(WordCount);
	return true;
}
}
