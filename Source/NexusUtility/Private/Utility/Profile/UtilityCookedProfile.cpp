#include "Utility/Profile/UtilityCookedProfile.h"

namespace Nexus::Utility
{
std::size_t FUtilityCookedProfile::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Facts.capacity() * sizeof(FUtilityProfileFact)
		+ Buckets.capacity() * sizeof(FUtilityProfileBucket) + Options.capacity() * sizeof(FUtilityProfileOption)
		+ Bytes.capacity() * sizeof(std::byte);
}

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
