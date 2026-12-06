#pragma once

#include "Hfsm/Data/Structs/HfsmDiagnostic.h"
#include "Hfsm/Data/Structs/HfsmProgramDefinition.h"

#include <vector>

namespace Nexus::HFSM
{
class FHfsmRuntime;
struct FHfsmStateLookup;

class FHfsmProgram
{
public:
	NEXUSHFSM_API FHfsmProgram();
	NEXUSHFSM_API ~FHfsmProgram();
	FHfsmProgram(const FHfsmProgram&) = delete;
	FHfsmProgram& operator=(const FHfsmProgram&) = delete;

	// Preparation copies all input tables on success and may allocate. A prepared
	// program is immutable and must outlive the instances running it.
	[[nodiscard]] NEXUSHFSM_API FHfsmDiagnostic Prepare(const FHfsmProgramDefinition& Definition);
	[[nodiscard]] std::size_t GetRequiredBindingCount() const noexcept { return Bindings.size(); }

private:
	friend class FHfsmRuntime;

	[[nodiscard]] static FHfsmDiagnostic ValidateTables(const FHfsmProgramDefinition& Definition);
	[[nodiscard]] static FHfsmDiagnostic ValidateCallbacks(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateTransitions(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateStates(const FHfsmProgramDefinition& Definition);
	[[nodiscard]] static FHfsmDiagnostic ValidateBindings(const FHfsmProgramDefinition& Definition);
	[[nodiscard]] static FHfsmDiagnostic BuildHierarchy(
		std::span<const FHfsmState> States, std::vector<FHfsmStateLookup>& Lookup, FHfsmStateId& Root);
	[[nodiscard]] static std::vector<FHfsmTransitionId> BuildTransitions(
		std::span<const FHfsmTransition> Definition, std::vector<FHfsmStateLookup>& Lookup);
	static void BuildPathTransitionFlags(std::span<const FHfsmState> States, std::vector<FHfsmStateLookup>& Lookup);
	[[nodiscard]] bool IsPrepared() const noexcept { return !States.empty(); }

	std::vector<FHfsmState> States;
	std::vector<FHfsmTaskBinding> Bindings;
	std::vector<FHfsmTask> Tasks;
	std::vector<FHfsmGuard> Guards;
	std::vector<FHfsmTransition> Transitions;
	std::vector<FHfsmStateLookup> Lookup;
	std::vector<FHfsmTransitionId> RankedTransitions;
	FHfsmStateId Root = FHfsmLimits::InvalidId;
};
}
