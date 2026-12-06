#include "HfsmTestHost.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
FHfsmTestHost::FHfsmTestHost()
{
	Trace.reserve(TraceCapacity);
}

FHfsmProgramDefinition FHfsmTestHost::MakeProgram(
	const std::span<const FHfsmTransition> Transitions, const std::span<const FHfsmGuard> Guards) noexcept
{
	return {States, Bindings, Tasks, Guards, Transitions};
}

bool FHfsmTestHost::IsClean() const noexcept
{
	return !bHasLifecycleError && std::ranges::count(Active, true) == 0;
}

void FHfsmTestHost::Enter(void* Context, const FHfsmTaskArgs& Args) noexcept
{
	FHfsmTestHost& Host = *static_cast<FHfsmTestHost*>(Context);
	Host.bHasLifecycleError |= Host.Active[Args.Binding];
	Host.Active[Args.Binding] = true;
	Host.Trace.push_back({Entered, Args.State, Args.Binding, Args.Events});
}

FHfsmTaskResult FHfsmTestHost::Tick(void* Context, const FHfsmTaskArgs& Args) noexcept
{
	FHfsmTestHost& Host = *static_cast<FHfsmTestHost*>(Context);
	Host.bHasLifecycleError |= !Host.Active[Args.Binding];
	Host.Trace.push_back({Ticked, Args.State, Args.Binding, Args.Events});
	return Host.TickResults[Args.Binding];
}

void FHfsmTestHost::Exit(void* Context, const FHfsmTaskArgs& Args, const EHfsmExitReason Reason) noexcept
{
	FHfsmTestHost& Host = *static_cast<FHfsmTestHost*>(Context);
	Host.bHasLifecycleError |= !Host.Active[Args.Binding];
	Host.Active[Args.Binding] = false;
	Host.Trace.push_back({Exited, Args.State, Args.Binding, Args.Events, Reason});
}
}

#endif
