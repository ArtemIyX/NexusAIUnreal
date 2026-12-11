#pragma once

#include "Hearing/Data/Structs/HearingLocalizationWedge.h"
#include "Hearing/HearingApi.h"

#include <optional>

namespace Nexus::Hearing
{
struct FHearingLocalizationSample;
struct FHearingPropagationResult;
struct FHearingReceptionResult;

class FHearingLocalization final
{
public:
	// Missing localization inputs produce no located evidence. Retain the successful value through cue maturity.
	[[nodiscard]] static NEXUSHEARING_API std::optional<FHearingLocalizationWedge> Estimate(
		const FHearingLocalizationSample& Sample, const FHearingPropagationResult& Propagation,
		const FHearingReceptionResult& Reception, FHearingTimeUs ReceptionUs) noexcept;

private:
	[[nodiscard]] static double Noise(std::uint64_t Key) noexcept;
	[[nodiscard]] static double Quantize(double Value, double Step, double Offset) noexcept;
};
}
