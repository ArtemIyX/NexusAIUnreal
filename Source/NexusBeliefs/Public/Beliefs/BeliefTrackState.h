#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefTrackState : std::uint8_t
{
	None,
	Visible,
	Recent,
	Lost,
	Stale
};
}
