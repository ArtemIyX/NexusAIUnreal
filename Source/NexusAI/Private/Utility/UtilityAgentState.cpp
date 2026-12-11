#include "UtilityAgentState.h"

#include "Utility/NexusUtilityProfile.h"

#include <algorithm>
#include <limits>

namespace Nexus::Utility
{
bool FUtilityAgentState::Start(const FUtilityRuntimeProfile& Profile, TConstArrayView<int32> HfsmBindings)
{
	std::array<std::uint32_t, FUtilityProfileLimits::MaxOptions> Ids;
	FUtilityIndex Count = 0;
	if (HfsmBindings.Num() > static_cast<int32>(Ids.size()))
	{
		return false;
	}
	if (HfsmBindings.IsEmpty())
	{
		for (const FUtilityProfileOption& Option : Profile.GetCooked().GetOptions())
		{
			Ids[Count++] = Option.HfsmStateId;
		}
	}
	else
	{
		for (const int32 Id : HfsmBindings)
		{
			if (Id <= 0)
			{
				return false;
			}
			Ids[Count++] = static_cast<std::uint32_t>(Id);
		}
	}
	return Hfsm.Start(std::span{Ids}.first(Count)) && CanUse(Profile);
}

bool FUtilityAgentState::CanUse(const FUtilityRuntimeProfile& Profile) const noexcept
{
	for (const FUtilityProfileOption& Option : Profile.GetCooked().GetOptions())
	{
		if (!Hfsm.Supports(Option.HfsmStateId))
		{
			return false;
		}
	}
	return true;
}

FUtilityRuntimeProfileLease FUtilityAgentState::SelectInputProfile(const UNexusUtilityProfile* Asset) const
{
	const FUtilityRuntimeProfileLease Preferred = IsValid(Asset) ? Asset->AcquireRevision() : FUtilityRuntimeProfileLease{};
	return Preferred && Preferred->GetCooked().GetRevision() != UnsupportedRevision && CanUse(*Preferred)
		? Preferred : Active;
}

void FUtilityAgentState::Complete(FUtilityTick Tick) noexcept
{
	if (!Active || bCompleted)
	{
		return;
	}
	const FUtilityProfileOption* Option = Active->GetCooked().FindOption(Hfsm.Observation.Choice.Identity.Option);
	if (!Option)
	{
		return;
	}
	PurgeCooldowns(Tick);
	if (Option->CooldownTicks != 0 && CooldownCount < Cooldowns.size())
	{
		const FUtilityTick Maximum = std::numeric_limits<FUtilityTick>::max();
		const FUtilityTick Duration = (std::min)(Maximum - Tick, static_cast<FUtilityTick>(Option->CooldownTicks));
		Cooldowns[CooldownCount++] = {Option->Id, Tick + Duration};
	}
	bCompleted = true;
	bWantsWake = true;
}

void FUtilityAgentState::PurgeCooldowns(FUtilityTick Tick) noexcept
{
	const std::span<const FUtilityOptionCooldown> Entries = std::span{Cooldowns}.first(CooldownCount);
	FUtilityIndex Retained = 0;
	for (const FUtilityOptionCooldown& Entry : Entries)
	{
		if (Entry.Until > Tick && Active && Active->GetCooked().FindOption(Entry.Option))
		{
			Cooldowns[Retained++] = Entry;
		}
	}
	CooldownCount = Retained;
}

bool FUtilityAgentState::IsTargetLost(FUtilityTick Tick) const noexcept
{
	const FUtilityTargetKey Key = Hfsm.Observation.Choice.Identity.Target;
	if (Key.Subject == 0)
	{
		return false;
	}
	for (const FUtilityAgentRecordedTarget& Target : std::span{LatestTargets.Targets}.first(LatestTargets.Count))
	{
		if (Target.Key == Key && Target.ValidThrough >= Tick)
		{
			return false;
		}
	}
	return true;
}
}
