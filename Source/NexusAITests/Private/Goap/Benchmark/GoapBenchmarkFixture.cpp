#include "GoapBenchmarkFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
FGoapBenchmarkFixture::FGoapBenchmarkFixture()
{
	for (std::size_t Step = 0; Step < ChainDepth; ++Step)
	{
		const FGoapFactMask Current = ChainStart << Step;
		const FGoapFactMask Next = Current << 1;
		ChainActions[Step] = {static_cast<FGoapActionId>(Step), {Current, 0}, {Next, Current}, 1};
	}
	for (std::size_t Index = ChainDepth; Index < ChainActions.size(); ++Index)
	{
		ChainActions[Index] = {static_cast<FGoapActionId>(Index), {DecoyRequirement, 0}, {}, 1};
	}
	for (std::size_t Index = 0; Index < BranchActions.size(); ++Index)
	{
		const FGoapFactMask Fact = FGoapFactMask{1} << Index;
		BranchActions[Index] = {static_cast<FGoapActionId>(Index), {0, Fact}, {Fact, 0}, 1};
	}
	for (std::size_t Index = 0; Index < WeightedActions.size(); ++Index)
	{
		WeightedActions[Index] = BranchActions[Index];
		WeightedActions[Index].Cost = static_cast<FGoapActionCost>(Index + 1);
	}
	for (std::size_t Index = 0; Index < WideBranchActions.size(); ++Index)
	{
		WideBranchActions[Index] = BranchActions[Index % BranchFacts];
		WideBranchActions[Index].Id = static_cast<FGoapActionId>(Index);
	}
	InitializeTransitionCases();
}

void FGoapBenchmarkFixture::InitializeTransitionCases() noexcept
{
	constexpr FGoapFactMask BranchMask = (FGoapFactMask{1} << BranchFacts) - 1;
	constexpr std::size_t FullGate = (std::size_t{1} << ContextFacts.size()) - 1;
	for (std::size_t Index = 0; Index < WideActions; ++Index)
	{
		const std::size_t Replica = Index / BranchFacts;
		const std::size_t Branch = Index % BranchFacts;
		ContextAlternatives[Index] = WideBranchActions[Index];
		MutableAlternatives[Index] = WideBranchActions[Index];
		UniqueRootActions[Index] = {
			static_cast<FGoapActionId>(Index), {}, {Index == 0 ? BranchMask : static_cast<FGoapFactMask>(Index), 0}, 1};
		// The first alternative becomes ineligible as neighboring facts turn true.
		const std::size_t AlternateGate = Replica == 0 ? FullGate : Replica == 1 ? 0 : Replica - 1;
		for (std::size_t Gate = 0; Gate < ContextFacts.size(); ++Gate)
		{
			const std::size_t Bit = std::size_t{1} << Gate;
			if ((Replica & Bit) != 0)
			{
				ContextAlternatives[Index].Precondition.RequiredTrue |= ContextFacts[Gate];
			}
			if ((AlternateGate & Bit) != 0)
			{
				MutableAlternatives[Index].Precondition.RequiredFalse |= FGoapFactMask{1}
																	  << ((Branch + Gate + 1) % BranchFacts);
			}
		}
	}
}

