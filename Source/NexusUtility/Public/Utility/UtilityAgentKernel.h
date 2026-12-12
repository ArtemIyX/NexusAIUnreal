#pragma once

#include "Utility/UtilityAgentObservation.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "Utility/UtilityTargetSample.h"

namespace Nexus::Utility
{
struct FUtilityDecisionCapture;
namespace Tests { struct FUtilityAgentKernelTestAccess; }
// Serialized, bounded per-registration state. Prepared profile leases have portable final release.
// No profile cooking, generic state-machine program or heap scratch is created by these operations.
class NEXUSUTILITY_API FUtilityAgentKernel final
{
public:
	static constexpr FUtilityIndex MaxTargetInput = 16;
	static constexpr FUtilityIndex MaxSubjects = 256;

	[[nodiscard]] FUtilityProfileError Prepare(FUtilityRuntimeProfileLease Profile,
		std::span<const std::uint32_t> Bindings = {}) noexcept;
	[[nodiscard]] bool CanUse(const FUtilityRuntimeProfile& Profile) const noexcept;
	[[nodiscard]] FUtilityRuntimeProfileLease SelectInputProfile(const FUtilityRuntimeProfileLease& Preferred) const noexcept;
	[[nodiscard]] FUtilityProfileError SetFacts(const FUtilityRuntimeProfile& Profile,
		std::span<const FUtilityFactSample> Samples, bool bWake) noexcept;
	[[nodiscard]] FUtilityProfileError SetTargets(const FUtilityRuntimeProfile& Profile, std::uint64_t Sequence,
		std::span<const FUtilityTargetSample> Samples) noexcept;
	void Wake() noexcept;
	void Complete(FUtilityTick Tick) noexcept;
	void Reset() noexcept;
	[[nodiscard]] bool HasWake(FUtilityTick Tick, const FUtilityRuntimeProfileLease& Preferred) const noexcept;
	[[nodiscard]] bool IsTargetLost(FUtilityTick Tick) const noexcept;

	// Failure preserves state, Out, OutCapture and the shared evaluator's row/diagnostic bytes.
	// Capture owns the successful revision and evaluator inputs before choice transition or input promotion.
	// Evaluator views expire after its next successful kernel evaluation or direct evaluator call.
	// Copy any rows/diagnostics retained beyond that boundary.
	[[nodiscard]] FUtilityProfileError Evaluate(FUtilityRuntimeEvaluator& Evaluator,
		const FUtilityRuntimeProfileLease& Preferred, FUtilityTick Tick, std::uint64_t Seed,
		FUtilityTick FirstEligible, bool bWoke, FUtilityRuntimeResult& Out, bool bExplain = false,
		FUtilityDecisionCapture* OutCapture = nullptr) noexcept;
	[[nodiscard]] FUtilityAgentObservation ReadObservation() const noexcept { return Observation; }
	[[nodiscard]] FUtilityRuntimeProfileLease GetActiveProfile() const noexcept { return Active; }
	[[nodiscard]] std::span<const FUtilityOptionCooldown> GetCooldowns() const noexcept
	{
		return std::span{Cooldowns}.first(CooldownCount);
	}

private:
	friend struct Tests::FUtilityAgentKernelTestAccess;
	struct FProviderFrame
	{
		std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Facts{};
		FUtilityIndex Count = 0;
	};
	struct FRecordedTarget
	{
		FUtilityTargetKey Key;
		FUtilityTick ValidThrough = 0;
		std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Facts{};
		FUtilityIndex Count = 0;
	};
	struct FEvaluationInputs
	{
		FUtilityFactSnapshot Agent;
		std::array<FUtilityRuntimeTarget, FUtilityRuntimeEvaluator::MaxTargets> Targets{};
		FUtilityIndex Count = 0;
		bool bHasTargets = false;
	};

	[[nodiscard]] FUtilityProfileError RecordGeneration(FUtilityTargetKey Key) noexcept;
	[[nodiscard]] static FUtilityProfileError MakeSnapshot(const FUtilityRuntimeProfile& Profile,
		std::span<const FUtilityFactSample> Samples, FUtilityFactSnapshot& Out) noexcept;
	[[nodiscard]] FUtilityProfileError BuildInputs(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
		FEvaluationInputs& Out) const noexcept;
	[[nodiscard]] FUtilityProfileError BuildTargets(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
		FEvaluationInputs& Out) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateRevision(FUtilityRuntimeEvaluator& Evaluator,
		const FUtilityRuntimeProfileLease& Revision, FUtilityTick Tick, std::uint64_t Seed,
		FUtilityRuntimeResult& Out, bool bExplain, FUtilityDecisionCapture* OutCapture) const noexcept;
	[[nodiscard]] FUtilityProfileError EvaluateCandidate(FUtilityRuntimeEvaluator& Evaluator,
		const FUtilityRuntimeProfileLease& Preferred, FUtilityTick Tick, std::uint64_t Seed,
		FUtilityTick FirstEligible, bool bWoke, FUtilityRuntimeResult& Out, bool bExplain,
		FUtilityDecisionCapture* OutCapture) noexcept;
	void PurgeCooldowns(FUtilityTick Tick) noexcept;
	void PromoteInputs(const FUtilityRuntimeProfile& Profile) noexcept;
	[[nodiscard]] bool Supports(std::uint32_t Binding) const noexcept;

	FUtilityRuntimeProfileLease Active;
	FProviderFrame Providers;
	FProviderFrame PendingProviders;
	std::uint64_t PendingSchema = 0;
	bool bHasPending = false;
	std::array<FRecordedTarget, MaxTargetInput> Targets{};
	FUtilityIndex TargetCount = 0;
	std::uint64_t TargetSequence = 0;
	std::array<FUtilityTargetKey, MaxSubjects> Subjects{};
	FUtilityIndex SubjectCount = 0;
	std::array<FUtilityOptionCooldown, FUtilityProfileLimits::MaxOptions> Cooldowns{};
	FUtilityIndex CooldownCount = 0;
	std::array<std::uint32_t, FUtilityProfileLimits::MaxOptions> StableBindings{};
	FUtilityIndex BindingCount = 0;
	FUtilityAgentObservation Observation;
	std::uint64_t UnsupportedRevision = 0;
	std::uint64_t SuppressedRemovalWake = 0;
	bool bWantsWake = true;
	bool bCompleted = false;
};
}
