#include "HfsmGoapAdapter.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
FHfsmGoapAdapter::FHfsmGoapAdapter(const FPlan& InPlan)
	: Plan(InPlan)
{
}

FHfsmProgramDefinition FHfsmGoapAdapter::MakeProgram() noexcept
{
	constexpr FHfsmId Invalid = FHfsmLimits::InvalidId;
	static constexpr std::array<FHfsmState, 6> States{{
		{Invalid, Sell},
		{Root, Invalid, 0, 1},
		{Root, Invalid, 1, 1},
		{Root, Invalid, 2, 1},
		{Root, Invalid, 3, 1},
		{Root, Invalid, 4, 1},
	}};
	static constexpr std::array<FHfsmTaskBinding, 5> Bindings{{{0}, {0}, {0}, {0}, {0}}};
	static constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
	static constexpr std::array<FHfsmTransition, 4> Transitions{{
		{Sell, Buy, EHfsmTrigger::Success},
		{Buy, Consume, EHfsmTrigger::Success},
		{Consume, Finished, EHfsmTrigger::Success},
		{Root, Interrupted, EHfsmTrigger::Event, Cancel},
	}};
	return {States, Bindings, Tasks, {}, Transitions};
}

FHfsmEventMask FHfsmGoapAdapter::OnReply(const FGeneration Generation) const noexcept
{
	return Generation != 0 && Generation == ActiveGeneration ? Receipt : 0;
}

void FHfsmGoapAdapter::ResetFacts() noexcept
{
	Facts = HasLoot;
	ExecutedCount = 0;
	Executed.fill(0);
}

void FHfsmGoapAdapter::Enter(void*, const FHfsmTaskArgs&) noexcept {}

FHfsmTaskResult FHfsmGoapAdapter::Tick(void* Context, const FHfsmTaskArgs& Args) noexcept
{
	return static_cast<FHfsmGoapAdapter*>(Context)->Advance(Args);
}

void FHfsmGoapAdapter::Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason) noexcept
{
	FHfsmGoapAdapter& Adapter = *static_cast<FHfsmGoapAdapter*>(Context);
	if (Args.State != Buy)
	{
		return;
	}
	++Adapter.BuyExitCount;
	if (Adapter.ActiveGeneration == 0)
	{
		return;
	}
	++Adapter.ReleaseCount;
	if (!Adapter.bHasReceipt)
	{
		++Adapter.CancelCount;
	}
	Adapter.ActiveGeneration = 0;
	Adapter.bHasReceipt = false;
}

FHfsmTaskResult FHfsmGoapAdapter::Advance(const FHfsmTaskArgs& Args) noexcept
{
	if (Args.State == Finished || Args.State == Interrupted)
	{
		++FallbackTicks;
		return {EHfsmTaskStatus::Waiting, Receipt};
	}
	const Nexus::GOAP::FGoapActionId ActionId = Plan[Args.Binding];
	if (ActionId == BuyFood && WaitsForReceipt(Args.Events))
	{
		return {EHfsmTaskStatus::Waiting, Receipt};
	}
	return Execute(ActionId);
}

FHfsmTaskResult FHfsmGoapAdapter::Execute(const Nexus::GOAP::FGoapActionId ActionId) noexcept
{
	using Nexus::GOAP::Tests::FGoapTestAssertions;
	const decltype(Actions.cbegin()) Action = std::ranges::find(Actions, ActionId, &Nexus::GOAP::FGoapAction::Id);
	if (Action == Actions.end() || ExecutedCount >= Executed.size()
		|| !FGoapTestAssertions::Matches(Facts, Action->Precondition))
	{
		return {EHfsmTaskStatus::Failed};
	}
	Facts = FGoapTestAssertions::Apply(Facts, Action->Effect);
	Executed[ExecutedCount] = ActionId;
	++ExecutedCount;
	return {EHfsmTaskStatus::Succeeded};
}

bool FHfsmGoapAdapter::WaitsForReceipt(const FHfsmEventMask Events) noexcept
{
	if (ActiveGeneration == 0)
	{
		ActiveGeneration = ++LastGeneration;
		return true;
	}
	bHasReceipt = (Events & Receipt) != 0;
	return !bHasReceipt;
}
}

#endif
