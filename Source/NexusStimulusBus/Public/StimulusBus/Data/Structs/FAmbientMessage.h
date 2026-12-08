#pragma once

#include "StimulusBus/Data/Enums/EAmbientOperation.h"
#include "StimulusBus/Data/Structs/FStimulusKey.h"
#include "StimulusBus/Data/Structs/FStimulusVector.h"

namespace Nexus::StimulusBus
{
struct FAmbientMessage
{
	// Key.Source is a host-assigned ambient ID and generation. Ambient IDs
	// are independent of ordinary event source IDs. An absent ID is invalid.
	FStimulusKey Key;
	EAmbientOperation Operation = EAmbientOperation::Start;
	// These fields are ignored for Stop.
	FStimulusVector Position;
	float Strength = 0.0F;
	float Radius = 0.0F;
	std::uint32_t RoomId = 0;

	[[nodiscard]] bool operator==(const FAmbientMessage&) const = default;
};
} // namespace Nexus::StimulusBus
