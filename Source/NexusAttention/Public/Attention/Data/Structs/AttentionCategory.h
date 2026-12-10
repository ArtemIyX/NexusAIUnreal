#pragma once

#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionCurve.h"

namespace Nexus::Attention
{
struct FAttentionCategory
{
	FAttentionCategoryId Id = 0;
	double Prior = 1.0;
	double Onset = 1.0;
	FAttentionCurve Snr;
	FAttentionCurve Proximity;
	bool bHasStartle = false;
	double StartleThreshold = 0.8;
	double StartleDistanceMetres = 10.0;
	FAttentionHabituation HabituationIncrement = 4096;
};
}
