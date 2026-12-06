#include "HfsmBenchmarkCase.h"

#include "Hfsm/HfsmReadyFilter.h"

#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmBenchmarkTest, "NexusAI.Performance.HFSM.Baseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHfsmInsightsTest, "NexusAI.Insights.HFSM", EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

class FHfsmBenchmarkRunner
{
public:
	static void Run(FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, std::size_t AgentCount,
		bool bIsCapturing = false);
	static void CaptureReadyFilter(FAutomationTestBase& Test);

private:
	using FAgents = std::vector<std::unique_ptr<FHfsmInstance>>;
	static constexpr FHfsmStateId Root = 0;
	static constexpr FHfsmStateId First = 1;
	static constexpr FHfsmStateId Second = 2;
	static constexpr FHfsmEventMask Flip = 1;
	static constexpr std::size_t Samples = 41;
	static constexpr std::size_t Sweeps = 64;
	static_assert(Sweeps % 2 == 0);
	static constexpr double MicrosPerSecond = 1000000.0;

	static void Enter(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static void Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason Reason) noexcept;

	[[nodiscard]] static FHfsmProgramDefinition MakeProgram(bool bHasTransitions);
	[[nodiscard]] static std::size_t RunBatch(const FAgents& Agents, FHfsmEventMask Events, std::size_t SweepCount);
	static void CaptureSteps(
		FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, const FAgents& Agents, FHfsmEventMask Events);
	static void MeasureSteps(
		FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, const FAgents& Agents, FHfsmEventMask Events);
};

void FHfsmBenchmarkRunner::Enter(void*, const FHfsmTaskArgs&) noexcept {}

FHfsmTaskResult FHfsmBenchmarkRunner::Tick(void* Context, const FHfsmTaskArgs&) noexcept
{
	return *static_cast<const FHfsmTaskResult*>(Context);
}

void FHfsmBenchmarkRunner::Exit(void*, const FHfsmTaskArgs&, EHfsmExitReason) noexcept {}

FHfsmProgramDefinition FHfsmBenchmarkRunner::MakeProgram(const bool bHasTransitions)
{
	constexpr FHfsmId Invalid = FHfsmLimits::InvalidId;
	static constexpr std::array<FHfsmState, 3> States{{
		{Invalid, First},
		{Root, Invalid, 0, 1},
		{Root, Invalid, 1, 1},
	}};
	static constexpr std::array<FHfsmTaskBinding, 2> Bindings{{{0}, {0}}};
	static constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
	static constexpr std::array<FHfsmTransition, 2> Transitions{{
		{First, Second, EHfsmTrigger::Event, Flip},
		{Second, First, EHfsmTrigger::Event, Flip},
	}};
	const std::span<const FHfsmTransition> ActiveTransitions =
		bHasTransitions ? std::span<const FHfsmTransition>{Transitions} : std::span<const FHfsmTransition>{};
	return {States, Bindings, Tasks, {}, ActiveTransitions};
}

std::size_t FHfsmBenchmarkRunner::RunBatch(
	const FAgents& Agents, const FHfsmEventMask Events, const std::size_t SweepCount)
{
	std::size_t LeafSum = 0;
	for (std::size_t Sweep = 0; Sweep < SweepCount; ++Sweep)
	{
		for (const std::unique_ptr<FHfsmInstance>& Agent : Agents)
		{
			LeafSum += FHfsmRuntime::Step(*Agent, Events).ActiveLeaf;
		}
	}
	return LeafSum;
}

void FHfsmBenchmarkRunner::Run(FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload,
	const std::size_t AgentCount, const bool bIsCapturing)
{
	FHfsmProgram Program;
	if (!Test.TestTrue(TEXT("Benchmark program prepares"),
			Program.Prepare(MakeProgram(Workload.bHasTransitions)).Error == EHfsmValidationError::None))
	{
		return;
	}
	FHfsmTaskResult TickResult = Workload.TickResult;
	FAgents Agents;
	Agents.reserve(AgentCount);
	const FHfsmEventMask Events = Workload.bHasTransitions ? Flip : Workload.StepEvents;
	const EHfsmStatus ExpectedStatus =
		TickResult.Status == EHfsmTaskStatus::Waiting ? EHfsmStatus::Waiting : EHfsmStatus::Running;

	for (std::size_t Index = 0; Index < AgentCount; ++Index)
	{
		Agents.push_back(std::make_unique<FHfsmInstance>(Program.GetRequiredBindingCount()));
		FHfsmInstance& Agent = *Agents.back();
		const FHfsmResult Start = FHfsmRuntime::Start(Program, Agent, &TickResult);
		const FHfsmResult Warm = FHfsmRuntime::Step(Agent, Events);
		Test.TestTrue(
			TEXT("Warmup matches workload"), Start.ActiveLeaf == First && Warm.Status == ExpectedStatus
												 && Warm.ActiveLeaf == (Workload.bHasTransitions ? Second : First));
	}

	if (bIsCapturing)
	{
		CaptureSteps(Test, Workload, Agents, Events);
	}
	else
	{
		MeasureSteps(Test, Workload, Agents, Events);
	}

	for (const std::unique_ptr<FHfsmInstance>& Agent : Agents)
	{
		Test.TestTrue(TEXT("Benchmark instance stops cleanly"), FHfsmRuntime::Stop(*Agent).Status == EHfsmStatus::Idle);
	}
}

