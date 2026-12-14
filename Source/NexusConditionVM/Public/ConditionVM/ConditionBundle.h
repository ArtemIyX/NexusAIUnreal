#pragma once
#include "ConditionVM/ConditionProgram.h"
#include "Blackboard/BlackboardLayout.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>

namespace Nexus::ConditionVM
{
inline constexpr std::size_t ConditionBundleMaxPrograms = 32, ConditionBundleMaxFieldsPerLayout = 64;
inline constexpr std::uint16_t ConditionBundleFormatVersion = 1;
struct FConditionBundleKey
{
	std::uint64_t Id = 0, Revision = 0;
	bool operator==(const FConditionBundleKey&) const = default;
};
struct FConditionBundleProgramInput { std::uint64_t Id = 0; FConditionProgramDefinition Definition; };
struct FConditionBundleInput
{
	FConditionBundleKey Key;
	std::span<const Blackboard::FBlackboardKeyDefinition> AgentFields, SquadFields;
	std::span<const FConditionBundleProgramInput> Programs;
};
struct FConditionBundleLimits
{
	std::size_t MaxFieldsPerLayout = 64, MaxAgentBytes = 512, MaxSquadBytes = 1024;
	std::size_t MaxPrograms = 32, MaxNameBytes = 16 * 1024;
	std::size_t MaxCanonicalBytes = 128 * 1024, MaxPreparedBytes = 512 * 1024;
	bool operator==(const FConditionBundleLimits&) const = default;
};
// Candidate heap only; caller input and previous output leases remain independently owned.
struct FConditionBundleCapacity { std::size_t CanonicalBytes = 0, ReservedBytes = 0, ColdPeakBytes = 0, AllocationCount = 0; };
struct FConditionBundleProgramInfo
{
	std::uint64_t Id = 0;
	EConditionResultKind ResultKind = EConditionResultKind::Bool;
	FConditionInstructionIndex InstructionCount = 0;
	FConditionStackDepth MaxStackDepth = 0;
	std::size_t BytecodeBytes = 0;
	FConditionLayoutBindings Layouts;
};
enum class EConditionBundleStatus : std::uint8_t
{
	Ready, InvalidConfiguration, InvalidInput, CapacityExceeded, AllocationFailure,
	LayoutFailure, ProgramFailure, UnsupportedVersion, CorruptData
};
struct FConditionBundleDiagnostic
{
	EConditionBundleStatus Status = EConditionBundleStatus::Ready;
	Blackboard::EBlackboardKind LayoutKind = Blackboard::EBlackboardKind::Agent;
	std::uint64_t ProgramId = 0;
	Blackboard::FBlackboardLayoutDiagnostic Layout;
	FConditionPrepareDiagnostic Program;
};
struct FConditionBundleStats
{
	std::size_t AgentFields = 0, SquadFields = 0, ProgramCount = 0, InstructionCount = 0, NameBytes = 0;
	std::size_t CanonicalBytes = 0, RetainedBytes = 0, AllocationCount = 0;
};
class FConditionBundle;
using FConditionBundleLease = RuntimeSupport::TShared<const FConditionBundle>;
class FConditionBundle final
{
	struct FConstructionToken { private: friend class FConditionBundle; FConstructionToken() noexcept = default; };
public:
	explicit FConditionBundle(FConstructionToken) noexcept {}
	NEXUSCONDITIONVM_API ~FConditionBundle();
	FConditionBundle(const FConditionBundle&) = delete;
	FConditionBundle& operator=(const FConditionBundle&) = delete;
	[[nodiscard]] static NEXUSCONDITIONVM_API FConditionBundleDiagnostic Measure(const FConditionBundleInput&, const FConditionBundleLimits&, FConditionBundleCapacity&) noexcept;
	// Envelope and header measurement only; Prepare/Decode perform complete layout and VM verification.
	[[nodiscard]] static NEXUSCONDITIONVM_API FConditionBundleDiagnostic MeasureCanonical(std::span<const std::byte>, const FConditionBundleLimits&, FConditionBundleCapacity&) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_API FConditionBundleDiagnostic Prepare(const FConditionBundleInput&, const FConditionBundleLimits&, FConditionBundleLease&) noexcept;
	[[nodiscard]] static NEXUSCONDITIONVM_API FConditionBundleDiagnostic Decode(std::span<const std::byte>, const FConditionBundleLimits&, FConditionBundleLease&) noexcept;
	[[nodiscard]] FConditionBundleKey GetKey() const noexcept { return Key; }
	[[nodiscard]] const Blackboard::FBlackboardLayout& GetAgentLayout() const noexcept { return AgentLayout; }
	[[nodiscard]] const Blackboard::FBlackboardLayout& GetSquadLayout() const noexcept { return SquadLayout; }
	[[nodiscard]] FConditionLayoutBindings GetLayouts() const noexcept { return {&AgentLayout, &SquadLayout}; }
	[[nodiscard]] std::span<const FConditionBundleProgramInfo> GetPrograms() const noexcept { return std::span{Programs}.first(Stats.ProgramCount); }
	[[nodiscard]] NEXUSCONDITIONVM_API const FConditionProgram* FindProgram(std::uint64_t Id) const noexcept;
	[[nodiscard]] NEXUSCONDITIONVM_API std::span<const std::byte> GetProgramBytecode(std::uint64_t Id) const noexcept;
	[[nodiscard]] std::span<const std::byte> GetCanonicalBytes() const noexcept { return Canonical; }
	[[nodiscard]] std::size_t GetRetainedBytes() const noexcept { return Stats.RetainedBytes; }
	[[nodiscard]] FConditionBundleStats GetStats() const noexcept { return Stats; }
private:
	struct FProgramSlot
	{
		FProgramSlot() noexcept {}
		FConditionProgram Program;
		std::size_t ByteOffset = 0, ByteCount = 0;
	};
	Blackboard::FBlackboardLayout AgentLayout, SquadLayout;
	std::array<FProgramSlot, ConditionBundleMaxPrograms> Slots;
	std::array<FConditionBundleProgramInfo, ConditionBundleMaxPrograms> Programs;
	RuntimeSupport::FBuffer<std::byte> Canonical;
	FConditionBundleKey Key;
	FConditionBundleStats Stats;
};
}
