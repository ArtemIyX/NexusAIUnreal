#pragma once

#include "HearingFixtureStatus.h"
#include "HearingIntakeStats.h"
#include "HearingOwnedSound.h"

#include <span>
#include <vector>

namespace Nexus::StimulusBus
{
class FStimulusConsumer;
struct FStimulusInput;
}

namespace Nexus::Hearing::Tests
{
class FHearingBusIntake
{
public:
	[[nodiscard]] bool Prepare(FHearingCount Capacity, std::span<const FHearingCategoryId> Categories);
	// A capacity failure consumes the bus batch, preserves the previous owned
	// buffer and counts the entire eligible group as dropped.
	[[nodiscard]] EHearingFixtureStatus CopyNext(
		StimulusBus::FStimulusConsumer& Consumer, FHearingIntakeStats& Stats) noexcept;
	[[nodiscard]] std::span<const FHearingOwnedSound> GetSounds() const noexcept { return Sounds; }

private:
	[[nodiscard]] bool IsSupported(const StimulusBus::FStimulusInput& Input) const noexcept;

	FHearingCount Capacity = 0;
	std::vector<FHearingCategoryId> Supported;
	std::vector<FHearingOwnedSound> Sounds;
};
}
