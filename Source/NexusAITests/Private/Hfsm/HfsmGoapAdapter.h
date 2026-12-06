#pragma once

#include "../Goap/GoapTestAssertions.h"
#include "Hfsm/HfsmRuntime.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
class FHfsmGoapAdapter
{
public:
	using FGeneration = std::uint32_t;
	static constexpr FHfsmStateId Root = 0;
	static constexpr FHfsmStateId Sell = 1;
	static constexpr FHfsmStateId Buy = 2;
	static constexpr FHfsmStateId Consume = 3;
	static constexpr FHfsmStateId Finished = 4;
	static constexpr FHfsmStateId Interrupted = 5;
	static constexpr FHfsmEventMask Receipt = 1;
	static constexpr FHfsmEventMask Cancel = 2;
	static constexpr Nexus::GOAP::FGoapFactMask HasLoot = 1;
	static constexpr Nexus::GOAP::FGoapFactMask HasMoney = 2;
	static constexpr Nexus::GOAP::FGoapFactMask HasFood = 4;
	static constexpr Nexus::GOAP::FGoapFactMask Fed = 8;
	static constexpr Nexus::GOAP::FGoapActionId SellLoot = 40;
	static constexpr Nexus::GOAP::FGoapActionId BuyFood = 12;
	static constexpr Nexus::GOAP::FGoapActionId Eat = 25;
	static constexpr std::array<Nexus::GOAP::FGoapAction, 3> Actions{{
		{BuyFood, {HasMoney, 0}, {HasFood, HasMoney}, 3},
		{Eat, {HasFood, 0}, {Fed, HasFood}, 1},
		{SellLoot, {HasLoot, 0}, {HasMoney, HasLoot}, 2},
	}};
	using FPlan = std::array<Nexus::GOAP::FGoapActionId, Actions.size()>;

	explicit FHfsmGoapAdapter(const FPlan& Plan);
	[[nodiscard]] static FHfsmProgramDefinition MakeProgram() noexcept;
	[[nodiscard]] FHfsmEventMask OnReply(FGeneration Generation) const noexcept;
	void ResetFacts() noexcept;

	const FPlan& Plan;
	FPlan Executed{};
	std::size_t ExecutedCount = 0;
	std::size_t BuyExitCount = 0;
	std::size_t ReleaseCount = 0;
	std::size_t CancelCount = 0;
	Nexus::GOAP::FGoapFactMask Facts = HasLoot;
	FGeneration ActiveGeneration = 0;
	std::size_t FallbackTicks = 0;

private:
	static void Enter(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static void Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason Reason) noexcept;

	[[nodiscard]] FHfsmTaskResult Advance(const FHfsmTaskArgs& Args) noexcept;
	[[nodiscard]] FHfsmTaskResult Execute(Nexus::GOAP::FGoapActionId ActionId) noexcept;
	[[nodiscard]] bool WaitsForReceipt(FHfsmEventMask Events) noexcept;

	bool bHasReceipt = false;
	FGeneration LastGeneration = 0;
};
}

#endif
