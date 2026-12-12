#include "UtilityFixtureInputs.h"

#include "Utility/UtilityFixtureRunner.h"

#include <algorithm>

namespace Nexus::Utility
{
class FUtilityFixtureInputBuilder
{
public:
	[[nodiscard]] static FUtilityProfileError ReadFacts(const FUtilityRuntimeProfile& Profile,
		TConstArrayView<FNexusUtilityFixtureFact> Authored, bool bIsTarget, FUtilityFactSnapshot& Out);
	[[nodiscard]] static FUtilityProfileError ReadTargets(const FUtilityRuntimeProfile& Profile,
		const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out);
	[[nodiscard]] static bool ReadTiming(const FUtilityCookedProfile& Cooked,
		const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out, bool bRequireAuthoredCooldown);

private:
	[[nodiscard]] static bool SortsBefore(const FUtilityRuntimeTarget& First, const FUtilityRuntimeTarget& Second);
};

EUtilityFixtureOutcome FUtilityFixtureRunner::BuildInputs(const FUtilityRuntimeProfile& Profile,
	const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out, FUtilityProfileError& Error,
	bool bRequireAuthoredCooldown)
{
	if (!FUtilityFixtureInputBuilder::ReadTiming(Profile.GetCooked(), Fixture, Out, bRequireAuthoredCooldown))
	{
		return EUtilityFixtureOutcome::InvalidFixture;
	}
	Error = FUtilityFixtureInputBuilder::ReadFacts(Profile, Fixture.Facts, false, Out.Agent);
	if (Error)
	{
		return EUtilityFixtureOutcome::InvalidFact;
	}
	Error = FUtilityFixtureInputBuilder::ReadTargets(Profile, Fixture, Out);
	if (Error)
	{
		return EUtilityFixtureOutcome::InvalidTarget;
	}
	return EUtilityFixtureOutcome::Passed;
}

FUtilityProfileError FUtilityFixtureInputBuilder::ReadFacts(const FUtilityRuntimeProfile& Profile,
	TConstArrayView<FNexusUtilityFixtureFact> Authored, bool bIsTarget, FUtilityFactSnapshot& Out)
{
	if (Authored.Num() > static_cast<int32>(FUtilityProfileLimits::MaxFacts))
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Samples;
	FUtilityIndex Count = 0;
	for (const FNexusUtilityFixtureFact& Fact : Authored)
	{
		const EUtilityFactSource Source = static_cast<EUtilityFactSource>(Fact.Source);
		if (Fact.Id <= 0 || (Source == EUtilityFactSource::SanitizedTarget) != bIsTarget)
		{
			return {EUtilityProfileStatus::InvalidFact, Fact.Id > 0 ? static_cast<std::uint32_t>(Fact.Id) : 0};
		}
		Samples[Count++] = {static_cast<std::uint32_t>(Fact.Id), static_cast<EUtilityFactType>(Fact.Type), Source, Fact.Value};
	}
	return Profile.PrepareFacts(std::span{Samples}.first(Count), Out);
}

FUtilityProfileError FUtilityFixtureInputBuilder::ReadTargets(const FUtilityRuntimeProfile& Profile,
	const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out)
{
	if (Fixture.Targets.Num() > static_cast<int32>(Out.TargetStorage.size()))
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (!Fixture.bHasTargetFrame && !Fixture.Targets.IsEmpty())
	{
		return {EUtilityProfileStatus::InvalidFact};
	}
	for (const FNexusUtilityFixtureTarget& Authored : Fixture.Targets)
	{
		if (Authored.SubjectId <= 0 || Authored.Generation <= 0 || Authored.ValidThroughTick < 0)
		{
			return {EUtilityProfileStatus::InvalidFact};
		}
		FUtilityRuntimeTarget& Target = Out.TargetStorage[Out.TargetCount++];
		Target.Key = {static_cast<FUtilitySubjectId>(Authored.SubjectId), static_cast<std::uint32_t>(Authored.Generation)};
		Target.ValidThrough = static_cast<FUtilityTick>(Authored.ValidThroughTick);
		if (const FUtilityProfileError Error = ReadFacts(Profile, Authored.Facts, true, Target.Facts))
		{
			return Error;
		}
	}
	const std::span<FUtilityRuntimeTarget> Targets = std::span{Out.TargetStorage}.first(Out.TargetCount);
	std::sort(Targets.begin(), Targets.end(), &SortsBefore);
	for (FUtilityIndex Index = 1; Index < Targets.size(); ++Index)
	{
		if (Targets[Index - 1].Key.Subject == Targets[Index].Key.Subject)
		{
			return {EUtilityProfileStatus::InvalidFact, Targets[Index].Key.Subject};
		}
	}
	return {};
}

bool FUtilityFixtureInputBuilder::ReadTiming(const FUtilityCookedProfile& Cooked,
	const FNexusUtilityDecisionFixture& Fixture, FUtilityFixtureInputs& Out, bool bRequireAuthoredCooldown)
{
	if (Fixture.Tick < 0 || Fixture.Seed < 0 || Fixture.EnteredTick < 0 || Fixture.EnteredTick > Fixture.Tick
		|| Fixture.Current.OptionId < 0 || Fixture.Current.SubjectId < 0 || Fixture.CurrentTargetGeneration < 0
		|| Fixture.Cooldowns.Num() > static_cast<int32>(Out.CooldownStorage.size()))
	{
		return false;
	}
	if (Fixture.Current.OptionId != 0)
	{
		const FUtilityOptionId Id = static_cast<FUtilityOptionId>(Fixture.Current.OptionId);
		const FUtilityProfileOption* Option = Cooked.FindOption(Id);
		const bool bHasSubject = Fixture.Current.SubjectId != 0;
		const bool bHasGeneration = Fixture.CurrentTargetGeneration != 0;
		if (!Option || bHasSubject != (Option->Target == EUtilityTargetBinding::SanitizedTarget)
			|| bHasGeneration != bHasSubject)
		{
			return false;
		}
		Out.Current = {Id, {static_cast<FUtilitySubjectId>(Fixture.Current.SubjectId),
			static_cast<std::uint32_t>(Fixture.CurrentTargetGeneration)}};
	}
	else if (Fixture.Current.SubjectId != 0 || Fixture.CurrentTargetGeneration != 0 || Fixture.EnteredTick != 0)
	{
		return false;
	}
	for (const FNexusUtilityFixtureCooldown& Cooldown : Fixture.Cooldowns)
	{
		if (Cooldown.OptionId <= 0 || Cooldown.UntilTick < 0)
		{
			return false;
		}
		const FUtilityOptionId Id = static_cast<FUtilityOptionId>(Cooldown.OptionId);
		const FUtilityProfileOption* Option = Cooked.FindOption(Id);
		// A recorded deadline can outlive a recook that disables future cooldowns.
		if (!Option || (bRequireAuthoredCooldown && Option->CooldownTicks == 0))
		{
			return false;
		}
		for (const FUtilityOptionCooldown& Previous : std::span{Out.CooldownStorage}.first(Out.CooldownCount))
		{
			if (Previous.Option == Id)
			{
				return false;
			}
		}
		Out.CooldownStorage[Out.CooldownCount++] = {Id, static_cast<FUtilityTick>(Cooldown.UntilTick)};
	}
	return true;
}

bool FUtilityFixtureInputBuilder::SortsBefore(const FUtilityRuntimeTarget& First, const FUtilityRuntimeTarget& Second)
{
	return First.Key < Second.Key;
}
}
