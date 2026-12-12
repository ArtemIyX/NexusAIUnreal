#include "Utility/UtilityDecisionCapture.h"

#if WITH_EDITOR
#include <algorithm>

namespace Nexus::Utility
{
FUtilityRuntimeInput FUtilityDecisionCapture::MakeInput() const noexcept
{
	return {.Agent = &Agent, .Targets = std::span{Targets}.first(std::min(TargetCount, Targets.size())), .bHasTargetSnapshot = bHasTargetFrame,
		.Tick = Tick, .Seed = Seed, .Current = Current, .Entered = Entered,
		.Cooldowns = std::span{Cooldowns}.first(std::min(CooldownCount, Cooldowns.size()))};
}

void FUtilityDecisionCapture::Record(const FUtilityRuntimeProfileLease& Revision, const FUtilityRuntimeInput& Input,
	const FUtilityRuntimeResult& Evaluated) noexcept
{
	if (!Revision || !Input.Agent || Input.Targets.size() > Targets.size() || Input.Cooldowns.size() > Cooldowns.size())
	{
		return;
	}
	Profile = Revision;
	Agent = *Input.Agent;
	TargetCount = Input.Targets.size();
	CooldownCount = Input.Cooldowns.size();
	std::copy(Input.Targets.begin(), Input.Targets.end(), Targets.begin());
	std::copy(Input.Cooldowns.begin(), Input.Cooldowns.end(), Cooldowns.begin());
	Current = Input.Current;
	Entered = Input.Entered;
	Tick = Input.Tick;
	Seed = Input.Seed;
	bHasTargetFrame = Input.bHasTargetSnapshot;
	Result = Evaluated;
}
}
#endif
