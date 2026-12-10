#include "AttentionPrepared.h"

#include "../AttentionInsights.h"

#include "AttentionGeometry.h"
#include "AttentionRules.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

namespace Nexus::Attention
{
bool FAttentionPrepared::IsValidSnapshot(const FAttentionSnapshot& Snapshot) noexcept
{
	using FRules = FAttentionRules;
	return Snapshot.Binding.Listener.Id != 0 && Snapshot.Binding.Listener.Generation != 0
		&& Snapshot.Binding.ProfileRevision != 0 && Snapshot.Tier <= EAttentionTier::Far
		&& FRules::IsUnitFactor(Snapshot.Arousal) && FRules::IsUnitFactor(Snapshot.FocusStrength)
		&& FRules::IsUnitFactor(Snapshot.CognitiveLoad) && FRules::IsUnitFactor(Snapshot.ReflexDelayFactor)
		&& FRules::IsUnitFactor(Snapshot.CognitiveDelayFactor)
		&& (!Snapshot.FocusDirection || FAttentionGeometry::IsUnit(*Snapshot.FocusDirection))
		&& (!Snapshot.Heading || FAttentionGeometry::IsUnit(*Snapshot.Heading));
}

bool FAttentionPrepared::IsValidCue(const FAttentionCue& Cue, const FAttentionTimeUs SampleUs) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_ValidateCue);
	using FRules = FAttentionRules;
	return Cue.Key.Modality <= EAttentionModality::Smell && Cue.ArrivalUs <= SampleUs && FRules::IsNumeric(Cue.SnrDb)
		&& FRules::IsUnitFactor(Cue.ExplanationFactor) && (!Cue.Direction || FAttentionGeometry::IsUnit(*Cue.Direction))
		&& (!Cue.Distance
			|| (Cue.Distance->MinMetres >= 0.0 && Cue.Distance->MinMetres <= Cue.Distance->MaxMetres
				&& FRules::IsNumeric(Cue.Distance->MaxMetres)));
}
}
