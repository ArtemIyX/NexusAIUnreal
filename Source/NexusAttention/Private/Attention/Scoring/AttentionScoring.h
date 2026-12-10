#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Enums/AttentionQuadrant.h"

namespace Nexus::Attention
{
struct FAttentionCategory;
struct FAttentionCue;
struct FAttentionCurve;
struct FAttentionDirection;
struct FAttentionProfile;
struct FAttentionScoringContext;
struct FAttentionSnapshot;
struct FAttentionScore;
struct FAttentionScoreRequest;

class FAttentionScoring
{
public:
	// Inputs and category have already been validated.
	[[nodiscard]] static FAttentionScore Score(const FAttentionProfile& Profile, const FAttentionCategory& Category,
		const FAttentionScoreRequest& Request) noexcept;
	[[nodiscard]] static FAttentionScoringContext Prepare(
		const FAttentionProfile& Profile, const FAttentionSnapshot& Snapshot) noexcept;
	[[nodiscard]] static const FAttentionDirection* GetHorizontalCue(const FAttentionCue& Cue) noexcept;
	[[nodiscard]] static FAttentionScore ScorePrepared(const FAttentionScoringContext& Context,
		const FAttentionCategory& Category, const FAttentionScoreRequest& Request, EAttentionQuadrant Quadrant,
		const FAttentionDirection* Direction) noexcept;

private:
	[[nodiscard]] static double EvaluateCurve(const FAttentionCurve& Curve, double Value) noexcept;
	[[nodiscard]] static EAttentionBand ResolveBand(const FAttentionScoringContext& Context,
		const FAttentionCategory& Category, const FAttentionCue& Cue, const FAttentionScore& Scores) noexcept;
};
}
