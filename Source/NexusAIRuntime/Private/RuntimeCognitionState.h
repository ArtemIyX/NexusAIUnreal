#pragma once
#include "AIRuntime/RuntimeAttention.h"
#include "AIRuntime/RuntimeBeliefs.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
namespace Nexus::AIRuntime
{
class FStageContext;
class FRuntimeBeliefNavigationCatalogState;
struct FRuntimeCognitionData;
// Instance operation gate supplies the sole execution owner; catalog lifetime is anchored by the parent.
struct FRuntimeCognitionState
{
	FRuntimeCognitionState() noexcept;
	~FRuntimeCognitionState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeAttentionConfig&, const FRuntimeBeliefsConfig&,
												std::uint64_t& OutBytes) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeAttentionConfig&, const FRuntimeBeliefsConfig&, std::uint64_t Instance,
										 std::uint64_t Epoch, std::uint32_t RateNumerator, std::uint32_t RateDenominator,
										 const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& Catalog,
										 FRuntimeCognitionSeeds Seeds = {}) noexcept;
	[[nodiscard]] ERuntimeStatus ExecuteAttention(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus ExecuteBeliefs(FStageContext&) noexcept;
	[[nodiscard]] ERuntimeStatus Shutdown(std::uint64_t Tick) noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	void SetNavigationVisibility(std::uint32_t Prefix) noexcept;
	[[nodiscard]] FRuntimeCognitionSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeCognitionSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	RuntimeSupport::TUnique<FRuntimeCognitionData> Data;
};
} // namespace Nexus::AIRuntime
