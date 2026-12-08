#pragma once

#include "FStimulusLaneRow.h"

namespace Nexus::StimulusBus
{
class FStimulusLane;

struct FStimulusCandidate
{
	const FStimulusLane* Lane;
	const FStimulusLaneRow* Row;
};
}
