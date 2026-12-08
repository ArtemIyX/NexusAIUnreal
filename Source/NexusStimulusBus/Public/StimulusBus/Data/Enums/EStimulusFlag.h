#pragma once

#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
enum class EStimulusFlag : FStimulusFlags
{
	Impulsive = 1U << 0U,
	Moving = 1U << 1U,
	Indoor = 1U << 2U,
	Phantom = 1U << 3U,
	HasDirection = 1U << 4U,
};
}
