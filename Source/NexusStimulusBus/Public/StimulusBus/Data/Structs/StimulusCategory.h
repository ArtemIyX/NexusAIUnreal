#pragma once

#include "StimulusBus/Data/Enums/EStimulusKind.h"
#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
struct FStimulusCategory
{
	FStimulusCategoryId Id = 0;
	EStimulusKind Kind = EStimulusKind::Sound;
	FStimulusFlags AllowedFlags = 0;
	FStimulusFlags RequiredFlags = 0;
	std::int16_t Priority = 0;
};
}
