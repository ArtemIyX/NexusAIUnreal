#pragma once

#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
struct FStimulusBurstCategory
{
	FStimulusCategoryId Id = 0;
	FStimulusTime WindowUs = 0;
};
} // namespace Nexus::StimulusBus
