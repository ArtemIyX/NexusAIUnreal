#pragma once

#include "Utility/UtilityAgentObservation.h"
#include "Utility/Profile/UtilityProfileLimits.h"
#include "Hfsm/HfsmRuntime.h"

namespace Nexus::Utility
{
class FUtilityAgentHfsm
{
public:
	[[nodiscard]] bool Start(std::span<const std::uint32_t> StableBindings);
	void Stop() noexcept;
	[[nodiscard]] bool Supports(std::uint32_t Binding) const noexcept;
	[[nodiscard]] bool Apply(const FUtilityAgentChoice& Candidate, bool bForceReselect) noexcept;

	FUtilityAgentObservation Observation;

private:
	[[nodiscard]] HFSM::FHfsmStateId Resolve(std::uint32_t Binding) const noexcept;
	[[nodiscard]] static bool MatchesPending(const void* Host, const HFSM::FHfsmGuardArgs& Args) noexcept;
	static void Enter(void* Host, const HFSM::FHfsmTaskArgs&) noexcept;
	static void Exit(void* Host, const HFSM::FHfsmTaskArgs&, HFSM::EHfsmExitReason Reason) noexcept;
	[[nodiscard]] static HFSM::FHfsmTaskResult Tick(void*, const HFSM::FHfsmTaskArgs&) noexcept;

	static constexpr HFSM::FHfsmEventMask Reselect = 1;
	static constexpr HFSM::FHfsmStateId Root = 0;
	static constexpr HFSM::FHfsmStateId Bootstrap = 1;
	static constexpr HFSM::FHfsmStateId FirstLeaf = 2;
	static constexpr FUtilityIndex MaxLeaves = FUtilityProfileLimits::MaxOptions;
	static constexpr FUtilityIndex MaxBindings = MaxLeaves + 1;
	static constexpr FUtilityIndex MaxStates = MaxBindings + 1;
	std::array<std::uint32_t, MaxLeaves> StableIds{};
	FUtilityIndex LeafCount = 0;
	HFSM::FHfsmProgram Program;
	HFSM::FHfsmInstance Instance{MaxBindings};
	FUtilityAgentChoice Pending;
	HFSM::FHfsmStateId PendingLeaf = HFSM::FHfsmLimits::InvalidId;
};
}
