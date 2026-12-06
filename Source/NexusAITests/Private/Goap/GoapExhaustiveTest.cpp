#include "GoapTestAssertions.h"

#include <array>
#include <optional>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapExhaustiveOracle
{
public:
	static void CompareGoals(FAutomationTestBase& Test, FGoapRequest Request, FGoapWorkspace& Workspace,
		const std::span<FGoapActionId> Output, const std::span<const std::uint64_t> Ceilings)
	{
		for (FGoapFactMask TrueMask = 0; TrueMask <= Request.AllowedFacts; ++TrueMask)
		{
			for (FGoapFactMask FalseMask = 0; FalseMask <= Request.AllowedFacts; ++FalseMask)
			{
				if ((TrueMask & FalseMask) == 0)
				{
					Request.Goal = {TrueMask, FalseMask};
					CompareLimits(Test, Request, Workspace, Output, Ceilings);
				}
			}
		}
	}

private:
	static void CompareLimits(FAutomationTestBase& Test, FGoapRequest Request, FGoapWorkspace& Workspace,
		const std::span<FGoapActionId> Output, const std::span<const std::uint64_t> Ceilings)
	{
		for (std::size_t Depth = 0; Depth <= Output.size(); ++Depth)
		{
			for (const std::uint64_t Ceiling : Ceilings)
			{
				Request.Limits.MaxDepth = Depth;
				Request.Limits.MaxCost = Ceiling;
				const std::optional<std::uint64_t> Expected = Enumerate(Request, Request.InitialState, Depth, 0);
				const FGoapResult Actual = FGoapPlanner::Plan(Request, Workspace, Output);
				CompareResult(Test, Request, Actual, Expected, Output);
			}
		}
	}

	[[nodiscard]] static std::optional<std::uint64_t> Enumerate(const FGoapRequest& Request, const FGoapFactMask State,
		const std::size_t StepsRemaining, const std::uint64_t Cost)
	{
		if (Cost > Request.Limits.MaxCost)
		{
			return std::nullopt;
		}
		if (FGoapTestAssertions::Matches(State, Request.Goal))
		{
			return Cost;
		}
		if (StepsRemaining == 0)
		{
			return std::nullopt;
		}
		std::optional<std::uint64_t> Best;
		for (const FGoapAction& Action : Request.Actions)
		{
			if (!FGoapTestAssertions::Matches(State, Action.Precondition))
			{
				continue;
			}
			const std::optional<std::uint64_t> Candidate = Enumerate(
				Request, FGoapTestAssertions::Apply(State, Action.Effect), StepsRemaining - 1, Cost + Action.Cost);
			if (Candidate && (!Best || *Candidate < *Best))
			{
				Best = Candidate;
			}
		}
		return Best;
	}

	static void CompareResult(FAutomationTestBase& Test, const FGoapRequest& Request, const FGoapResult& Actual,
		const std::optional<std::uint64_t>& Expected, const std::span<const FGoapActionId> Output)
	{
		if (!Expected)
		{
			FGoapTestAssertions::ExpectStatus(Test, Actual, EGoapStatus::NoPlanWithinLimits);
			return;
		}
		Test.TestEqual(TEXT("Exhaustive minimum cost"), Actual.TotalCost, *Expected);
		if (*Expected == 0)
		{
			FGoapTestAssertions::ExpectStatus(Test, Actual, EGoapStatus::AlreadySatisfied);
			Test.TestEqual(TEXT("Initially satisfied plan is empty"), Actual.StepCount, std::size_t{0});
			return;
		}
		FGoapTestAssertions::ExpectStatus(Test, Actual, EGoapStatus::Found);
		FGoapTestAssertions::ExpectReplay(Test, Request, Actual, Output);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapExhaustiveTest, "NexusAI.GOAP.Exhaustive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapExhaustiveTest::RunTest(const FString&)
{

	constexpr FGoapFactMask A = 1;
	constexpr FGoapFactMask B = 2;
	constexpr FGoapFactMask C = 4;
	constexpr FGoapFactMask All = A | B | C;
	std::array<FGoapAction, 5> Actions{{
		{0, {0, A}, {A, 0}, 1},
		{2, {A, B}, {B, A}, 2},
		{4, {B, 0}, {C, 0}, 1},
		{6, {0, C}, {C, B}, 4},
		{8, {C, 0}, {A, C}, 1},
	}};
	constexpr std::array<std::uint32_t, 3> DirectCosts{1, 3, 5};
	constexpr std::array<std::uint64_t, 3> Ceilings{0, 3, 7};
	FGoapWorkspace Workspace{256};
	std::array<FGoapActionId, 3> Output{};
	for (const std::uint32_t Cost : DirectCosts)
	{
		Actions[3].Cost = Cost;
		for (FGoapFactMask Initial = 0; Initial <= All; ++Initial)
		{
			const FGoapRequest Request{All, Initial, {}, Actions, {3, 256, 0}};
			FGoapExhaustiveOracle::CompareGoals(*this, Request, Workspace, Output, Ceilings);
		}
	}
	return true;
}
}

#endif
