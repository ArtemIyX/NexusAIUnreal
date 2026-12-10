#pragma once

#include "Attention/Data/Enums/AttentionBand.h"

namespace Nexus::Attention
{
struct FAttentionCategory;
struct FAttentionCurve;
struct FAttentionProfile;
struct FAttentionScore;
struct FAttentionScoreRequest;

class FAttentionScoring
{
public:
	// Inputs and category have already been validated.
	[[nodiscard]] static FAttentionScore Score(const FAttentionProfile& Profile, const FAttentionCategory& Category,
		const FAttentionScoreRequest& Request) noexcept;

private:
	[[nodiscard]] static double EvaluateCurve(const FAttentionCurve& Curve, double Value) noexcept;
	[[nodiscard]] static EAttentionBand ResolveBand(const FAttentionProfile& Profile,
		const FAttentionCategory& Category, const FAttentionScoreRequest& Request,
		const FAttentionScore& Scores) noexcept;
};
}
