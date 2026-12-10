#pragma once

#include "Hearing/Data/Enums/HearingReceptionStatus.h"

namespace Nexus::Hearing
{
struct FHearingReceptionResult
{
	EHearingReceptionStatus Status = EHearingReceptionStatus::InvalidPropagation;
	// Diagnostics are populated for Masked and Heard.
	double EffectiveFloorDb = 0.0;
	double SnrDb = 0.0;
	bool bUsedEnvironmentFallback = false;

	[[nodiscard]] bool operator==(const FHearingReceptionResult&) const = default;
};
}
