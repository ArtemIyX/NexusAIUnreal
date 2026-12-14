#pragma once

#include "Utility/NexusUtilityProfile.h"

namespace Nexus::Utility::Tests
{
class FUtilityLiveProfileFixture
{
public:
	[[nodiscard]] static UNexusUtilityProfile& Make();

	static constexpr int32 Health = 10;
	static constexpr int32 TargetReady = 11;
	static constexpr int32 HealOption = 10;
	static constexpr int32 RestOption = 20;
	static constexpr int32 TargetOption = 30;
	static constexpr int32 IdleOption = 40;

private:
	static void AddBucket(UNexusUtilityProfile& Asset, int32 Id, int32 Rank);
	[[nodiscard]] static FNexusUtilityOption& AddOption(UNexusUtilityProfile& Asset, int32 Id, int32 Bucket);
};
}
