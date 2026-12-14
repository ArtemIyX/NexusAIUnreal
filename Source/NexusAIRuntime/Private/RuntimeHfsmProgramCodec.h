#pragma once
#include "AIRuntime/RuntimeHfsmProgram.h"
#include "Hfsm/HfsmRuntime.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>

namespace Nexus::AIRuntime
{
namespace RuntimeActionsTrusted
{
void Enter(void*, const HFSM::FHfsmTaskArgs&) noexcept;
HFSM::FHfsmTaskResult Tick(void*, const HFSM::FHfsmTaskArgs&) noexcept;
void Exit(void*, const HFSM::FHfsmTaskArgs&, HFSM::EHfsmExitReason) noexcept;
bool Guard(const void*, const HFSM::FHfsmGuardArgs&) noexcept;
}
struct FRuntimeOwnedHfsmTask
{
	ERuntimeHfsmTask Kind = ERuntimeHfsmTask::ImmediateSuccess;
	std::uint64_t Action = 0, Events = 0;
	std::uint8_t ParameterCount = 0;
	std::array<std::byte, ActionParameterBytes> Parameters{};
};
struct FRuntimeOwnedHfsmGuard
{
	std::uint64_t Program = 0;
	std::uint32_t Instructions = 0;
	bool bUsesBoards = false;
};
enum class ERuntimeDeferredAction : std::uint8_t { Begin, End };
struct FRuntimeDeferredAction
{
	ERuntimeDeferredAction Kind = ERuntimeDeferredAction::Begin;
	std::uint32_t Binding = 0, Invocation = UINT32_MAX;
};
struct FRuntimeCallbackBinding
{
	std::uint32_t Invocation = UINT32_MAX;
	bool bActive = false, bResultReady = false, bConsumed = false;
	bool bSucceeded = false;
};
struct FRuntimeCachedGuard
{
	bool Value = false;
	ConditionVM::FConditionEvalDiagnostic Diagnostic;
};
struct FRuntimeHfsmCallbackContext
{
	std::span<const FRuntimeOwnedHfsmTask> Tasks;
	std::span<const HFSM::FHfsmTaskId> Bindings;
	std::span<FRuntimeCallbackBinding> BindingState;
	std::span<const FRuntimeCachedGuard> Guards;
	std::span<FRuntimeDeferredAction> Operations;
	std::uint32_t OperationCount = 0;
	mutable std::uint32_t GuardsUsed = 0;
};
struct FRuntimeHfsmProgramData
{
	FRuntimeHfsmProgramData() noexcept {}
	HFSM::FHfsmProgram Kernel;
	FRuntimeHfsmProgramKey Key;
	ConditionVM::FConditionBundleKey ConditionKey;
	FRuntimeHfsmProgramStats Stats;
	RuntimeSupport::FBuffer<FRuntimeOwnedHfsmTask> Tasks;
	RuntimeSupport::FBuffer<HFSM::FHfsmTaskId> Bindings;
	RuntimeSupport::FBuffer<FRuntimeOwnedHfsmGuard> Guards;
	RuntimeSupport::FBuffer<std::byte> Canonical;
	std::size_t ConditionsOffset = 0, ConditionsBytes = 0, RetainedBytes = 0;
	[[nodiscard]] std::span<const std::byte> ConditionBytes() const noexcept
	{
		return std::span{Canonical}.subspan(ConditionsOffset, ConditionsBytes);
	}
};
namespace RuntimeHfsmCanonical
{
inline constexpr std::size_t HeaderBytes = 64, StateBytes = 20, BindingBytes = 4, TaskBytes = 52, TransitionBytes = 28, GuardBytes = 8;
struct FDecoded
{
	std::array<HFSM::FHfsmState, 64> States;
	std::array<HFSM::FHfsmTaskBinding, 64> Bindings;
	std::array<FRuntimeHfsmTaskInput, 64> Tasks;
	std::array<HFSM::FHfsmTransition, 128> Transitions;
	std::array<FRuntimeHfsmGuardInput, 32> Guards;
	FRuntimeHfsmProgramInput Input;
	std::span<const std::byte> Conditions;
};
[[nodiscard]] FRuntimeHfsmProgramDiagnostic Parse(std::span<const std::byte>, const FRuntimeHfsmProgramLimits&, FDecoded&) noexcept;
void Encode(const FRuntimeHfsmProgramInput&, std::span<std::byte>) noexcept;
[[nodiscard]] bool Overlap(const void*, std::size_t, const void*, std::size_t) noexcept;
}
}
