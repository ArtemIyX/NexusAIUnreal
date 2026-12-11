#include "UtilityAgentState.h"

#include "UtilityAgentEvaluationInputs.h"

#include <algorithm>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityAgentState::BuildTargets(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
	FUtilityAgentEvaluationInputs& Out) const noexcept
{
	Out.bHasTargetFrame = LatestTargets.Sequence != 0;
	const std::span<const FUtilityAgentRecordedTarget> Recorded = std::span{LatestTargets.Targets}.first(LatestTargets.Count);
	const bool bIsActiveSchema = Profile.GetCooked().GetSchemaFingerprint() == Active->GetCooked().GetSchemaFingerprint();
	std::array<const FUtilityAgentRecordedTarget*, FUtilityRuntimeEvaluator::MaxTargets> Rejected;
	FUtilityIndex RejectedCount = 0;
	FUtilityIndex Accepted = 0;
	for (const FUtilityAgentRecordedTarget& Source : Recorded)
	{
		if (Accepted == Out.TargetStorage.size())
		{
			break;
		}
		if (Source.ValidThrough >= Tick)
		{
			FUtilityRuntimeTarget& Target = Out.TargetStorage[Accepted];
			const std::span<const FUtilityFactSample> Samples = std::span{Source.Facts}.first(Source.FactCount);
			// Project the latest accepted source frame onto the current declarations.
			const FUtilityProfileError Error = MakeSnapshot(Profile, Samples, Target.Facts);
			if (!Error)
			{
				Target.Key = Source.Key;
				Target.ValidThrough = Source.ValidThrough;
				Target.bHasValidFacts = true;
				++Accepted;
				continue;
			}
			if (!bIsActiveSchema)
			{
				return Error;
			}
		}
		if (RejectedCount < Rejected.size())
		{
			Rejected[RejectedCount++] = &Source;
		}
	}

	// Invalid and expired subjects are useful for diagnostics, without consuming valid candidate slots.
	for (FUtilityIndex Index = 0; Index < RejectedCount && Accepted < Out.TargetStorage.size(); ++Index)
	{
		const FUtilityAgentRecordedTarget& Source = *Rejected[Index];
		FUtilityRuntimeTarget& Target = Out.TargetStorage[Accepted++];
		Target.Key = Source.Key;
		Target.ValidThrough = Source.ValidThrough;
		Target.bHasValidFacts = false;
	}
	const std::span<FUtilityRuntimeTarget> Targets = std::span{Out.TargetStorage}.first(Accepted);
	std::sort(Targets.begin(), Targets.end(), &LowerKey);
	Out.TargetCount = Accepted;
	return {};
}

bool FUtilityAgentState::LowerKey(const FUtilityRuntimeTarget& First, const FUtilityRuntimeTarget& Second) noexcept
{
	return First.Key < Second.Key;
}
}
