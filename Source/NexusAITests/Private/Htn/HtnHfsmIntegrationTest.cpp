#include "Htn/HtnPlanner.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"
#include "Hfsm/HfsmRuntime.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
using namespace Nexus::HFSM;

class FHtnHfsmAdapter
{
public:
	static constexpr FHtnFactMask Ready = 1;
	static constexpr FHtnFactMask Surveyed = 2;
	static constexpr FHtnFactMask Reported = 4;
	static constexpr FHtnOperatorId PrepareEquipment = 101;
	static constexpr FHtnOperatorId Survey = 207;
	static constexpr FHtnOperatorId Report = 304;
	static constexpr FHtnPayloadId SurveySector = 18;
	static constexpr FHfsmEventMask SurveyDone = 1;
	static constexpr FHfsmEventMask Interrupt = 2;
	static constexpr FHfsmStateId Root = 0;
	static constexpr FHfsmStateId EquipState = 1;
	static constexpr FHfsmStateId SurveyState = 2;
	static constexpr FHfsmStateId ReportState = 3;
	static constexpr FHfsmStateId Finished = 4;
	static constexpr FHfsmStateId Cancelled = 5;
	static constexpr std::size_t OrderCount = 3;
	using FOrders = std::array<FHtnPlanStep, OrderCount>;

	explicit FHtnHfsmAdapter(const FOrders& InOrders)
		: Orders(InOrders)
	{
	}

	static FHfsmProgramDefinition MakeProgram() noexcept;
	static FHtnDomainDefinition MakeDomain() noexcept;

	FOrders Executed{};
	std::size_t ExecutedCount = 0;
	FHtnFactMask Facts = 0;
	std::size_t SurveyExits = 0;
	std::size_t Releases = 0;
	bool bHasReservation = false;

private:
	static void Enter(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static void Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason) noexcept;
	FHfsmTaskResult Execute(const FHtnPlanStep& Order) noexcept;

	const FOrders& Orders;
};

FHfsmProgramDefinition FHtnHfsmAdapter::MakeProgram() noexcept
{
	constexpr FHfsmId Invalid = FHfsmLimits::InvalidId;
	static constexpr std::array<FHfsmState, 6> States{{
		{Invalid, EquipState},
		{Root, Invalid, 0, 1},
		{Root, Invalid, 1, 1},
		{Root, Invalid, 2, 1},
		{Root, Invalid, OrderCount, 1},
		{Root, Invalid, OrderCount + 1, 1},
	}};
	static constexpr std::array<FHfsmTaskBinding, OrderCount + 2> Bindings{{{0}, {0}, {0}, {0}, {0}}};
	static constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
	static constexpr std::array<FHfsmTransition, 4> Transitions{{
		{EquipState, SurveyState, EHfsmTrigger::Success},
		{SurveyState, ReportState, EHfsmTrigger::Success},
		{ReportState, Finished, EHfsmTrigger::Success},
		{Root, Cancelled, EHfsmTrigger::Event, Interrupt},
	}};
	return {States, Bindings, Tasks, {}, Transitions};
}

FHtnDomainDefinition FHtnHfsmAdapter::MakeDomain() noexcept
{
	static constexpr std::array<FHtnPrimitive, OrderCount> Primitives{{
		{{Surveyed, 0}, {Reported, 0}, Report, 0},
		{{}, {Ready, 0}, PrepareEquipment, 0},
		{{Ready, 0}, {Surveyed, 0}, Survey, SurveySector},
	}};
	static constexpr std::array<FHtnCompound, 1> Compounds{{{0, 1}}};
	static constexpr std::array<FHtnMethod, 1> Methods{{{{}, 0, 0, OrderCount}}};
	static constexpr std::array<FHtnTaskRef, OrderCount> Subtasks{{
		{EHtnTaskKind::Primitive, 1},
		{EHtnTaskKind::Primitive, 2},
		{EHtnTaskKind::Primitive, 0},
	}};
	return {Ready | Surveyed | Reported, Primitives, Compounds, Methods, Subtasks};
}

void FHtnHfsmAdapter::Enter(void* Context, const FHfsmTaskArgs& Args) noexcept
{
	FHtnHfsmAdapter& Host = *static_cast<FHtnHfsmAdapter*>(Context);
	if (Args.Binding < Host.Orders.size() && Host.Orders[Args.Binding].OperatorId == Survey)
	{
		Host.bHasReservation = true;
	}
}

FHfsmTaskResult FHtnHfsmAdapter::Tick(void* Context, const FHfsmTaskArgs& Args) noexcept
{
	FHtnHfsmAdapter& Host = *static_cast<FHtnHfsmAdapter*>(Context);
	if (Args.Binding >= Host.Orders.size())
	{
		return {EHfsmTaskStatus::Waiting, SurveyDone};
	}
	const FHtnPlanStep& Order = Host.Orders[Args.Binding];
	if (Order.OperatorId == Survey && (Args.Events & SurveyDone) == 0)
	{
		return {EHfsmTaskStatus::Waiting, SurveyDone};
	}
	return Host.Execute(Order);
}

void FHtnHfsmAdapter::Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason) noexcept
{
	FHtnHfsmAdapter& Host = *static_cast<FHtnHfsmAdapter*>(Context);
	if (Args.Binding < Host.Orders.size() && Host.Orders[Args.Binding].OperatorId == Survey)
	{
		++Host.SurveyExits;
		if (Host.bHasReservation)
		{
			++Host.Releases;
			Host.bHasReservation = false;
		}
	}
}

