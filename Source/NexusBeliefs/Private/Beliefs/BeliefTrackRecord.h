#pragma once

#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefVisualSample.h"

#include <optional>

namespace Nexus::Beliefs
{
struct FBeliefTrackRecord
{
	FBeliefTrack Filtered{};
	FBeliefTimeUs FilterUs = 0;
	FBeliefEvidenceKey LatestVisualKey{};
	FBeliefVisualSample LatestVisual{};
	std::optional<FBeliefTimeUs> LatestVisualUs{};
	std::optional<FBeliefTimeUs> StrongVisualUs{};
	bool bHasFreshRecognition = false;
};
}
