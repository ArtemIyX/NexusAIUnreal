#include "UtilityRuntimeBindings.h"

namespace Nexus::Utility
{
bool FUtilityRuntimeBindings::WriteFact(Blackboard::FBlackboardBoard& Board, FUtilityIndex Index,
	const FUtilityProfileFact& Fact, double Value) const noexcept
{
	using namespace Blackboard;
	const FUtilityBoundFact& Bound = BoundFacts[Index];
	const FBlackboardWriterId Writer = WriterFor(Fact.Source);
	EBlackboardAccessError Error = EBlackboardAccessError::InvalidKey;
	switch (Fact.Type)
	{
	case EUtilityFactType::Bool:
		Error = Board.Write(std::get<TBlackboardKey<bool>>(Bound.Value), Writer, Value != 0.0);
		break;
	case EUtilityFactType::Int32:
		Error = Board.Write(std::get<TBlackboardKey<std::int32_t>>(Bound.Value), Writer, static_cast<std::int32_t>(Value));
		break;
	case EUtilityFactType::Float32:
		Error = Board.Write(std::get<TBlackboardKey<float>>(Bound.Value), Writer, static_cast<float>(Value));
		break;
	}
	return Error == EBlackboardAccessError::None
		&& Board.Write(Bound.Available, Writer, true) == EBlackboardAccessError::None;
}

FUtilityProfileError FUtilityRuntimeBindings::EvaluateGate(FUtilityIndex Index, const FUtilityCookedProfile& Profile,
	const FUtilityFactSnapshot& Facts, bool& bOutEligible) const noexcept
{
	using namespace Blackboard;
	using namespace ConditionVM;
	const FUtilityProfileOption& Option = Profile.GetOptions()[Index];
	if (Option.Gate == EUtilityGateMode::Always)
	{
		bOutEligible = true;
		return {};
	}
	std::array<std::byte, FBlackboardAbi::DefaultAgentByteLimit> BoardStorage;
	FBlackboardBoard Board;
	if (Board.Initialize(Layout, BoardStorage) != EBlackboardAccessError::None)
	{
		return {EUtilityProfileStatus::InvalidLayout, Option.Id};
	}
	const std::span<const FUtilityProfileFact> Declarations = Profile.GetFacts();
	for (FUtilityIndex FactIndex = 0; FactIndex < Declarations.size(); ++FactIndex)
	{
		if (!Facts.HasExplicitSample(FactIndex))
		{
			continue;
		}
		const std::optional<double> Value = Facts.Read(FactIndex);
		if (!Value || !WriteFact(Board, FactIndex, Declarations[FactIndex], *Value))
		{
			return {EUtilityProfileStatus::InvalidFact, Declarations[FactIndex].Id};
		}
	}
	const FConditionContext Context{.Agent = Board.GetView()};
	if (Programs[Index].Evaluate(Context, bOutEligible).Error != EConditionEvalError::None)
	{
		return {EUtilityProfileStatus::InvalidGate, Option.Id};
	}
	return {};
}
}
