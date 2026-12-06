#include "ConditionBatchFusionPlanner.h"

#include "ConditionVM/Bytecode/ConditionInstruction.h"

#include <cstddef>

namespace Nexus::ConditionVM
{
FConditionInstructionIndex FConditionBatchFusionPlanner::Mark(
	const std::span<FConditionInstruction> Instructions) noexcept
{
	FConditionInstructionIndex Count = 0;
	std::size_t Index = 0;
	while (Index < Instructions.size())
	{
		const std::span<FConditionInstruction> Remaining = Instructions.subspan(Index);
		FConditionInstruction& First = Remaining.front();
		const EConditionBatchFusion Pair = SelectPair(Remaining);
		if (Pair != EConditionBatchFusion::None)
		{
			First.BatchFusion = Pair;
			First.BatchWidth = Remaining.size() >= 4 && IsBoolLogic(Remaining[3].Opcode) ? 4 : 3;
		}
		else if (Remaining.size() >= 2 && IsLoad(First.Opcode) && IsBoolProducer(First.Opcode)
				 && IsBoolLogic(Remaining[1].Opcode))
		{
			First.BatchFusion = EConditionBatchFusion::BoolLoadLogic;
			First.BatchWidth = 2;
		}
		if (First.BatchFusion != EConditionBatchFusion::None)
		{
			++Count;
		}
		Index += First.BatchWidth;
	}
	return Count;
}

EConditionBatchFusion FConditionBatchFusionPlanner::SelectPair(
	const std::span<const FConditionInstruction> Instructions) noexcept
{
	if (Instructions.size() < 3)
	{
		return EConditionBatchFusion::None;
	}
	const EConditionOpcode First = Instructions[0].Opcode;
	const EConditionOpcode Second = Instructions[1].Opcode;
	if (!IsProducer(First) || !IsProducer(Second) || (!IsLoad(First) && !IsLoad(Second)))
	{
		return EConditionBatchFusion::None;
	}
	const FConditionInstruction& Operator = Instructions[2];
	if (Operator.Opcode == EConditionOpcode::And || Operator.Opcode == EConditionOpcode::Or)
	{
		return IsBoolProducer(First) && IsBoolProducer(Second) ? EConditionBatchFusion::BoolPairLogic
															   : EConditionBatchFusion::None;
	}
	// The typed stack verifier marks comparisons after proving both operands have the same type.
	return GetCompareFusion(Operator.ComparisonType);
}

EConditionBatchFusion FConditionBatchFusionPlanner::GetCompareFusion(const EConditionValueType Type) noexcept
{
	switch (Type)
	{
		case EConditionValueType::Bool:
			return EConditionBatchFusion::BoolPairCompare;
		case EConditionValueType::Int32:
			return EConditionBatchFusion::Int32PairCompare;
		case EConditionValueType::Float32:
			return EConditionBatchFusion::Float32PairCompare;
		case EConditionValueType::None:
			return EConditionBatchFusion::None;
	}
	return EConditionBatchFusion::None;
}

bool FConditionBatchFusionPlanner::IsLoad(const EConditionOpcode Opcode) noexcept
{
	return Opcode >= EConditionOpcode::LoadAgentBool && Opcode <= EConditionOpcode::LoadSquadFloat32;
}

bool FConditionBatchFusionPlanner::IsProducer(const EConditionOpcode Opcode) noexcept
{
	return IsLoad(Opcode) || (Opcode >= EConditionOpcode::PushBool && Opcode <= EConditionOpcode::PushFloat32);
}

bool FConditionBatchFusionPlanner::IsBoolProducer(const EConditionOpcode Opcode) noexcept
{
	return Opcode == EConditionOpcode::PushBool || Opcode == EConditionOpcode::LoadAgentBool
		|| Opcode == EConditionOpcode::LoadSquadBool;
}

bool FConditionBatchFusionPlanner::IsBoolLogic(const EConditionOpcode Opcode) noexcept
{
	return Opcode == EConditionOpcode::And || Opcode == EConditionOpcode::Or || Opcode == EConditionOpcode::Not;
}
}
