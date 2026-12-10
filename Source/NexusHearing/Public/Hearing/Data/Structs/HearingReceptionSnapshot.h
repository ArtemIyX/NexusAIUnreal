#pragma once

#include "Hearing/Data/Enums/HearingBand.h"
#include "Hearing/Data/HearingTypes.h"

#include <array>
#include <cstddef>
#include <optional>

namespace Nexus::Hearing
{
struct FHearingReceptionSnapshot
{
	static constexpr std::size_t BandCount = static_cast<std::size_t>(EHearingBand::High) + 1U;

	FHearingTimeUs SampleTimeUs = 0;
	std::optional<double> EnvironmentDb;
	std::optional<double> AmbientSourcesDb;
	std::optional<double> RecentSoundsDb;
	std::optional<double> OwnActionsDb;
	// Indexed by EHearingBand. Positive values reduce SNR.
	std::array<double, BandCount> BandModifierDb{};
	double ThresholdDb = 0.0;
};
}
