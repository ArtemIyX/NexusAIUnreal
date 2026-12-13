#include "HfsmFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
using namespace Nexus::HFSM;
using namespace Nexus::HFSM::Tests;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
int main()
{
	FFixture Fixture;
	Fixture.Transitions = {{{1, 2, EHfsmTrigger::Event, 1}, {2, 1, EHfsmTrigger::Success}}};
	auto Definition = Fixture.Definition();
	Definition.Guards = {};
	FHfsmProgram Program;
	FHfsmInstance Instance;
	Require(Program.Prepare(Definition).Error == EHfsmValidationError::None && Instance.Prepare(2) == EHfsmStatus::Ready, "runtime preparation");
	FHost Host;
	Require(FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == 1, "hierarchy initial path enters leaf");
	Require(FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting && Instance.GetParkedEventMask() == 3, "waiting tasks park on task and transition event union");
	const auto Ticks = Host.Ticks;
	Require(FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting && Host.Ticks == Ticks, "parked miss executes no callback");
	Require(FHfsmRuntime::Step(Instance, 1).Transition == 0 && Instance.GetActivePath().back() == 2, "wake event selects declared transition");
	const auto Completion = FHfsmRuntime::Step(Instance, 0);
	Require(Completion.Transition == 1 && Completion.CompletingState == 2 && Completion.ActiveLeaf == 1, "completion routes back on following step");
	Require(FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.Enters == Host.Exits, "runtime exits all live bindings");
	const auto Expected = [](std::uint64_t Kind, FHfsmStateId State, FHfsmBindingId Binding)
	{
		return (Kind << 56) | (std::uint64_t(State) << 32) | Binding;
	};
	const std::array<std::uint64_t, 9> Golden{{Expected(1, 1, 0), Expected(2, 1, 0), Expected(3, 1, 0),
		Expected(1, 2, 1), Expected(2, 2, 1), Expected(3, 2, 1), Expected(1, 1, 0), Expected(2, 1, 0), Expected(3, 1, 0)}};
	Require(Host.TraceCount == Golden.size() && std::equal(Golden.begin(), Golden.end(), Host.Trace.begin()), "ordered entry tick exit trace matches golden hierarchy and completion behavior");
	FHfsmInstance Replay(2);
	FHost ReplayHost;
	Require(FHfsmRuntime::Start(Program, Replay, &ReplayHost).ActiveLeaf == 1, "fresh instance replay start");
	for (const auto Events : {FHfsmEventMask{0}, FHfsmEventMask{0}, FHfsmEventMask{1}, FHfsmEventMask{0}})
	{
		static_cast<void>(FHfsmRuntime::Step(Replay, Events));
	}
	Require(FHfsmRuntime::Stop(Replay).Status == EHfsmStatus::Idle && ReplayHost.Trace == Host.Trace
		&& ReplayHost.TraceCount == Host.TraceCount, "fresh instance replay produces identical ordered semantic trace");
	Require(Probe::Calibrate(), "runtime allocation probe calibration");
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		Support::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 1000; ++Index)
		{
			Require(FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == 1, "hot start");
			Require(FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting, "hot park");
			Require(FHfsmRuntime::Step(Instance, 0).Status == EHfsmStatus::Waiting, "hot parked miss");
			Require(FHfsmRuntime::Step(Instance, 1).Transition == 0, "hot event");
			Require(FHfsmRuntime::Step(Instance, 0).Transition == 1, "hot completion");
			Require(FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle, "hot stop");
		}
	}
	Require(Probe::End() == 0 && Support::FFallibleAllocation::AllocationAttempts() == Before, "actual start step parked transition completion stop allocate zero ordinary aligned and fallible bytes");
	for (unsigned Priority = 0; Priority < 2; ++Priority)
	{
		Fixture.Transitions = {{{1, 2, EHfsmTrigger::Event, 1, FHfsmLimits::InvalidId, static_cast<FHfsmPriority>(Priority)},
			{0, 2, EHfsmTrigger::Event, 1}}};
		auto Ranked = Fixture.Definition();
		Ranked.Guards = {};
		FHfsmProgram P;
		FHfsmInstance I(2);
		FHost H;
		Require(P.Prepare(Ranked).Error == EHfsmValidationError::None, "ranked hierarchy preparation");
		Require(FHfsmRuntime::Start(P, I, &H).ActiveLeaf == 1, "ranked start");
		Require(FHfsmRuntime::Step(I, 1).Transition == (Priority == 0 ? 1U : 0U), "shallower source wins equal priority and higher priority overrides source depth");
		Require(FHfsmRuntime::Stop(I).Status == EHfsmStatus::Idle, "ranked stop");
	}
	return 0;
}
