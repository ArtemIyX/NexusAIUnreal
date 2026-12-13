#pragma once

#include "AIRuntime/RuntimeConfig.h"

namespace Nexus::AIRuntime
{
// Captures both perception stages from pristine tick zero. Utility/Spatial manifest replay
// is not composable with this setup; mixed feature configurations reject replay explicitly.
struct FPerceptionReplaySetup
{
	FRuntimeConfig Config;
	FRuntimeStimulusSeeds Stimulus;
	FRuntimeHearingSeeds Hearing;
	bool operator==(const FPerceptionReplaySetup&) const = default;
};
}
