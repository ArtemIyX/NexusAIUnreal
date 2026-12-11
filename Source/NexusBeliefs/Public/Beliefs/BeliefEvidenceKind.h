#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefEvidenceKind : std::uint8_t
{
	Glimpse,
	Noticed,
	Identified,
	Recognized,
	Hearing,
	Report
};
}