void FHfsmBenchmarkRunner::MeasureSteps(
	FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, const FAgents& Agents, const FHfsmEventMask Events)
{
	std::array<double, Samples> Times{};
	std::size_t Checksum = 0;
	const std::size_t AgentCount = Agents.size();
	const std::size_t BatchSteps = Sweeps * AgentCount;
	for (double& Time : Times)
	{
		const double Begin = FPlatformTime::Seconds();
		Checksum += RunBatch(Agents, Events, Sweeps);
		Time = (FPlatformTime::Seconds() - Begin) * MicrosPerSecond / static_cast<double>(BatchSteps);
	}
	const std::size_t Expected =
		Workload.bHasTransitions ? Samples * (BatchSteps / 2) * (First + Second) : Samples * BatchSteps * First;
	Test.TestTrue(TEXT("Measured path sequence matches workload"), Checksum == Expected);
	std::ranges::sort(Times);
	constexpr std::size_t Median = Samples / 2;
	constexpr std::size_t P95 = (Samples * 95 + 99) / 100 - 1;
	const std::size_t InstanceBytes = Agents.front()->GetStorageBytes();
	Test.AddInfo(FString::Printf(TEXT("NexusHFSM %s agents=%llu instance_bytes=%llu median_us=%.4f p95_us=%.4f"),
		Workload.Label, static_cast<unsigned long long>(AgentCount), static_cast<unsigned long long>(InstanceBytes),
		Times[Median], Times[P95]));
}

void FHfsmBenchmarkRunner::CaptureSteps(
	FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, const FAgents& Agents, const FHfsmEventMask Events)
{
	const FString Region = FString::Printf(TEXT("NexusHFSM_%s"), Workload.Label);
	constexpr std::size_t CaptureSweeps = 16;
	std::size_t Checksum = 0;
	TRACE_BEGIN_REGION(*Region)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*Region);
		Checksum = RunBatch(Agents, Events, CaptureSweeps);
	}
	TRACE_END_REGION(*Region)
	const std::size_t Steps = CaptureSweeps * Agents.size();
	const std::size_t Expected = Workload.bHasTransitions ? (Steps / 2) * (First + Second) : Steps * First;
	Test.TestTrue(TEXT("Traced path sequence matches workload"), Checksum == Expected);
}

void FHfsmBenchmarkRunner::CaptureReadyFilter(FAutomationTestBase& Test)
{
	constexpr std::size_t Agents = FHfsmReadyFilter::MaxAgents;
	constexpr std::size_t WakeStride = 16;
	constexpr std::size_t Batches = 1024;
	std::array<FHfsmEventMask, Agents> Interests{};
	std::array<FHfsmEventMask, Agents> Events{};
	Interests.fill(Flip);
	for (std::size_t Index = 0; Index < Events.size(); Index += WakeStride)
	{
		Events[Index] = Flip;
	}
	const FHfsmReadinessBatch Batch{Interests, Events};
	constexpr const TCHAR* Region = TEXT("NexusHFSM_BatchSparse");
	std::size_t ReadyCount = 0;
	TRACE_BEGIN_REGION(Region)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(Region);
		for (std::size_t Index = 0; Index < Batches; ++Index)
		{
			ReadyCount += static_cast<std::size_t>(std::popcount(FHfsmReadyFilter::GetReadyMask(Batch).value_or(0)));
		}
	}
	TRACE_END_REGION(Region)
	Test.TestTrue(
		TEXT("Traced batches produce the expected sparse mask"), ReadyCount == Batches * (Agents / WakeStride));
}

bool FHfsmInsightsTest::RunTest(const FString&)
{
	constexpr FHfsmEventMask Wake = 2;
	constexpr std::size_t Agents = 1024;
	FHfsmBenchmarkRunner::Run(*this, {TEXT("Runnable"), {EHfsmTaskStatus::Running}}, Agents, true);
	FHfsmBenchmarkRunner::Run(*this, {TEXT("Waiting"), {EHfsmTaskStatus::Waiting, Wake}}, Agents, true);
	FHfsmBenchmarkRunner::Run(*this, {TEXT("ParkedWake"), {EHfsmTaskStatus::Waiting, Wake}, false, Wake}, Agents, true);
	FHfsmBenchmarkRunner::Run(*this, {TEXT("TransitionHeavy"), {EHfsmTaskStatus::Running}, true}, Agents, true);
	FHfsmBenchmarkRunner::CaptureReadyFilter(*this);
	return true;
}

bool FHfsmBenchmarkTest::RunTest(const FString&)
{
	constexpr FHfsmEventMask Wake = 2;
	constexpr std::array<FHfsmBenchmarkCase, 3> Workloads{{
		{TEXT("Runnable"), {EHfsmTaskStatus::Running}},
		{TEXT("Waiting"), {EHfsmTaskStatus::Waiting, Wake}},
		{TEXT("TransitionHeavy"), {EHfsmTaskStatus::Running}, true},
	}};
	constexpr std::array<std::size_t, 2> AgentCounts{1, 1000};
	for (const FHfsmBenchmarkCase& Workload : Workloads)
	{
		for (const std::size_t AgentCount : AgentCounts)
		{
			FHfsmBenchmarkRunner::Run(*this, Workload, AgentCount);
		}
	}
	return true;
}
}

#endif
