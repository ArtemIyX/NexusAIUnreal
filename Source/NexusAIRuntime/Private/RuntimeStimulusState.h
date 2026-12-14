#pragma once
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeStage.h"

namespace Nexus::AIRuntime
{
struct FRuntimeStimulusData;
struct FRuntimeStimulusState
{
	FRuntimeStimulusState() noexcept;
	~FRuntimeStimulusState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeStimulusConfig& Config, std::uint64_t& OutBytes) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeStimulusConfig& Config, std::uint64_t Instance, std::uint64_t Epoch,
		std::uint32_t RateNumerator, std::uint32_t RateDenominator) noexcept;
	[[nodiscard]] ERuntimeStatus Execute(FStageContext& Context) noexcept;
	void Shutdown() noexcept;
	void CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept;
	[[nodiscard]] FRuntimeStimulusSeeds GetSeeds() const noexcept;
	[[nodiscard]] ERuntimeStatus SetSeeds(FRuntimeStimulusSeeds Seeds) noexcept;
	[[nodiscard]] bool IsPristine() const noexcept;
	RuntimeSupport::TUnique<FRuntimeStimulusData> Data;
};
}
