#include "Utility/Profile/UtilityCookedProfile.h"

namespace Nexus::Utility
{
const FUtilityProfileFact* FUtilityCookedProfile::FindFact(std::uint32_t Id) const noexcept
{
	for (const FUtilityProfileFact& Fact : Facts)
	{
		if (Fact.Id == Id)
		{
			return &Fact;
		}
	}
	return nullptr;
}

const FUtilityProfileOption* FUtilityCookedProfile::FindOption(FUtilityOptionId Id) const noexcept
{
	for (const FUtilityProfileOption& Option : Options)
	{
		if (Option.Id == Id)
		{
			return &Option;
		}
	}
	return nullptr;
}
}
