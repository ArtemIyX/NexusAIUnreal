#pragma once

#include <cstdint>

namespace Nexus::StimulusBus
{
enum class EStimulusKind : std::uint8_t
{
	Sound,
	Light,
	Smell,
	Damage,
	Special,
	Social,
};
}
