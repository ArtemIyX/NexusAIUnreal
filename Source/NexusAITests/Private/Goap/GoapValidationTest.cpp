#include "GoapTestAssertions.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapValidationAssertions
{
public:
	static void ExpectInvalid(FAutomationTestBase& Test, const FGoapRequest& Request,
		const EGoapValidationReason Reason, const std::size_t Index = FGoapResult::NoActionIndex)
	{
		constexpr std::array<FGoapActionId, 2> Sentinels{917, 532};
		std::array<FGoapActionId, 2> Output = Sentinels;
		FGoapWorkspace Empty{};
		const FGoapResult Result = FGoapPlanner::Plan(Request, Empty, Output);
		FGoapResult Expected{};
		Expected.Status = EGoapStatus::InvalidRequest;
		FGoapTestAssertions::ExpectSameResult(Test, Result, Expected);
		Test.TestEqual(TEXT("Validation reason"), static_cast<int>(Result.ValidationReason), static_cast<int>(Reason));
		Test.TestEqual(TEXT("Invalid action index"), Result.InvalidActionIndex, Index);
		Test.TestTrue(TEXT("Invalid request preserves whole output"), Output == Sentinels);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGoapValidationTest, "NexusAI.GOAP.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGoapValidationTest::RunTest(const FString&)
{

	constexpr FGoapFactMask Fact = 1;
	constexpr FGoapFactMask Outside = 2;
	constexpr FGoapAction Valid{1, {}, {}, 1};
	std::array<FGoapAction, 2> Actions{{{0, {}, {}, 1}, Valid}};
	std::array<FGoapAction, FGoapLimits::MaxActions + 1> Oversized{};
	FGoapRequest Request{Fact, 0, {0, Fact}, Oversized, {FGoapLimits::MaxSupportedDepth + 1, 0, 0}};
	Request.InitialState = Outside;
	Request.Goal = {Outside, Outside};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::DepthOutOfRange);
	Request.Limits.MaxDepth = FGoapLimits::MaxSupportedDepth;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::NodeBudgetOutOfRange);
	Request.Limits.NodeBudget = FGoapLimits::MaxSupportedNodes + 1;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::NodeBudgetOutOfRange);
	Request.Limits.NodeBudget = 1;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::InitialStateOutsideAllowedFacts);
	Request.InitialState = 0;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::GoalOutsideAllowedFacts);
	Request.Goal = {Fact, Fact};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::ConflictingGoal);
	Request.Goal = {0, Fact};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::TooManyActions);
	Request.Actions = Actions;

	Actions[0].Cost = 0;
	Actions[1] = {0, {Outside, Outside}, {Outside, Outside}, 0};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::ZeroActionCost, 0);
	Actions[0].Cost = 1;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::PreconditionOutsideAllowedFacts, 1);
	Actions[1].Precondition = {Fact, Fact};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::ConflictingPrecondition, 1);
	Actions[1].Precondition = {};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::EffectOutsideAllowedFacts, 1);
	Actions[1].Effect = {Fact, Fact};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::ConflictingEffect, 1);
	Actions[1].Effect = {};
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::UnorderedActionIds, 1);
	Actions[0].Id = 2;
	Actions[1].Id = 1;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::UnorderedActionIds, 1);
	Actions[0].Id = 0;
	FGoapValidationAssertions::ExpectInvalid(*this, Request, EGoapValidationReason::ZeroActionCost, 1);
	Actions[1] = Valid;
	FGoapWorkspace Empty{};
	const FGoapResult ValidResult = FGoapPlanner::Plan(Request, Empty, {});
	FGoapTestAssertions::ExpectStatus(*this, ValidResult, EGoapStatus::AlreadySatisfied);
	return true;
}
}

#endif
