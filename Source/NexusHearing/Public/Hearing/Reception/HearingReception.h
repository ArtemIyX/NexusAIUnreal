#pragma once

#include "Hearing/Data/Structs/HearingReceptionConfig.h"
#include "Hearing/HearingApi.h"

namespace Nexus::Hearing
{
struct FHearingPropagationResult;
struct FHearingReceptionResult;
struct FHearingReceptionSnapshot;

class NEXUSHEARING_API FHearingReception
{
public:
	// The host supplies the first processing tick's listener snapshot at or
	// after physical arrival. Retain the snapshot and config as replay inputs.
	// An SNR equal to the threshold is masked.
	[[nodiscard]] static FHearingReceptionResult Evaluate(const FHearingPropagationResult& Propagation,
		const FHearingReceptionSnapshot& Snapshot, const FHearingReceptionConfig& Config = {}) noexcept;

private:
	[[nodiscard]] static bool AreInputsFinite(
		const FHearingReceptionSnapshot& Snapshot, const FHearingReceptionConfig& Config) noexcept;
};
}
