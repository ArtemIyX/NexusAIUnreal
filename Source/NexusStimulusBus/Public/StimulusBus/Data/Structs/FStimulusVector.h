#pragma once

namespace Nexus::StimulusBus
{
struct FStimulusVector
{
	float X = 0.0F;
	float Y = 0.0F;
	float Z = 0.0F;

	[[nodiscard]] bool operator==(const FStimulusVector&) const = default;
};
}
