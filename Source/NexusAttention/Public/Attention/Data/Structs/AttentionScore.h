#pragma once

#include "Attention/Data/Enums/AttentionBand.h"
#include "Attention/Data/Enums/AttentionQuadrant.h"
#include "Attention/Data/Enums/AttentionStatus.h"

namespace Nexus::Attention
{
struct FAttentionScore
{
	EAttentionStatus Status = EAttentionStatus::Unprepared;
	EAttentionBand Band = EAttentionBand::None;
	EAttentionQuadrant Quadrant = EAttentionQuadrant::Unknown;
	double Raw = 0.0;
	double Effective = 0.0;
	double FocusGain = 1.0;
	double SnrFactor = 0.0;
	double ProximityFactor = 0.0;
	double NoveltyFactor = 0.0;
	double ExplanationFactor = 0.0;
	bool bHasReflex = false;
	bool bHasCognitive = false;

	[[nodiscard]] bool operator==(const FAttentionScore&) const noexcept = default;
};
}
