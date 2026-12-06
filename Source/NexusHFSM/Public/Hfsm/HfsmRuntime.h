#pragma once

#include "Hfsm/HfsmInstance.h"
#include "Hfsm/HfsmProgram.h"
#include "Hfsm/Data/Structs/HfsmResult.h"

namespace Nexus::HFSM
{
struct FHfsmCandidate;

class FHfsmRuntime
{
public:
	// Start and Stop use empty event snapshots. Step consumes only the events
	// supplied for that call. The runtime does not allocate in these operations.
	[[nodiscard]] static NEXUSHFSM_API FHfsmResult Start(
		const FHfsmProgram& Program, FHfsmInstance& Instance, void* Host) noexcept;
	[[nodiscard]] static NEXUSHFSM_API FHfsmResult Step(FHfsmInstance& Instance, FHfsmEventMask Events) noexcept;
	[[nodiscard]] static NEXUSHFSM_API FHfsmResult Stop(
		FHfsmInstance& Instance, EHfsmExitReason Reason = EHfsmExitReason::Stopped) noexcept;

private:
	[[nodiscard]] static FHfsmStateId GetActiveLeaf(const FHfsmInstance& Instance) noexcept;
	[[nodiscard]] static FHfsmCandidate SelectTransition(const FHfsmInstance& Instance, FHfsmEventMask Events) noexcept;
	static void FindCandidate(const FHfsmInstance& Instance, FHfsmEventMask Events, FHfsmCandidate& Candidate) noexcept;
	[[nodiscard]] static FHfsmStateId FindCompletion(
		const FHfsmInstance& Instance, std::size_t SourceDepth, EHfsmTaskStatus Outcome) noexcept;
	[[nodiscard]] static bool PassesGuard(
		const FHfsmInstance& Instance, FHfsmCandidate& Candidate, FHfsmEventMask Events) noexcept;

	static void ChangePath(FHfsmInstance& Instance, FHfsmStateId Target, FHfsmEventMask Events) noexcept;
	static void ExitSuffix(
		FHfsmInstance& Instance, std::size_t RetainedDepth, FHfsmEventMask Events, EHfsmExitReason Reason) noexcept;
	static void EnterState(FHfsmInstance& Instance, FHfsmStateId StateId, FHfsmEventMask Events) noexcept;
	[[nodiscard]] static EHfsmStatus TickPath(FHfsmInstance& Instance, FHfsmEventMask Events) noexcept;
	[[nodiscard]] static FHfsmEventMask CollectParkedEvents(const FHfsmInstance& Instance) noexcept;
	[[nodiscard]] static bool TickState(FHfsmInstance& Instance, std::size_t Depth, FHfsmEventMask Events) noexcept;
	static void TickTask(FHfsmInstance& Instance, const FHfsmTaskArgs& Args) noexcept;
};
}
