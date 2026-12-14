#pragma once
#include "AIRuntime/RuntimeReplay.h"

namespace Nexus::AIRuntime::RuntimeCompleteReplayPolicy
{
inline bool SeedsValid(const FRuntimeReplayInitialSeeds& S, bool bSpatialEnabled) noexcept
{
	const bool Nonzero = S.NextAgentOrdinal && S.NextUtilityCaptureOrdinal && S.NextSpatialTileIncarnation && S.NextSpatialProviderIncarnation
		&& S.NextSpatialPinOrdinal && S.NextSpatialQueryIncarnation && S.Stimulus.NextFramePin && S.Stimulus.NextAmbientControl
		&& S.Hearing.NextListener && S.Hearing.NextResult && S.Vision.Kernel.NextSequence && S.Vision.Kernel.NextObservation
		&& S.Vision.NextProviderIncarnation && S.Vision.NextDomainIncarnation && S.Cognition.NextAudience
		&& S.Cognition.NextCue && S.Cognition.NextVisionEvidence && S.Blackboard.NextBoard
		&& S.Actions.NextMachine && S.Actions.NextLease && S.Actions.NextInvocation && S.Actions.NextEvent
		&& S.Planning.NextGoal && S.Planning.NextPlan;
	return Nonzero && (!bSpatialEnabled || (S.NextSpatialTileIncarnation != UINT64_MAX && S.NextSpatialProviderIncarnation != UINT64_MAX
		&& S.NextSpatialPinOrdinal != UINT64_MAX && S.NextSpatialQueryIncarnation != UINT64_MAX));
}
}
