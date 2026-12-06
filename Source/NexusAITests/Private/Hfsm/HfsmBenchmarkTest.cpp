#include "HfsmBenchmarkCase.h"

#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmBenchmarkTest, "NexusAI.Performance.HFSM.Baseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

class FHfsmBenchmarkRunner
{
public:
	static void Run(FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, std::size_t AgentCount);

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
	[[nodiscard]] static std::size_t RunBatch(const FAgents& Agents, FHfsmEventMask Events);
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

std::size_t FHfsmBenchmarkRunner::RunBatch(const FAgents& Agents, const FHfsmEventMask Events)
{
	std::size_t LeafSum = 0;
	for (std::size_t Sweep = 0; Sweep < Sweeps; ++Sweep)
	{
		for (const std::unique_ptr<FHfsmInstance>& Agent : Agents)
		{
			LeafSum += FHfsmRuntime::Step(*Agent, Events).ActiveLeaf;
		}
	}
	return LeafSum;
}

void FHfsmBenchmarkRunner::Run(
	FAutomationTestBase& Test, const FHfsmBenchmarkCase& Workload, const std::size_t AgentCount)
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
	const FHfsmEventMask Events = Workload.bHasTransitions ? Flip : 0;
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

	std::array<double, Samples> Times{};
	std::size_t Checksum = 0;
	const std::size_t BatchSteps = Sweeps * AgentCount;
	for (double& Time : Times)
	{
		const double Begin = FPlatformTime::Seconds();
		Checksum += RunBatch(Agents, Events);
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

	for (const std::unique_ptr<FHfsmInstance>& Agent : Agents)
	{
		Test.TestTrue(TEXT("Benchmark instance stops cleanly"), FHfsmRuntime::Stop(*Agent).Status == EHfsmStatus::Idle);
	}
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
