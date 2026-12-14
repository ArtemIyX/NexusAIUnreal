#pragma once

#include "Hfsm/Data/Structs/HfsmDiagnostic.h"
#include "Hfsm/Data/Structs/HfsmProgramDefinition.h"

#include "Hfsm/Data/Structs/HfsmPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::HFSM
{
class FHfsmRuntime;
struct FHfsmStateLookup;

class FHfsmProgram
{
public:
	NEXUSHFSM_API FHfsmProgram() noexcept;
	NEXUSHFSM_API ~FHfsmProgram();
	FHfsmProgram(const FHfsmProgram&) = delete;
	FHfsmProgram& operator=(const FHfsmProgram&) = delete;

	// Preparation copies all input tables on success and may allocate. A prepared
	// program is immutable and must outlive the instances running it.
	// Measurement validates the envelope; Prepare also verifies ownership and hierarchy.
	[[nodiscard]] static NEXUSHFSM_API FHfsmDiagnostic MeasurePreparation(const FHfsmProgramDefinition& Definition,
		const FHfsmPreparationLimits& Limits, FHfsmPreparationCapacity& Out) noexcept;
	[[nodiscard]] NEXUSHFSM_API FHfsmDiagnostic Prepare(const FHfsmProgramDefinition& Definition,
		const FHfsmPreparationLimits& Limits = {}) noexcept;
	[[nodiscard]] NEXUSHFSM_API std::size_t GetStorageBytes() const noexcept;
	[[nodiscard]] std::size_t GetRequiredBindingCount() const noexcept { return Bindings.size(); }

private:
	friend class FHfsmRuntime;

	[[nodiscard]] static FHfsmDiagnostic ValidateTables(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateCallbacks(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateTransitions(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateStates(const FHfsmProgramDefinition& Definition) noexcept;
	[[nodiscard]] static FHfsmDiagnostic ValidateBindings(const FHfsmProgramDefinition& Definition, std::span<std::uint8_t> Claimed) noexcept;
	[[nodiscard]] static FHfsmDiagnostic BuildHierarchy(
		std::span<const FHfsmState> States, std::span<FHfsmStateLookup> Lookup,
		std::span<FHfsmStateId> SeenFrom, FHfsmStateId& Root) noexcept;
	static void BuildTransitions(std::span<const FHfsmTransition> Definition, std::span<FHfsmStateLookup> Lookup,
		std::span<FHfsmTransitionId> Ranked) noexcept;
	static void BuildPathTransitionFlags(std::span<const FHfsmState> States, std::span<FHfsmStateLookup> Lookup) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return !States.empty(); }

	RuntimeSupport::FBuffer<FHfsmState> States;
	RuntimeSupport::FBuffer<FHfsmTaskBinding> Bindings;
	RuntimeSupport::FBuffer<FHfsmTask> Tasks;
	RuntimeSupport::FBuffer<FHfsmGuard> Guards;
	RuntimeSupport::FBuffer<FHfsmTransition> Transitions;
	RuntimeSupport::FBuffer<FHfsmStateLookup> Lookup;
	RuntimeSupport::FBuffer<FHfsmTransitionId> RankedTransitions;
	FHfsmStateId Root = FHfsmLimits::InvalidId;
};
}
