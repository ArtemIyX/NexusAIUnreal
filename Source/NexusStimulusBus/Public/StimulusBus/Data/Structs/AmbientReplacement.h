#pragma once

#include "StimulusBus/Data/Structs/AmbientMessage.h"

namespace Nexus::StimulusBus
{
struct FAmbientReplacement
{
	FAmbientMessage Stop;
	FAmbientMessage Start;
};
} // namespace Nexus::StimulusBus
