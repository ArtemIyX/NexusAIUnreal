#include "UtilityFixtureVerification.h"

#if WITH_EDITOR
namespace Nexus::Utility::Tests
{
void FUtilityFixtureVerification::AuthorProfile(UNexusUtilityProfile& Profile)
{
	constexpr int32 ActiveBucket = 10;
	constexpr int32 FallbackBucket = 20;
	Profile.ProfileId = 700;
	Profile.FallbackOptionId = Idle;

	FNexusUtilityFact& HealthFact = Profile.Facts.AddDefaulted_GetRef();
	HealthFact.Id = Health;
	HealthFact.bHasDefault = true;
	HealthFact.DefaultValue = 0.75;
	FNexusUtilityFact& ReadyFact = Profile.Facts.AddDefaulted_GetRef();
	ReadyFact.Id = Ready;
	ReadyFact.Type = ENexusUtilityFactType::Bool;
	ReadyFact.Unit = ENexusUtilityFactUnit::Unitless;
	ReadyFact.bIsSafety = true;
	FNexusUtilityFact& Trait = Profile.Facts.AddDefaulted_GetRef();
	Trait.Id = Personality;
	Trait.Source = ENexusUtilityFactSource::Personality;
	Trait.bHasDefault = true;
	Trait.DefaultValue = 1.0;

	FNexusUtilityBucket& Main = Profile.Buckets.AddDefaulted_GetRef();
	Main.Id = ActiveBucket;
	Main.Rank = 2;
	Main.ActivationThreshold = 0.5;
	Profile.Buckets.AddDefaulted_GetRef().Id = FallbackBucket;

	FNexusUtilityOption& HealOption = AddOption(Profile, Heal, ActiveBucket);
	HealOption.Considerations.AddDefaulted_GetRef().FactId = Health;
	HealOption.PersonalityFactId = Personality;
	HealOption.MinPersonalityMultiplier = 0.5F;
	FNexusUtilityOption& InspectOption = AddOption(Profile, Inspect, ActiveBucket);
	InspectOption.Weight = 0.5F;
	InspectOption.EnterGate = ENexusUtilityGateMode::All;
	InspectOption.GateClauses.Add({Ready, ENexusUtilityGateComparison::Equal, 1.0});
	FNexusUtilityOption& RestOption = AddOption(Profile, Rest, ActiveBucket);
	RestOption.Weight = 0.5F;
	RestOption.CooldownTicks = 10;
	AddOption(Profile, Idle, FallbackBucket).Weight = 0.9F;
}

FNexusUtilityOption& FUtilityFixtureVerification::AddOption(UNexusUtilityProfile& Profile, int32 Id, int32 Bucket)
{
	FNexusUtilityOption& Option = Profile.Options.AddDefaulted_GetRef();
	Option.Id = Id;
	Option.HfsmStateId = Id;
	Option.BucketId = Bucket;
	return Option;
}

FNexusUtilityDecisionFixture FUtilityFixtureVerification::Passing(int32 Id)
{
	FNexusUtilityDecisionFixture Fixture;
	Fixture.Id = Id;
	Fixture.ExpectedWinner.OptionId = Heal;
	Fixture.ExpectedOrder.Add({Heal, 0});
	Fixture.MinimumRelativeMargin = 0.25;
	return Fixture;
}
}
#endif
