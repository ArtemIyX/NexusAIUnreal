#include "HfsmTestHost.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmReplayTest, "NexusAI.HFSM.ReplayAndReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHfsmReplayAgent
{
public:
	using FHost = FHfsmTestHost;
	using FGenerator = std::uint32_t;
	static constexpr std::size_t Steps = 96;

	explicit FHfsmReplayAgent(const FHfsmProgram& Program);
	[[nodiscard]] bool Start() noexcept;
	[[nodiscard]] bool Stop() noexcept;
	[[nodiscard]] bool Advance(FGenerator Value);
	[[nodiscard]] bool Matches(const FHfsmReplayAgent& Other) const;
	[[nodiscard]] static FGenerator Generate(FGenerator Previous) noexcept;

private:
	const FHfsmProgram& Program;
	FHost Host;
	FHfsmInstance Instance;
	std::vector<FHfsmStateId> PathHistory;
	std::vector<FHfsmTransitionId> TransitionHistory;
	std::vector<EHfsmStatus> StatusHistory;
};

FHfsmReplayAgent::FHfsmReplayAgent(const FHfsmProgram& InProgram)
	: Program(InProgram)
	, Instance(Program.GetRequiredBindingCount())
{
	Host.TickResults[FHost::LeafBinding] = {EHfsmTaskStatus::Waiting, FHost::Wake};
	Host.TickResults[FHost::OtherBinding] = {EHfsmTaskStatus::Waiting, FHost::Alternate};
	PathHistory.reserve(Steps * (FHfsmLimits::MaxDepth + 1));
	TransitionHistory.reserve(Steps);
	StatusHistory.reserve(Steps);
}

bool FHfsmReplayAgent::Start() noexcept
{
	return FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == FHost::Leaf;
}

bool FHfsmReplayAgent::Stop() noexcept
{
	return FHfsmRuntime::Stop(Instance, EHfsmExitReason::Interrupted).Status == EHfsmStatus::Idle && Host.IsClean();
}

bool FHfsmReplayAgent::Advance(const FGenerator Value)
{
	constexpr FGenerator RestartFlag = 1 << 8;
	constexpr FGenerator RestartCondition = RestartFlag | (RestartFlag >> 1);
	if ((Value & RestartCondition) == RestartFlag && (!Stop() || !Start()))
	{
		return false;
	}
	const FHfsmResult Step = FHfsmRuntime::Step(Instance, Value & (FHost::Wake | FHost::Interrupt | FHost::Alternate));
	TransitionHistory.push_back(Step.Transition);
	StatusHistory.push_back(Step.Status);
	const std::span<const FHfsmStateId> Path = Instance.GetActivePath();
	PathHistory.insert(PathHistory.end(), Path.begin(), Path.end());
	PathHistory.push_back(FHfsmLimits::InvalidId);
	return Step.Status == EHfsmStatus::Running || Step.Status == EHfsmStatus::Waiting;
}

bool FHfsmReplayAgent::Matches(const FHfsmReplayAgent& Other) const
{
	return Host.Trace == Other.Host.Trace && PathHistory == Other.PathHistory
		&& TransitionHistory == Other.TransitionHistory && StatusHistory == Other.StatusHistory;
}

FHfsmReplayAgent::FGenerator FHfsmReplayAgent::Generate(const FGenerator Previous) noexcept
{
	constexpr FGenerator Multiplier = 1664525;
	constexpr FGenerator Increment = 1013904223;
	return Previous * Multiplier + Increment;
}

bool FHfsmReplayTest::RunTest(const FString&)
{
	using FHost = FHfsmTestHost;
	constexpr std::array<FHfsmTransition, 3> Transitions{{
		{FHost::Leaf, FHost::Other, EHfsmTrigger::Event, FHost::Interrupt},
		{FHost::Other, FHost::Branch, EHfsmTrigger::Event, FHost::Wake | FHost::Alternate},
		{FHost::Leaf, FHost::Branch, EHfsmTrigger::Event, FHost::Alternate},
	}};
	FHfsmProgram Shared;
	FHfsmProgram Reference;
	const FHfsmProgramDefinition Definition = FHost::MakeProgram(Transitions);
	if (!TestTrue(
			TEXT("Both copies prepare"), Shared.Prepare(Definition).Error == EHfsmValidationError::None
											 && Reference.Prepare(Definition).Error == EHfsmValidationError::None))
	{
		return false;
	}
	FHfsmReplayAgent First{Shared};
	FHfsmReplayAgent Second{Shared};
	FHfsmReplayAgent Independent{Reference};
	if (!TestTrue(TEXT("Three separate hosts start"), First.Start() && Second.Start() && Independent.Start()))
	{
		return false;
	}
	constexpr FHfsmReplayAgent::FGenerator Seed = 0x37a920ae;
	FHfsmReplayAgent::FGenerator Value = Seed;
	for (std::size_t Index = 0; Index < FHfsmReplayAgent::Steps; ++Index)
	{
		Value = FHfsmReplayAgent::Generate(Value);
		if (!TestTrue(TEXT("Interleaved agents remain valid across interruptions"),
				First.Advance(Value) && Second.Advance(Value)))
		{
			return false;
		}
	}
	Value = Seed;
	for (std::size_t Index = 0; Index < FHfsmReplayAgent::Steps; ++Index)
	{
		Value = FHfsmReplayAgent::Generate(Value);
		if (!TestTrue(TEXT("Independent replay remains valid across interruptions"), Independent.Advance(Value)))
		{
			return false;
		}
	}
	TestTrue(TEXT("All enters and exits balance with zero live activations"),
		First.Stop() && Second.Stop() && Independent.Stop());
	TestTrue(TEXT("Interleaved agents sharing a program match an independent replay byte for byte in logical fields"),
		First.Matches(Second) && First.Matches(Independent));
	return true;
}
}

#endif
