#pragma once

#include "Utility/UtilityFitScenario.h"
#include "Utility/UtilityFitStatus.h"
#include "Utility/UtilityFitWeight.h"
#include "Utility/Profile/UtilityProfileError.h"
#include "Containers/Array.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Utility
{
class FUtilityFitEvidence;
class FUtilityWeightFitter;

struct FUtilityFitResult
{
	EUtilityFitStatus Status = EUtilityFitStatus::Invalid;
	EUtilityFitReason Reason = EUtilityFitReason::None;
	FUtilityProfileError Error;
	TArray<FUtilityFitWeight> Weights;
	TArray<FUtilityFitScenario> Scenarios;
	// Continuous model objective. Scenarios contain relative margins from the actual rounded evaluator.
	double ModeledMinimumLogSlack = 0.0;
	// A conflict subset remains infeasible in the fit model. The cap can prevent proving every member necessary.
	bool bIsConflictReductionCapped = false;
	int64 Steps = 0;

private:
	friend class FUtilityWeightFitter;
	RuntimeSupport::TShared<const FUtilityFitEvidence> Evidence;
};
}
