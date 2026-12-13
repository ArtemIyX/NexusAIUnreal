#pragma once
#include "AIRuntime/RuntimeBlackboard.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
enum class ERuntimeBlackboardBindingKind : std::uint8_t { BeliefsProjection, UtilityFacts };
enum class ERuntimeBeliefBoardProjection : std::uint8_t { Available, Confidence, TrackState };
struct FRuntimeBlackboardBindingRow
{
	Blackboard::FBlackboardKeyId Field = 0;
	Blackboard::EBlackboardValueType Type = Blackboard::EBlackboardValueType::Bool;
	Blackboard::FBlackboardWriterId Writer = 0;
	ERuntimeBeliefBoardProjection Projection = ERuntimeBeliefBoardProjection::Available;
	std::uint32_t UnavailableBits = 0, UtilityFact = 0;
	Utility::EUtilityFactSource FactSource = Utility::EUtilityFactSource::OwnBody;
	bool operator==(const FRuntimeBlackboardBindingRow&) const = default;
};
struct FRuntimeBlackboardBindingTemplate
{
	ERuntimeBlackboardBindingKind Kind = ERuntimeBlackboardBindingKind::BeliefsProjection;
	FAgentSourceKey Source;
	std::uint64_t AgentId = 0, BoardId = 0, AudienceId = 0, UtilityProfileSchema = 0;
	std::uint64_t BoardSubjectId = 0;
	Blackboard::EBlackboardKind BoardKind = Blackboard::EBlackboardKind::Agent;
	ConditionVM::FConditionBundleKey Bundle;
	std::span<const FRuntimeBlackboardBindingRow> Rows;
};
struct FRuntimeBlackboardBindingsInput
{
	std::span<const FRuntimeBlackboardBindingTemplate> Templates;
	std::span<const ConditionVM::FConditionBundleLease> Bundles;
	std::span<const Utility::FUtilityRuntimeProfileLease> UtilityProfiles;
};
struct FRuntimeBlackboardBindingsLimits
{
	std::uint32_t MaxTemplates = 32, MaxRowsPerTemplate = 64, MaxRows = 2048;
	std::uint64_t MaxRetainedBytes = 512 * 1024;
};
struct FRuntimeBlackboardBindingsCapacity
{
	std::uint64_t ReservedBytes = 0, AllocationCount = 0;
};
enum class ERuntimeBlackboardBindingsStatus : std::uint8_t
{
	Ready, InvalidConfiguration, InvalidBinding, CapacityExceeded, AllocationFailure
};
class FRuntimeBlackboardBindings;
using FRuntimeBlackboardBindingsLease = RuntimeSupport::TShared<const FRuntimeBlackboardBindings>;
// Logical templates are resolved against current identities and the catalog-owned layout at use.
class NEXUSAIRUNTIME_API FRuntimeBlackboardBindings final
{
	struct FConstructionToken { private: friend class FRuntimeBlackboardBindings; FConstructionToken() noexcept = default; };
public:
	explicit FRuntimeBlackboardBindings(FConstructionToken) noexcept {}
	~FRuntimeBlackboardBindings() noexcept;
	[[nodiscard]] static ERuntimeBlackboardBindingsStatus Measure(const FRuntimeBlackboardBindingsInput&, const FRuntimeBlackboardBindingsLimits&, FRuntimeBlackboardBindingsCapacity&) noexcept;
	[[nodiscard]] static ERuntimeBlackboardBindingsStatus Prepare(const FRuntimeBlackboardBindingsInput&, const FRuntimeBlackboardBindingsLimits&, FRuntimeBlackboardBindingsLease&) noexcept;
	[[nodiscard]] std::span<const FRuntimeBlackboardBindingTemplate> GetTemplates() const noexcept { return Templates; }
	[[nodiscard]] std::uint64_t GetRetainedBytes() const noexcept { return RetainedBytes; }
	[[nodiscard]] bool HasBeliefsProjection() const noexcept { return bBeliefsProjection; }
	[[nodiscard]] bool HasUtilityMappings() const noexcept { return bUtilityMappings; }
	[[nodiscard]] bool ContentEquals(const FRuntimeBlackboardBindings&) const noexcept;
private:
	RuntimeSupport::FBuffer<FRuntimeBlackboardBindingTemplate> Templates;
	RuntimeSupport::FBuffer<FRuntimeBlackboardBindingRow> Rows;
	std::uint64_t RetainedBytes = 0;
	bool bBeliefsProjection = false, bUtilityMappings = false;
};
}
