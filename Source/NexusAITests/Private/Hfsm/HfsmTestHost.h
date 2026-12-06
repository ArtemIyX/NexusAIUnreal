#pragma once

#include "HfsmTraceEntry.h"

#include <array>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
class FHfsmTestHost
{
public:
	FHfsmTestHost();

	static constexpr char Entered = 'E';
	static constexpr char Ticked = 'T';
	static constexpr char Exited = 'X';
	static constexpr FHfsmStateId Root = 0;
	static constexpr FHfsmStateId Branch = 1;
	static constexpr FHfsmStateId Leaf = 2;
	static constexpr FHfsmStateId Other = 3;
	static constexpr FHfsmBindingId RootBinding = 0;
	static constexpr FHfsmBindingId BranchBinding = 1;
	static constexpr FHfsmBindingId LeafBinding = 2;
	static constexpr FHfsmBindingId SecondLeafBinding = 3;
	static constexpr FHfsmBindingId OtherBinding = 4;
	static constexpr std::size_t BindingCount = 5;
	static constexpr std::size_t StateCount = 4;
	static constexpr FHfsmEventMask Wake = 1;
	static constexpr FHfsmEventMask Interrupt = 2;
	static constexpr FHfsmEventMask Alternate = 4;
	static constexpr std::array<FHfsmState, StateCount> States{{
		{FHfsmLimits::InvalidId, Branch, RootBinding, 1},
		{Root, Leaf, BranchBinding, 1},
		{Branch, FHfsmLimits::InvalidId, LeafBinding, 2},
		{Root, FHfsmLimits::InvalidId, OtherBinding, 1},
	}};
	static constexpr std::array<FHfsmTaskBinding, BindingCount> Bindings{{{0}, {0}, {0}, {0}, {0}}};

	[[nodiscard]] static FHfsmProgramDefinition MakeProgram(
		std::span<const FHfsmTransition> Transitions = {}, std::span<const FHfsmGuard> Guards = {}) noexcept;
	[[nodiscard]] bool IsClean() const noexcept;

	std::array<FHfsmTaskResult, BindingCount> TickResults{};
	std::vector<FHfsmTraceEntry> Trace;
	bool bAllowsCompletion = false;

private:
	static void Enter(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept;
	static void Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason Reason) noexcept;

	static constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
	static constexpr std::size_t TraceCapacity = 2048;

	std::array<bool, BindingCount> Active{};
	bool bHasLifecycleError = false;
};
}

#endif
