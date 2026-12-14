#include "AttentionScoring.h"

#include "../AttentionInsights.h"

#include "AttentionGeometry.h"
#include "AttentionRules.h"
#include "AttentionScoringContext.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

#include <algorithm>

namespace Nexus::Attention
{
FAttentionScore FAttentionScoring::Score(const FAttentionProfile& Profile, const FAttentionCategory& Category,
	const FAttentionScoreRequest& Request) noexcept
{
	const FAttentionScoringContext Context = Prepare(Profile, Request.Snapshot);
	const FAttentionDirection* const Direction = GetHorizontalCue(Request.Cue);
	return ScorePrepared(
		Context, Category, Request, FAttentionGeometry::GetQuadrant(Context.Heading, Direction), Direction);
}

FAttentionScoringContext FAttentionScoring::Prepare(
	const FAttentionProfile& Profile, const FAttentionSnapshot& Snapshot) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_PrepareScoring);
	FAttentionScoringContext Context{Profile, Snapshot};
	if (Snapshot.Heading && FAttentionGeometry::HasHorizontalDirection(*Snapshot.Heading))
	{
		Context.Heading = &*Snapshot.Heading;
	}
	if (Snapshot.FocusDirection)
	{
		Context.Focus = &*Snapshot.FocusDirection;
		Context.InsideGain = 1.0 + Profile.FocusInsideBonus * Snapshot.FocusStrength;
		Context.OutsideGain = (std::max)(0.0,
			1.0 - Profile.FocusOutsidePenalty * Snapshot.FocusStrength * (1.0 + Snapshot.CognitiveLoad));
	}
	Context.OrientThreshold = Profile.RelaxedOrientThreshold
							+ (Profile.CombatOrientThreshold - Profile.RelaxedOrientThreshold) * Snapshot.Arousal;
	Context.bIsNear = Snapshot.Tier == EAttentionTier::Near;
	Context.bCanNotice = Context.bIsNear || Profile.bIsFarCognitiveEnabled;
	return Context;
}

const FAttentionDirection* FAttentionScoring::GetHorizontalCue(const FAttentionCue& Cue) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_HorizontalCue);
	return Cue.Direction && FAttentionGeometry::HasHorizontalDirection(*Cue.Direction) ? &*Cue.Direction : nullptr;
}

FAttentionScore FAttentionScoring::ScorePrepared(const FAttentionScoringContext& Context,
	const FAttentionCategory& Category, const FAttentionScoreRequest& Request, const EAttentionQuadrant Quadrant,
	const FAttentionDirection* const Direction) noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_Score);
	FAttentionScore Scores;
	Scores.Status = EAttentionStatus::Ok;
	Scores.Quadrant = Quadrant;
	{
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_Curves);
		Scores.SnrFactor = EvaluateCurve(Category.Snr, Request.Cue.SnrDb);
		Scores.ProximityFactor = Request.Cue.Distance
								   ? EvaluateCurve(Category.Proximity, Request.Cue.Distance->MaxMetres)
								   : Category.Proximity.MissingFactor;
	}
	Scores.NoveltyFactor = 1.0 - static_cast<double>(Request.Habituation) / FAttentionRules::MaxHabituation;
	Scores.ExplanationFactor = Request.Cue.ExplanationFactor;
	Scores.Raw = Category.Prior * Category.Onset * Scores.SnrFactor * Scores.ProximityFactor * Scores.NoveltyFactor
			   * Scores.ExplanationFactor;
	if (Context.Focus != nullptr && Direction != nullptr)
	{
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_FocusGeometry);
		const bool bIsInside = FAttentionGeometry::Dot(*Context.Focus, *Direction) >= Context.Profile.FocusConeCosine;
		Scores.FocusGain = bIsInside ? Context.InsideGain : Context.OutsideGain;
	}
	Scores.Effective = Scores.Raw * Scores.FocusGain;
	Scores.Band = ResolveBand(Context, Category, Request.Cue, Scores);
	Scores.bHasReflex = Scores.Band == EAttentionBand::Startle || Scores.Band == EAttentionBand::Orient;
	Scores.bHasCognitive = Scores.Effective > Context.Profile.NoticeThreshold && Context.bCanNotice;
	return Scores;
}

double FAttentionScoring::EvaluateCurve(const FAttentionCurve& Curve, const double Value) noexcept
{
	if (Curve.Count == 0)
	{
		return Curve.MissingFactor;
	}
	if (Value <= Curve.Points[0].Input)
	{
		return Curve.Points[0].Factor;
	}
	for (std::size_t Index = 1; Index < Curve.Count; ++Index)
	{
		const FAttentionCurvePoint& Next = Curve.Points[Index];
		if (Value <= Next.Input)
		{
			const FAttentionCurvePoint& Prev = Curve.Points[Index - 1];
			const double Alpha = (Value - Prev.Input) / (Next.Input - Prev.Input);
			return Prev.Factor + (Next.Factor - Prev.Factor) * Alpha;
		}
	}
	return Curve.Points[Curve.Count - 1].Factor;
}

EAttentionBand FAttentionScoring::ResolveBand(const FAttentionScoringContext& Context,
	const FAttentionCategory& Category, const FAttentionCue& Cue, const FAttentionScore& Scores) noexcept
{
	if (Context.bIsNear)
	{
		if (Category.bHasStartle && Scores.Raw > Category.StartleThreshold && Cue.Distance
			&& Cue.Distance->MaxMetres <= Category.StartleDistanceMetres)
		{
			return EAttentionBand::Startle;
		}
		if (Scores.Effective > Context.OrientThreshold)
		{
			return EAttentionBand::Orient;
		}
	}
	return Context.bCanNotice && Scores.Effective > Context.Profile.NoticeThreshold ? EAttentionBand::Notice
																					: EAttentionBand::None;
}
}