FHfsmTaskResult FHtnHfsmAdapter::Execute(const FHtnPlanStep& Order) noexcept
{
	if (ExecutedCount == Executed.size())
	{
		return {EHfsmTaskStatus::Failed};
	}

	switch (Order.OperatorId)
	{
		case PrepareEquipment:
			Facts |= Ready;
			break;
		case Survey:
			if ((Facts & Ready) == 0 || !bHasReservation || Order.PayloadId != SurveySector)
			{
				return {EHfsmTaskStatus::Failed};
			}
			Facts |= Surveyed;
			break;
		case Report:
			if ((Facts & Surveyed) == 0)
			{
				return {EHfsmTaskStatus::Failed};
			}
			Facts |= Reported;
			break;
		default:
			return {EHfsmTaskStatus::Failed};
	}
	Executed[ExecutedCount] = Order;
	++ExecutedCount;
	return {EHfsmTaskStatus::Succeeded};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnHfsmIntegrationTest, "NexusAI.HTN.HFSMIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHtnHfsmCases
{
public:
	static void Run(FAutomationTestBase& Test, const FHfsmProgram& Program, const FHtnHfsmAdapter::FOrders& Orders,
		FHtnFactMask SimulatedFacts, bool bIsInterrupted);
};

void FHtnHfsmCases::Run(FAutomationTestBase& Test, const FHfsmProgram& Program, const FHtnHfsmAdapter::FOrders& Orders,
	const FHtnFactMask SimulatedFacts, const bool bIsInterrupted)
{
	using FHost = FHtnHfsmAdapter;
	FHost Host{Orders};
	FHfsmInstance Instance{Program.GetRequiredBindingCount()};
	Test.TestTrue(TEXT("Start with live facts untouched by planning"),
		FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::EquipState && Host.Facts == 0);
	Test.TestTrue(TEXT("Execute the first order"), FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FHost::EquipState
													   && Host.ExecutedCount == 1
													   && Host.Executed[0].OperatorId == FHost::PrepareEquipment);
	Test.TestTrue(TEXT("Survey waits with an active reservation"),
		FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting && Host.bHasReservation);
	if (bIsInterrupted)
	{
		Test.TestTrue(TEXT("Parent interrupt exits the active survey and releases it once"),
			FHfsmRuntime::Step(Instance, FHost::Interrupt).ActiveLeaf == FHost::Cancelled && Host.SurveyExits == 1
				&& Host.Releases == 1 && !Host.bHasReservation);
		Test.TestTrue(TEXT("Late completion executes no more orders"),
			FHfsmRuntime::Step(Instance, FHost::SurveyDone).ActiveLeaf == FHost::Cancelled && Host.ExecutedCount == 1
				&& Host.Facts == FHost::Ready);
	}
	else
	{
		Test.TestTrue(TEXT("Survey executes on completion and uses the planned payload"),
			FHfsmRuntime::Step(Instance, FHost::SurveyDone).ActiveLeaf == FHost::SurveyState
				&& Host.Executed[1].OperatorId == FHost::Survey && Host.Executed[1].PayloadId == FHost::SurveySector);
		Test.TestTrue(TEXT("Execute the final order"), FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FHost::ReportState
														   && Host.ExecutedCount == Orders.size()
														   && Host.Executed[2].OperatorId == FHost::Report);
		Test.TestTrue(TEXT("Completed live facts match the prediction"),
			FHfsmRuntime::Step(Instance, 0).ActiveLeaf == FHost::Finished && Host.Facts == SimulatedFacts);
	}
	Test.TestTrue(TEXT("Stop preserves exactly one survey exit and release"),
		FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.SurveyExits == 1 && Host.Releases == 1);
}

bool FHtnHfsmIntegrationTest::RunTest(const FString&)
{
	FHtnDomain Domain;
	FHfsmProgram Program;
	const FHtnDiagnostic Htn = Domain.Prepare(FHtnHfsmAdapter::MakeDomain());
	const FHfsmDiagnostic Hfsm = Program.Prepare(FHtnHfsmAdapter::MakeProgram());
	if (!TestEqual(TEXT("Prepare HTN domain"), static_cast<int>(Htn.Error), static_cast<int>(EHtnValidationError::None))
		|| !TestEqual(
			TEXT("Prepare HFSM program"), static_cast<int>(Hfsm.Error), static_cast<int>(EHfsmValidationError::None)))
	{
		return false;
	}

	FHtnHfsmAdapter::FOrders Orders{};
	std::array<FHtnMethodTraceEntry, 1> Trace{};
	FHtnWorkspace Workspace{{Orders.size() + 1, 1, Orders.size(), Trace.size()}};
	const FHtnResult Plan = FHtnPlanner::Plan(Domain, {{EHtnTaskKind::Compound, 0}, 0, {}}, Workspace, {Orders, Trace});
	if (!TestTrue(TEXT("Plan all three orders"), Plan.Status == EHtnStatus::Found && Plan.StepCount == Orders.size()))
	{
		return false;
	}

	FHtnHfsmCases::Run(*this, Program, Orders, Plan.FinalFacts, false);
	FHtnHfsmCases::Run(*this, Program, Orders, Plan.FinalFacts, true);
	return true;
}
}

#endif
