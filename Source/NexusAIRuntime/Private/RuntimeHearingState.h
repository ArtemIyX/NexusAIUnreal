#pragma once
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeStage.h"

namespace Nexus::AIRuntime
{
struct FRuntimeHearingData;
// Serialized execution owner only. Prepare/destruction require quiescence. No frame/category borrow escapes Execute.
struct FRuntimeHearingState
{
	FRuntimeHearingState() noexcept;
	~FRuntimeHearingState() noexcept;
	// Includes this object, child state, all capacities and prepared Hearing storage; excludes allocator metadata.
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeHearingConfig&, std::uint64_t& OutBytes) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeHearingConfig&, std::uint64_t Instance, std::uint64_t Epoch,
										 std::uint32_t RateNumerator, std::uint32_t RateDenominator) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext&) noexcept;
	void Shutdown() noexcept;
	void CloseSource(FAgentSourceKey, std::uint64_t Tick) noexcept;
	[[nodiscard]] FRuntimeHearingSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeHearingSeeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	RuntimeSupport::TUnique<FRuntimeHearingData> Data;
};
} // namespace Nexus::AIRuntime
