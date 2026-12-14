#pragma once

#include "Utility/Data/Structs/UtilityPreparedInput.h"
#include "Utility/Data/Structs/UtilityResult.h"

#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Utility
{
class FUtilityEvaluationSchedule;
struct FUtilityEvaluationTiming;
struct FUtilityPreparedData;
struct FUtilityRequest;
struct FUtilityScheduledInput;

class NEXUSUTILITY_API FUtilityPreparedProfile
{
public:
	FUtilityPreparedProfile();
	~FUtilityPreparedProfile();
	FUtilityPreparedProfile(FUtilityPreparedProfile&& Other) noexcept;
	FUtilityPreparedProfile& operator=(FUtilityPreparedProfile&& Other) noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

	// Copies the static configuration and curves. Live values, eligibility, cooldowns and timing are supplied at evaluation.
	// FUtilityPreparationLimits bounds work and candidate storage before allocation.
	// Validation and allocation failures preserve the previous profile. The caller serializes preparation and evaluation.
	[[nodiscard]] std::optional<FUtilityValidationFailure> Prepare(const FUtilityRequest& Configuration) noexcept;

	// Normalize by multiplication only when the reciprocal scaling preserves the reference division.
	[[nodiscard]] FUtilityResult Evaluate(const FUtilityPreparedInput& Input) const;
	// Four agents sharing this profile use four SIMD lanes. A remainder uses the same kernel with inactive lanes.
	// Returns false without writing outputs if input and result counts differ.
	[[nodiscard]] bool EvaluateBatch(
		std::span<const FUtilityPreparedInput> Inputs, std::span<FUtilityResult> Results) const;

	// Empty means the stable agent is not due. A wake event or an unstable agent bypasses throttling.
	[[nodiscard]] std::optional<FUtilityResult> EvaluateIfDue(const FUtilityPreparedInput& Input,
		FUtilityEvaluationSchedule& Schedule, const FUtilityEvaluationTiming& Timing) const;

	// Collects only due inputs into SIMD groups. Skipped outputs are empty.
	[[nodiscard]] bool EvaluateBatchIfDue(
		std::span<const FUtilityScheduledInput> Inputs, std::span<std::optional<FUtilityResult>> Results) const;

private:
	void EvaluateDue(std::span<const FUtilityScheduledInput> Inputs, std::span<std::optional<FUtilityResult>> Results,
		std::span<const FUtilityIndex> Due) const;

	RuntimeSupport::TUnique<FUtilityPreparedData> Data;
};
}
