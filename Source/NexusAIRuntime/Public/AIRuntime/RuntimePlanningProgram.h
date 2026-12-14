#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "ConditionVM/ConditionBundle.h"
#include "Goap/Data/Structs/GoapAction.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <cstddef>
#include <cstdint>
#include <span>
namespace Nexus::AIRuntime
{
enum class EPlanningProgramKind : std::uint8_t { Goap, Htn };
enum class EPlanningBoardRole : std::uint8_t { Agent, Squad };
inline constexpr std::uint32_t PlanningNoValidityField = UINT32_MAX;
struct FRuntimePlanningFactBinding
{
	EPlanningBoardRole Role = EPlanningBoardRole::Agent;
	std::uint32_t FieldId = 0, ValidityFieldId = PlanningNoValidityField;
	std::uint8_t FactBit = 0;
	std::uint64_t LayoutHash = 0;
	bool operator==(const FRuntimePlanningFactBinding&) const = default;
};
struct FRuntimePlanningProgramKey
{
	std::uint64_t Id = 0, Revision = 0;
	bool operator==(const FRuntimePlanningProgramKey&) const = default;
};
struct FRuntimePlanningProgramInput
{
	FRuntimePlanningProgramKey Key;
	EPlanningProgramKind Kind = EPlanningProgramKind::Goap;
	std::uint64_t AllowedFacts = 0;
	std::span<const GOAP::FGoapAction> GoapActions;
	HTN::FHtnDomainDefinition Htn;
	std::span<const FRuntimePlanningFactBinding> FactBindings;
	// The nested schema uses FConditionBundleLimits{} so authoring and replay share one bounded recipe.
	ConditionVM::FConditionBundleLease Conditions;
};
struct FRuntimePlanningProgramLimits
{
	std::uint32_t MaxGoapActions = 64, MaxHtnPrimitives = 64, MaxHtnCompounds = 64, MaxHtnMethods = 128, MaxHtnSubtasks = 256, MaxFactBindings = 64;
	std::size_t MaxCanonicalBytes = 256 * 1024, MaxPreparedBytes = 256 * 1024, MaxColdPeakBytes = 1024 * 1024;
	bool operator==(const FRuntimePlanningProgramLimits&) const = default;
};
struct FRuntimePlanningProgramCapacity { std::size_t ReservedBytes = 0, CanonicalBytes = 0, ColdScratchBytes = 0, ColdPeakBytes = 0, AllocationCount = 0; };
struct FRuntimePlanningProgramStats
{
	std::uint32_t GoapActions = 0, HtnPrimitives = 0, HtnCompounds = 0, HtnMethods = 0, HtnSubtasks = 0, FactBindings = 0;
	std::uint64_t AllowedFacts = 0, ReferencedFacts = 0;
	bool bUsesBoards = false;
};
enum class EPlanningProgramStatus : std::uint8_t { Ready, InvalidConfiguration, InvalidInput, CapacityExceeded, AllocationFailure, DomainFailure, UnsupportedVersion, CorruptData };
struct FRuntimePlanningProgramDiagnostic
{
	EPlanningProgramStatus Status = EPlanningProgramStatus::Ready;
	std::uint32_t Index = UINT32_MAX;
};
struct FRuntimePlanningProgramData;
class FRuntimePlanningProgram;
using FRuntimePlanningProgramLease = RuntimeSupport::TShared<const FRuntimePlanningProgram>;
class NEXUSAIRUNTIME_API FRuntimePlanningProgram final
{
	struct FConstructionToken { private: friend class FRuntimePlanningProgram; FConstructionToken() noexcept = default; };
public:
	explicit FRuntimePlanningProgram(FConstructionToken) noexcept;
	~FRuntimePlanningProgram() noexcept;
	[[nodiscard]] static FRuntimePlanningProgramDiagnostic Measure(const FRuntimePlanningProgramInput&, const FRuntimePlanningProgramLimits&, FRuntimePlanningProgramCapacity&) noexcept;
	[[nodiscard]] static FRuntimePlanningProgramDiagnostic MeasureCanonical(std::span<const std::byte>, const FRuntimePlanningProgramLimits&, FRuntimePlanningProgramCapacity&) noexcept;
	[[nodiscard]] static FRuntimePlanningProgramDiagnostic Prepare(const FRuntimePlanningProgramInput&, const FRuntimePlanningProgramLimits&, FRuntimePlanningProgramLease&) noexcept;
	[[nodiscard]] static FRuntimePlanningProgramDiagnostic Decode(std::span<const std::byte>, const FRuntimePlanningProgramLimits&, FRuntimePlanningProgramLease&) noexcept;
	[[nodiscard]] FRuntimePlanningProgramKey GetKey() const noexcept;
	[[nodiscard]] EPlanningProgramKind GetKind() const noexcept;
	[[nodiscard]] FRuntimePlanningProgramStats GetStats() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetCanonicalBytes() const noexcept;
	[[nodiscard]] std::size_t GetRetainedBytes() const noexcept;
private:
	friend struct FRuntimePlanningData;
	friend class FRuntimePlanningState;
	RuntimeSupport::TUnique<FRuntimePlanningProgramData> Data;
};
}
