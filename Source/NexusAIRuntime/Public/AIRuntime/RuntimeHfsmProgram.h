#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "ConditionVM/ConditionBundle.h"
#include "Hfsm/HfsmProgram.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::AIRuntime
{
inline constexpr std::size_t ActionParameterBytes = 32;
inline constexpr std::uint64_t ActionCompletionEvent = std::uint64_t{1} << 63;
inline constexpr std::uint64_t ActionUserEvents = ActionCompletionEvent - 1;
struct FRuntimeHfsmProgramKey
{
	std::uint64_t Id = 0, Revision = 0;
	bool operator==(const FRuntimeHfsmProgramKey&) const = default;
};
enum class ERuntimeHfsmTask : std::uint8_t { ImmediateSuccess, ImmediateFailure, WaitEvent, ExternalAction };
struct FRuntimeHfsmTaskInput
{
	ERuntimeHfsmTask Kind = ERuntimeHfsmTask::ImmediateSuccess;
	std::uint64_t Action = 0, Events = 0;
	std::span<const std::byte> Parameters;
};
struct FRuntimeHfsmGuardInput { std::uint64_t Program = 0; };
struct FRuntimeHfsmProgramInput
{
	FRuntimeHfsmProgramKey Key;
	std::span<const HFSM::FHfsmState> States;
	std::span<const HFSM::FHfsmTaskBinding> Bindings;
	std::span<const HFSM::FHfsmTransition> Transitions;
	std::span<const FRuntimeHfsmTaskInput> Tasks;
	std::span<const FRuntimeHfsmGuardInput> Guards;
	ConditionVM::FConditionBundleLease Conditions;
};
struct FRuntimeHfsmProgramLimits
{
	std::uint32_t MaxStates = 64, MaxBindings = 64, MaxTasks = 64, MaxTransitions = 128, MaxGuards = 32;
	std::size_t MaxCanonicalBytes = 256 * 1024, MaxPreparedBytes = 256 * 1024, MaxColdPeakBytes = 1024 * 1024;
	bool operator==(const FRuntimeHfsmProgramLimits&) const = default;
};
struct FRuntimeHfsmProgramCapacity
{
	std::size_t ReservedBytes = 0, CanonicalBytes = 0, ColdScratchBytes = 0, ColdPeakBytes = 0, AllocationCount = 0;
};
struct FRuntimeHfsmProgramStats
{
	std::uint32_t States = 0, Bindings = 0, Tasks = 0, Transitions = 0, Guards = 0, ExternalBindings = 0;
	std::uint64_t GuardInstructions = 0;
	bool bUsesBoards = false;
};
enum class ERuntimeHfsmProgramStatus : std::uint8_t
{
	Ready, InvalidConfiguration, InvalidInput, CapacityExceeded, AllocationFailure, HfsmFailure, ConditionFailure, UnsupportedVersion, CorruptData
};
struct FRuntimeHfsmProgramDiagnostic
{
	ERuntimeHfsmProgramStatus Status = ERuntimeHfsmProgramStatus::Ready;
	HFSM::FHfsmDiagnostic Hfsm;
	ConditionVM::FConditionBundleDiagnostic Condition;
};
struct FRuntimeHfsmProgramData;
class FRuntimeHfsmProgram;
using FRuntimeHfsmProgramLease = RuntimeSupport::TShared<const FRuntimeHfsmProgram>;
class NEXUSAIRUNTIME_API FRuntimeHfsmProgram final
{
	struct FConstructionToken { private: friend class FRuntimeHfsmProgram; FConstructionToken() noexcept = default; };
public:
	explicit FRuntimeHfsmProgram(FConstructionToken) noexcept;
	~FRuntimeHfsmProgram() noexcept;
	[[nodiscard]] static FRuntimeHfsmProgramDiagnostic Measure(const FRuntimeHfsmProgramInput&, const FRuntimeHfsmProgramLimits&, FRuntimeHfsmProgramCapacity&) noexcept;
	[[nodiscard]] static FRuntimeHfsmProgramDiagnostic MeasureCanonical(std::span<const std::byte>, const FRuntimeHfsmProgramLimits&, FRuntimeHfsmProgramCapacity&) noexcept;
	[[nodiscard]] static FRuntimeHfsmProgramDiagnostic Prepare(const FRuntimeHfsmProgramInput&, const FRuntimeHfsmProgramLimits&, FRuntimeHfsmProgramLease&) noexcept;
	[[nodiscard]] static FRuntimeHfsmProgramDiagnostic Decode(std::span<const std::byte>, const FRuntimeHfsmProgramLimits&, FRuntimeHfsmProgramLease&) noexcept;
	[[nodiscard]] FRuntimeHfsmProgramKey GetKey() const noexcept;
	[[nodiscard]] FRuntimeHfsmProgramStats GetStats() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetCanonicalBytes() const noexcept;
	[[nodiscard]] std::size_t GetRetainedBytes() const noexcept;
private:
	friend struct FRuntimeActionsData;
	friend class FRuntimeActionsState;
	RuntimeSupport::TUnique<FRuntimeHfsmProgramData> Data;
};
}
