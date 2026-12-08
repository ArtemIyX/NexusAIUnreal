#pragma once

#include "StimulusBus/Data/Enums/EStimulusKind.h"
#include "StimulusBus/Data/Structs/StimulusKey.h"
#include "StimulusBus/Data/Structs/StimulusVector.h"

namespace Nexus::StimulusBus
{
struct FStimulusInput
{
	FStimulusKey Key;
	FStimulusVector Position;
	// Direction has meaning when EStimulusFlag::HasDirection is set.
	FStimulusVector Direction;
	std::uint32_t RoomId = 0;
	float Strength = 0.0F;
	FStimulusCount Count = 1;
	EStimulusKind Kind = EStimulusKind::Sound;
	FStimulusFlags Flags = 0;

	[[nodiscard]] bool operator==(const FStimulusInput&) const = default;
};
}
