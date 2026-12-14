#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

#include <array>

IMPLEMENT_MODULE(FDefaultModuleImpl, NexusHtnConsumer)

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnDllConsumerTest, "NexusAI.External.HTNDll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHtnDllConsumerTest::RunTest(const FString&)
{
	constexpr FHtnFactMask Visited = 1;
	constexpr FHtnOperatorId Visit = 73;
	constexpr FHtnPayloadId Site = 11;
	constexpr FHtnTaskRef Root{EHtnTaskKind::Primitive, 0};
	constexpr std::array<FHtnPrimitive, 1> Primitives{{{{}, {Visited, 0}, Visit, Site}}};
	FHtnDomain Domain;
	const FHtnDiagnostic Diagnostic = Domain.Prepare({Visited, Primitives, {}, {}, {}});
	if (!TestTrue(TEXT("Prepare and validate through HTN import library"),
			Diagnostic.Error == EHtnValidationError::None && Domain.IsValidTask(Root)))
	{
		return false;
	}

	FHtnWorkspace Workspace{{1, 0, 1, 0}};
	std::array<FHtnPlanStep, 1> Orders{};
	const FHtnResult Result = FHtnPlanner::Plan(Domain, {Root, 0, {}}, Workspace, {Orders, {}});
	return TestTrue(TEXT("Plan and publish order in the independent consumer"),
		Workspace.GetLimits().AgendaNodes == 1 && Result.Status == EHtnStatus::Found && Result.StepCount == 1
			&& Result.FinalFacts == Visited && Orders[0].OperatorId == Visit && Orders[0].PayloadId == Site);
}
}

#endif
