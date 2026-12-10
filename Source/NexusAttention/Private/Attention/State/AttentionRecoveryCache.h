#pragma once

#include "AttentionAdmission.h"

namespace Nexus::Attention
{
struct FAttentionRecoveryCache
{
	// Scoring sees one immutable bucket snapshot and time per submit attempt.
	std::size_t FirstBucket = FAttentionAdmission::NoBucket;
	std::size_t SecondBucket = FAttentionAdmission::NoBucket;
	FAttentionHabituation FirstLevel = 0;
	FAttentionHabituation SecondLevel = 0;
};
}
