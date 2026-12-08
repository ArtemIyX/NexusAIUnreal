#pragma once

#include "StimulusBus/Producer/StimulusLaneRow.h"

namespace Nexus::StimulusBus
{
class FStimulusLane;

struct FStimulusCandidate
{
	const FStimulusLane* Lane;
	const FStimulusLaneRow* Row;
};
}
