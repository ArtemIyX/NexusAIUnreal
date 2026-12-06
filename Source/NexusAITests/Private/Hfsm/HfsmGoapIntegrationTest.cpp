#include "HfsmGoapAdapter.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmGoapIntegrationTest, "NexusAI.HFSM.GOAPIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmGoapIntegrationCases
{
public:
	static void RunUninterrupted(
		FAutomationTestBase& Test, const FHfsmProgram& Program, const FHfsmGoapAdapter::FPlan& Plan);
	static void RunInterrupted(
		FAutomationTestBase& Test, const FHfsmProgram& Program, const FHfsmGoapAdapter::FPlan& Plan);
};

void FHfsmGoapIntegrationCases::RunUninterrupted(
	FAutomationTestBase& Test, const FHfsmProgram& Program, const FHfsmGoapAdapter::FPlan& Plan)
{
	using FAdapter = FHfsmGoapAdapter;
	FAdapter Adapter{Plan};
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	Test.TestTrue(TEXT("Start with the first planned action"),
		FHfsmRuntime::Start(Program, Instance, &Adapter).ActiveLeaf == FAdapter::Sell);
	Test.TestTrue(TEXT("SellLoot executes and makes money"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Sell && Adapter.Facts == FAdapter::HasMoney);
	const FHfsmResult Waiting = FHfsmRuntime::Step(Instance, 0);
	Test.TestTrue(TEXT("BuyFood parks with an outstanding receipt ticket"),
		Waiting.ActiveLeaf == FAdapter::Buy && Waiting.Status == EHfsmStatus::Waiting && Adapter.ActiveGeneration != 0);
	const FHfsmEventMask Event = Adapter.OnReply(Adapter.ActiveGeneration);
	Test.TestTrue(TEXT("Current ticket wakes BuyFood and consumes only its next step"),
		Event == FAdapter::Receipt && FHfsmRuntime::Step(Instance, Event).ActiveLeaf == FAdapter::Buy
			&& Adapter.Facts == FAdapter::HasFood);
	Test.TestTrue(TEXT("Eat executes on the next step"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Consume && Adapter.Facts == FAdapter::Fed);
	Test.TestTrue(TEXT("Plan completes in the GOAP-produced order"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Finished && Adapter.Executed == Plan
			&& Adapter.ExecutedCount == Plan.size());
	Test.TestTrue(TEXT("Normal exit releases the ticket exactly once"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Adapter.BuyExitCount == 1
			&& Adapter.ReleaseCount == 1 && Adapter.CancelCount == 0 && Adapter.ActiveGeneration == 0);
}

void FHfsmGoapIntegrationCases::RunInterrupted(
	FAutomationTestBase& Test, const FHfsmProgram& Program, const FHfsmGoapAdapter::FPlan& Plan)
{
	using FAdapter = FHfsmGoapAdapter;
	FAdapter Adapter{Plan};
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	Test.TestTrue(TEXT("Start the second plan execution"),
		FHfsmRuntime::Start(Program, Instance, &Adapter).ActiveLeaf == FAdapter::Sell);
	Test.TestTrue(TEXT("SellLoot executes before entering BuyFood"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Sell && Adapter.ExecutedCount == 1);
	Test.TestTrue(TEXT("BuyFood is waiting before interrupt"),
		FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting && Adapter.ActiveGeneration != 0);
	const FAdapter::FGeneration Stale = Adapter.ActiveGeneration;
	const FHfsmResult Interrupt = FHfsmRuntime::Step(Instance, FAdapter::Cancel);
	Test.TestTrue(TEXT("Parent interrupt exits BuyFood and cancels its reservation once"),
		Interrupt.ActiveLeaf == FAdapter::Interrupted && Interrupt.Status == EHfsmStatus::Waiting
			&& Adapter.CancelCount == 1 && Adapter.BuyExitCount == 1 && Adapter.ReleaseCount == 1
			&& Adapter.ActiveGeneration == 0);
	const FHfsmEventMask Event = Adapter.OnReply(Stale);
	Test.TestTrue(TEXT("Dropped reply cannot wake the parked fallback or execute Eat"),
		Event == 0 && FHfsmRuntime::Step(Instance, Event).Status == EHfsmStatus::Waiting && Adapter.FallbackTicks == 1
			&& Adapter.ExecutedCount == 1 && Adapter.Executed[0] == FAdapter::SellLoot
			&& Adapter.Facts == FAdapter::HasMoney);
	Test.TestTrue(TEXT("Stopping fallback does not release the reservation again"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Adapter.BuyExitCount == 1
			&& Adapter.ReleaseCount == 1);

	Adapter.ResetFacts();
	Test.TestTrue(TEXT("Restart reuses the same instance and host"),
		FHfsmRuntime::Start(Program, Instance, &Adapter).ActiveLeaf == FAdapter::Sell
			&& FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Sell);
	Test.TestTrue(TEXT("Second activation obtains a different reservation generation"),
		FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FAdapter::Buy && Adapter.ActiveGeneration != 0
			&& Adapter.ActiveGeneration != Stale);
	const FHfsmEventMask StaleWhileWaiting = Adapter.OnReply(Stale);
	Test.TestTrue(TEXT("Stale reply cannot wake the new reservation"),
		StaleWhileWaiting == 0 && FHfsmRuntime::Step(Instance, StaleWhileWaiting).Status == EHfsmStatus::Waiting
			&& Adapter.ExecutedCount == 1);
	Test.TestTrue(TEXT("Stopping the second reservation also releases it exactly once"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Adapter.CancelCount == 2
			&& Adapter.BuyExitCount == 2 && Adapter.ReleaseCount == 2 && Adapter.ActiveGeneration == 0
			&& Adapter.ExecutedCount == 1);
}

bool FHfsmGoapIntegrationTest::RunTest(const FString&)
{
	using FAdapter = FHfsmGoapAdapter;
	const Nexus::GOAP::FGoapRequest Request{FAdapter::HasLoot | FAdapter::HasMoney | FAdapter::HasFood | FAdapter::Fed,
		FAdapter::HasLoot, {FAdapter::Fed, 0}, FAdapter::Actions, {3, 4, 6}};
	Nexus::GOAP::FGoapWorkspace Workspace{4};
	FAdapter::FPlan Plan{};
	const Nexus::GOAP::FGoapResult Result = Nexus::GOAP::FGoapPlanner::Plan(Request, Workspace, Plan);
	constexpr FAdapter::FPlan Expected{FAdapter::SellLoot, FAdapter::BuyFood, FAdapter::Eat};
	if (!TestTrue(TEXT("Real GOAP produces SellLoot, BuyFood and Eat"),
			Result.Status == Nexus::GOAP::EGoapStatus::Found && Result.StepCount == Expected.size() && Plan == Expected))
	{
		return false;
	}
	FHfsmProgram Program;
	if (!TestTrue(TEXT("Adapter program prepares"),
			Program.Prepare(FAdapter::MakeProgram()).Error == EHfsmValidationError::None))
	{
		return false;
	}
	FHfsmGoapIntegrationCases::RunUninterrupted(*this, Program, Plan);
	FHfsmGoapIntegrationCases::RunInterrupted(*this, Program, Plan);
	return true;
}
}

#endif
