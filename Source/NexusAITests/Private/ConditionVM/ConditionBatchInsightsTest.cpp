#include "ConditionBatchFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ProfilingDebugging/MiscTrace.h"

#include <cstddef>
#include <vector>

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchInsightsTest, "NexusAI.Insights.ConditionVMBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FConditionBatchInsightsTest::RunTest(const FString&)
{
	constexpr std::size_t Count = 1024;
	constexpr std::size_t Sweeps = 256;
	FConditionBatchFixture Fixture;
	if (!TestTrue(TEXT("Prepare the same Blackboard-heavy workload as the standalone benchmark"),
			Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, Count)))
	{
		return false;
	}

	const FConditionProgram& Program = Fixture.GetProgram();
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts();
	std::vector<FConditionBatchLane<bool>> Results(Count);
	bool bHasPassed = true;
	TRACE_BEGIN_REGION(TEXT("NexusConditionVM_BlackboardBool"));
	for (std::size_t Sweep = 0; Sweep < Sweeps; ++Sweep)
	{
		if (!Program.EvaluateBatch(Contexts, std::span{Results}))
		{
			bHasPassed = false;
			break;
		}
	}
	TRACE_END_REGION(TEXT("NexusConditionVM_BlackboardBool"));

	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		bool bIsScalar = false;
		const FConditionEvalDiagnostic Expected = Program.Evaluate(Contexts[Index], bIsScalar);
		bHasPassed &= Expected.Error == EConditionEvalError::None && Results[Index].Diagnostic.Error == Expected.Error
				   && Results[Index].Value == bIsScalar;
	}
	return TestTrue(TEXT("Capture preserves the scalar result for every lane"), bHasPassed);
}
}
#endif
