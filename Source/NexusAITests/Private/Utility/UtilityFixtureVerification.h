#pragma once

#if WITH_EDITOR
#include "Utility/NexusUtilityFixtureSet.h"
#include "Utility/NexusUtilityProfile.h"

namespace Nexus::Utility::Tests
{
class FUtilityFixtureVerification
{
public:
	static void AuthorProfile(UNexusUtilityProfile& Profile);
	[[nodiscard]] static FNexusUtilityDecisionFixture Passing(int32 Id);

	static constexpr int32 Health = 10;
	static constexpr int32 Ready = 20;
	static constexpr int32 Personality = 30;
	static constexpr int32 Heal = 100;
	static constexpr int32 Inspect = 110;
	static constexpr int32 Rest = 120;
	static constexpr int32 Idle = 130;

private:
	[[nodiscard]] static FNexusUtilityOption& AddOption(UNexusUtilityProfile& Profile, int32 Id, int32 Bucket);
};
}
#endif
