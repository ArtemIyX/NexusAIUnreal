#pragma once

#include "UtilityAgentHfsm.h"
#include "UtilityAgentProviderFrame.h"
#include "UtilityAgentTargetFrame.h"
#include "UtilityTargetGenerations.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#if WITH_EDITOR
#include "Utility/UtilityDecisionCapture.h"
#endif

class UNexusUtilityProfile;

namespace Nexus::Utility
{
struct FUtilityAgentEvaluationInputs;

class FUtilityAgentState
{
public:
	FUtilityAgentState() noexcept = default;
#if WITH_EDITOR
	RuntimeSupport::TUnique<FUtilityDecisionCapture> Capture;
#endif

	[[nodiscard]] bool Start(const FUtilityRuntimeProfile& Profile, TConstArrayView<int32> HfsmBindings);
	[[nodiscard]] bool CanUse(const FUtilityRuntimeProfile& Profile) const noexcept;
	[[nodiscard]] FUtilityRuntimeProfileLease SelectInputProfile(const UNexusUtilityProfile* Asset) const;
	[[nodiscard]] FUtilityProfileError SetFacts(
		const FUtilityRuntimeProfile& Profile, std::span<const FUtilityFactSample> Samples, bool bWake) noexcept;
	[[nodiscard]] FUtilityProfileError SetTargets(const FUtilityRuntimeProfile& Profile,
		std::uint64_t Sequence, std::span<const FUtilityTargetSample> Samples) noexcept;
	[[nodiscard]] bool IsTargetLost(FUtilityTick Tick) const noexcept;
	void Complete(FUtilityTick Tick) noexcept;
	[[nodiscard]] FUtilityProfileError BuildInputs(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
		FUtilityAgentEvaluationInputs& Out) const noexcept;
	void PromoteInputs(const FUtilityRuntimeProfile& Profile) noexcept;
	void PurgeCooldowns(FUtilityTick Tick) noexcept;
	FUtilityAgentHfsm Hfsm;
	FUtilityRuntimeProfileLease Active;
	std::uint64_t UnsupportedRevision = 0;
	std::uint64_t SuppressedRemovalWake = 0;
	std::array<FUtilityOptionCooldown, FUtilityProfileLimits::MaxOptions> Cooldowns{};
	FUtilityIndex CooldownCount = 0;
	bool bWantsWake = true;
	bool bCompleted = false;

private:
	[[nodiscard]] static FUtilityProfileError MakeSnapshot(const FUtilityRuntimeProfile& Profile,
		std::span<const FUtilityFactSample> Source, FUtilityFactSnapshot& Out) noexcept;
	[[nodiscard]] FUtilityAgentProviderFrame* SelectMutableFrame(const FUtilityRuntimeProfile& Profile) noexcept;
	[[nodiscard]] const FUtilityAgentProviderFrame& SelectFrame(const FUtilityRuntimeProfile& Profile) const noexcept;
	[[nodiscard]] static bool HigherPriority(const FUtilityTargetSample* First, const FUtilityTargetSample* Second) noexcept;
	[[nodiscard]] static bool LowerKey(const FUtilityRuntimeTarget& First, const FUtilityRuntimeTarget& Second) noexcept;
	[[nodiscard]] FUtilityProfileError BuildTargets(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
		FUtilityAgentEvaluationInputs& Out) const noexcept;

	FUtilityAgentProviderFrame Providers;
	RuntimeSupport::TUnique<FUtilityAgentProviderFrame> PendingProviders;
	std::uint64_t PendingSchema = 0;
	FUtilityAgentTargetFrame LatestTargets;
	FUtilityTargetGenerations Generations;
};
}
