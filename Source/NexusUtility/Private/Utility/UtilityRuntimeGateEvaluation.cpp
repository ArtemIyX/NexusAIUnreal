#include "UtilityRuntimeBindings.h"

#include <algorithm>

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
	if (const FUtilityProfileError Error = SetBoardFacts(Board, Profile, Facts, &Facts))
	{
		return Error;
	}
	const FConditionContext Context{.Agent = Board.GetView()};
	if (Programs[Index].Evaluate(Context, bOutEligible).Error != EConditionEvalError::None)
	{
		return {EUtilityProfileStatus::InvalidGate, Option.Id};
	}
	return {};
}

FUtilityProfileError FUtilityRuntimeBindings::EvaluateGates(const FUtilityCookedProfile& Profile,
	const FUtilityFactSnapshot& Agent, const FUtilityFactSnapshot* Target, std::span<std::uint8_t> Out) const noexcept
{
	using namespace Blackboard;
	using namespace ConditionVM;
	std::array<std::byte, FBlackboardAbi::DefaultAgentByteLimit> BoardStorage;
	FBlackboardBoard Board;
	if (Board.Initialize(Layout, BoardStorage) != EBlackboardAccessError::None)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (const FUtilityProfileError Error = SetBoardFacts(Board, Profile, Agent, Target))
	{
		return Error;
	}
	const FConditionContext Context{.Agent = Board.GetView()};
	const std::span<const FUtilityProfileOption> Options = Profile.GetOptions();
	std::array<std::uint8_t, FUtilityProfileLimits::MaxOptions> Candidate{};
	for (FUtilityIndex Index = 0; Index < Options.size(); ++Index)
	{
		const FUtilityProfileOption& Option = Options[Index];
		if ((Option.Target == EUtilityTargetBinding::SanitizedTarget) != (Target != nullptr))
		{
			continue;
		}
		bool bEligible = true;
		if (Option.Gate != EUtilityGateMode::Always
			&& Programs[Index].Evaluate(Context, bEligible).Error != EConditionEvalError::None)
		{
			return {EUtilityProfileStatus::InvalidGate, Option.Id};
		}
		Candidate[Index] = bEligible;
	}
	std::copy_n(Candidate.begin(), Options.size(), Out.begin());
	return {};
}

FUtilityProfileError FUtilityRuntimeBindings::SetBoardFacts(Blackboard::FBlackboardBoard& Board,
	const FUtilityCookedProfile& Profile, const FUtilityFactSnapshot& Agent, const FUtilityFactSnapshot* Target) const noexcept
{
	const std::span<const FUtilityProfileFact> Declarations = Profile.GetFacts();
	for (FUtilityIndex Index = 0; Index < Declarations.size(); ++Index)
	{
		const FUtilityProfileFact& Fact = Declarations[Index];
		const FUtilityFactSnapshot* Source = Fact.Source == EUtilityFactSource::SanitizedTarget ? Target : &Agent;
		if (!Source || !Source->HasExplicitSample(Index))
		{
			continue;
		}
		const std::optional<double> Value = Source->Read(Index);
		if (!Value || !WriteFact(Board, Index, Fact, *Value))
		{
			return {EUtilityProfileStatus::InvalidFact, Fact.Id};
		}
	}
	return {};
}
}