std::array<FGoapBenchmarkCase, FGoapBenchmarkFixture::CaseCount> FGoapBenchmarkFixture::MakeCases() const
{
	constexpr FGoapFactMask HasLoot = 1;
	constexpr FGoapFactMask HasMoney = 2;
	constexpr FGoapFactMask HasFood = 4;
	constexpr FGoapFactMask Fed = 8;
	constexpr FGoapFactMask EconomyFacts = HasLoot | HasMoney | HasFood | Fed;
	static constexpr std::array<FGoapAction, 3> EconomyActions{{
		{0, {HasLoot, 0}, {HasMoney, HasLoot}, 2},
		{1, {HasMoney, 0}, {HasFood, HasMoney}, 3},
		{2, {HasFood, 0}, {Fed, HasFood}, 1},
	}};
	constexpr std::size_t EconomyDepth = EconomyActions.size();
	constexpr FGoapPlanCost EconomyCost = 6;
	const FGoapRequest Economy{EconomyFacts, HasLoot, {Fed, 0}, EconomyActions, {EconomyDepth, 16, EconomyCost}};
	const FGoapRequest Satisfied{EconomyFacts, Fed, {Fed, 0}, EconomyActions, Economy.Limits};
	const FGoapRequest Chain{
		(DecoyRequirement << 1) - 1, ChainStart, {ChainGoal, 0}, ChainActions, {ChainDepth, 32, ChainDepth}};

	constexpr std::size_t SmallFacts = 8;
	constexpr std::size_t SmallStates = std::size_t{1} << SmallFacts;
	constexpr FGoapFactMask SmallMask = SmallStates - 1;
	constexpr FGoapFactMask MissingFact = FGoapFactMask{1} << SmallFacts;
	constexpr std::size_t LargeStates = std::size_t{1} << BranchFacts;
	constexpr FGoapFactMask LargeMask = LargeStates - 1;
	const std::span<const FGoapAction> SmallActions = std::span<const FGoapAction>{BranchActions}.first(SmallFacts);
	const FGoapRequest BranchSmall{SmallMask, 0, {SmallMask, 0}, SmallActions, {SmallFacts, SmallStates, SmallFacts}};
	const FGoapRequest BranchLarge{
		LargeMask, 0, {LargeMask, 0}, BranchActions, {BranchFacts, LargeStates, BranchFacts}};
	const FGoapRequest Unreachable{SmallMask | MissingFact, 0, {MissingFact, 0}, SmallActions, BranchSmall.Limits};
	FGoapRequest NodeLimited = BranchLarge;
	NodeLimited.Limits.NodeBudget = SmallStates;
	FGoapRequest CostLimited = BranchLarge;
	CostLimited.Limits.MaxCost = 3;
	// Root and all subsets of 1, 2, or 3 of 10 independent facts.
	constexpr std::size_t CostLimitedAdmissions = 1 + 10 + 45 + 120;

	constexpr FGoapPlanCost WeightedCost = WeightedFacts * (WeightedFacts + 1) / 2;
	const FGoapRequest Weighted{
		SmallMask, 0, {SmallMask, 0}, WeightedActions, {WeightedFacts, SmallStates, WeightedCost}};
	const FGoapRequest Wide{LargeMask, 0, {LargeMask, 0}, WideBranchActions, BranchLarge.Limits};
	const FGoapRequest FixedContext{LargeMask | AllContext, AllContext, Wide.Goal, ContextAlternatives, Wide.Limits};
	const FGoapRequest Mutable{LargeMask, 0, Wide.Goal, MutableAlternatives, Wide.Limits};
	const FGoapRequest UniqueRoot{LargeMask, 0, Wide.Goal, UniqueRootActions, Wide.Limits};

	constexpr FGoapFactMask Start = 1;
	constexpr FGoapFactMask Left = 2;
	constexpr FGoapFactMask Right = 4;
	constexpr FGoapFactMask Hub = 8;
	constexpr FGoapFactMask Finish = 16;
	static constexpr std::array<FGoapAction, 6> ReplacementActions{{
		{0, {Start, 0}, {Left, Start}, 1},
		{1, {Start, 0}, {Right, Start}, 2},
		{2, {Left, 0}, {Hub, Left}, 8},
		{3, {Right, 0}, {Hub, Right}, 1},
		{4, {Hub, 0}, {Finish, Hub}, 10},
		{5, {Start, 0}, {Finish, Start}, 20},
	}};
	const FGoapRequest Replacement{
		Start | Left | Right | Hub | Finish, Start, {Finish, 0}, ReplacementActions, {3, 7, 20}};

	return {{
		{TEXT("AlreadySatisfied"), Satisfied, EGoapStatus::AlreadySatisfied, 0, 0, 0},
		{TEXT("SellLootBuyFoodEat"), Economy, EGoapStatus::Found, EconomyCost, EconomyDepth, EconomyDepth + 1},
		{TEXT("Chain12WithDecoys"), Chain, EGoapStatus::Found, ChainDepth, ChainDepth, ChainDepth + 1},
		{TEXT("Branching8"), BranchSmall, EGoapStatus::Found, SmallFacts, SmallFacts, SmallStates},
		{TEXT("Branching10"), BranchLarge, EGoapStatus::Found, BranchFacts, BranchFacts, LargeStates},
		{TEXT("Unreachable8"), Unreachable, EGoapStatus::NoPlanWithinLimits, 0, 0, SmallStates},
		{TEXT("NodeBudget256"), NodeLimited, EGoapStatus::NodeBudgetExceeded, 0, 0, SmallStates},
		{TEXT("CostCeiling3"), CostLimited, EGoapStatus::NoPlanWithinLimits, 0, 0, CostLimitedAdmissions},
		{TEXT("WeightedBranching8"), Weighted, EGoapStatus::Found, WeightedCost, WeightedFacts, SmallStates},
		{TEXT("WideBranching10"), Wide, EGoapStatus::Found, BranchFacts, BranchFacts, LargeStates},
		{TEXT("StaleReplacement"), Replacement, EGoapStatus::Found, 13, 3, 7},
		{TEXT("FixedContextAlternatives"), FixedContext, EGoapStatus::Found, BranchFacts, BranchFacts, LargeStates},
		{TEXT("MutableAlternatives"), Mutable, EGoapStatus::Found, BranchFacts, BranchFacts, LargeStates},
		{TEXT("UniqueRootGoal"), UniqueRoot, EGoapStatus::Found, 1, 1, WideActions + 1},
	}};
}
}

#endif
