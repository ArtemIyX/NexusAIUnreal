#include "AttentionScoring.h"

#include "AttentionGeometry.h"
#include "AttentionRules.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSnapshot.h"

namespace Nexus::Attention
{
FAttentionScore FAttentionScoring::Score(const FAttentionProfile& Profile, const FAttentionCategory& Category,
	const FAttentionScoreRequest& Request) noexcept
{
	FAttentionScore Scores;
	Scores.Status = EAttentionStatus::Ok;
	Scores.Quadrant = FAttentionGeometry::GetQuadrant(Request.Snapshot, Request.Cue);
	Scores.SnrFactor = EvaluateCurve(Category.Snr, Request.Cue.SnrDb);
	Scores.ProximityFactor = Request.Cue.Distance ? EvaluateCurve(Category.Proximity, Request.Cue.Distance->MaxMetres)
												  : Category.Proximity.MissingFactor;
	Scores.NoveltyFactor = 1.0 - static_cast<double>(Request.Habituation) / FAttentionRules::MaxHabituation;
	Scores.ExplanationFactor = Request.Cue.ExplanationFactor;
	Scores.Raw = Category.Prior * Category.Onset * Scores.SnrFactor * Scores.ProximityFactor * Scores.NoveltyFactor
			   * Scores.ExplanationFactor;
	Scores.FocusGain = FAttentionGeometry::GetFocusGain(Profile, Request.Snapshot, Request.Cue);
	Scores.Effective = Scores.Raw * Scores.FocusGain;
	Scores.Band = ResolveBand(Profile, Category, Request, Scores);
	Scores.bHasReflex = Scores.Band == EAttentionBand::Startle || Scores.Band == EAttentionBand::Orient;
	Scores.bHasCognitive = Scores.Effective > Profile.NoticeThreshold
						&& (Request.Snapshot.Tier == EAttentionTier::Near || Profile.bIsFarCognitiveEnabled);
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

EAttentionBand FAttentionScoring::ResolveBand(const FAttentionProfile& Profile, const FAttentionCategory& Category,
	const FAttentionScoreRequest& Request, const FAttentionScore& Scores) noexcept
{
	const double Orient = Profile.RelaxedOrientThreshold
						+ (Profile.CombatOrientThreshold - Profile.RelaxedOrientThreshold) * Request.Snapshot.Arousal;
	if (Request.Snapshot.Tier == EAttentionTier::Near)
	{
		if (Category.bHasStartle && Scores.Raw > Category.StartleThreshold && Request.Cue.Distance
			&& Request.Cue.Distance->MaxMetres <= Category.StartleDistanceMetres)
		{
			return EAttentionBand::Startle;
		}
		if (Scores.Effective > Orient)
		{
			return EAttentionBand::Orient;
		}
	}
	const bool bIsNoticeAllowed = Request.Snapshot.Tier == EAttentionTier::Near || Profile.bIsFarCognitiveEnabled;
	return bIsNoticeAllowed && Scores.Effective > Profile.NoticeThreshold ? EAttentionBand::Notice
																		  : EAttentionBand::None;
}
}
