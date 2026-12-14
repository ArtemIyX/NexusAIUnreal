#pragma once
#include "Hfsm/HfsmProgram.h"
#include "Hfsm/HfsmInstance.h"
#include "Hfsm/HfsmRuntime.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Nexus::HFSM::Tests
{
inline void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "HFSM: %s\n", Message);
		std::exit(1);
	}
}
template<class T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value)
	{
		std::memcpy(Bytes.data(), &Value, sizeof(T));
	}
	bool Matches(const T& Value) const
	{
		return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0;
	}
};
struct FHost
{
	std::size_t Enters = 0, Ticks = 0, Exits = 0;
	mutable std::size_t GuardCalls = 0;
	mutable std::array<FHfsmGuardId, 16> Guards{};
	std::array<std::uint64_t, 128> Trace{};
	std::size_t TraceCount = 0;
	void Record(std::uint64_t Kind, const FHfsmTaskArgs& Args) noexcept
	{
		if (TraceCount < Trace.size()) { Trace[TraceCount++] = (Kind << 56) | (std::uint64_t(Args.State) << 32) | Args.Binding; }
	}
	static void Enter(void* Context, const FHfsmTaskArgs& Args) noexcept
	{
		auto& Host = *static_cast<FHost*>(Context);
		++Host.Enters;
		Host.Record(1, Args);
	}
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept
	{
		auto& Host = *static_cast<FHost*>(Context);
		++Host.Ticks;
		Host.Record(2, Args);
		return Args.State == 2 ? FHfsmTaskResult{EHfsmTaskStatus::Succeeded}
			: FHfsmTaskResult{EHfsmTaskStatus::Waiting, 2};
	}
	static void Exit(void* Context, const FHfsmTaskArgs& Args, EHfsmExitReason) noexcept
	{
		auto& Host = *static_cast<FHost*>(Context);
		++Host.Exits;
		Host.Record(3, Args);
	}
	static bool Guard(const void* Context, const FHfsmGuardArgs& Args) noexcept
	{
		auto& Host = *static_cast<const FHost*>(Context);
		if (Host.GuardCalls < Host.Guards.size()) { Host.Guards[Host.GuardCalls] = Args.Guard; }
		++Host.GuardCalls;
		return Args.Guard == 1;
	}
};
struct FFixture
{
	std::array<FHfsmState, 3> States{{{FHfsmLimits::InvalidId, 1},
		{0, FHfsmLimits::InvalidId, 0, 1}, {0, FHfsmLimits::InvalidId, 1, 1}}};
	std::array<FHfsmTaskBinding, 2> Bindings{{{0}, {0}}};
	std::array<FHfsmTask, 1> Tasks{{{FHost::Enter, FHost::Tick, FHost::Exit}}};
	std::array<FHfsmGuard, 2> Guards{{FHost::Guard, FHost::Guard}};
	std::array<FHfsmTransition, 2> Transitions{{{1, 2, EHfsmTrigger::Event, 1, 0},
		{1, 2, EHfsmTrigger::Event, 1, 1}}};
	FHfsmProgramDefinition Definition() const
	{
		return {States, Bindings, Tasks, Guards, Transitions};
	}
};
}
