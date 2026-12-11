#include "UtilityTargetGenerations.h"

#include <span>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityTargetGenerations::Record(FUtilityTargetKey Key) noexcept
{
	for (FUtilityTargetKey& Subject : std::span{Subjects}.first(Count))
	{
		if (Subject.Subject == Key.Subject)
		{
			if (Key.Generation < Subject.Generation)
			{
				return {EUtilityProfileStatus::InvalidFact, Key.Subject};
			}
			Subject = Key;
			return {};
		}
	}
	if (Count == Subjects.size())
	{
		return {EUtilityProfileStatus::CountLimit, Key.Subject};
	}
	Subjects[Count++] = Key;
	return {};
}
}
