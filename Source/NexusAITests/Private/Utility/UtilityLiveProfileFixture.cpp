#include "UtilityLiveProfileFixture.h"

#if WITH_EDITOR
namespace Nexus::Utility::Tests
{
UNexusUtilityProfile& FUtilityLiveProfileFixture::Make()
{
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	Asset.ProfileId = 51;
	Asset.FallbackOptionId = IdleOption;
	Asset.Facts.AddDefaulted_GetRef().Id = Health;
	FNexusUtilityFact& Ready = Asset.Facts.AddDefaulted_GetRef();
	Ready.Id = TargetReady;
	Ready.Type = ENexusUtilityFactType::Bool;
	Ready.Unit = ENexusUtilityFactUnit::Unitless;
	Ready.Source = ENexusUtilityFactSource::SanitizedTarget;
	Ready.bIsSafety = true;

	constexpr int32 TargetBucket = 100;
	constexpr int32 OwnBodyBucket = 200;
	constexpr int32 IdleBucket = 300;
	AddBucket(Asset, TargetBucket, 3);
	AddBucket(Asset, OwnBodyBucket, 2);
	AddBucket(Asset, IdleBucket, 1);

	FNexusUtilityOption& Heal = AddOption(Asset, HealOption, OwnBodyBucket);
	Heal.EnterGate = ENexusUtilityGateMode::All;
	Heal.GateClauses.Add({Health, ENexusUtilityGateComparison::LessEqual, 0.5});
	Heal.MinimumTicks = 3;
	Heal.CooldownTicks = 7;
	FNexusUtilityConsideration& Benefit = Heal.Considerations.AddDefaulted_GetRef();
	Benefit.FactId = Health;
	Benefit.CurveShape = ENexusUtilityCurveShape::Inverse;

	AddOption(Asset, RestOption, OwnBodyBucket).Weight = 0.4F;
	FNexusUtilityOption& Inspect = AddOption(Asset, TargetOption, TargetBucket);
	Inspect.Target = ENexusUtilityTargetBinding::SanitizedTarget;
	Inspect.EnterGate = ENexusUtilityGateMode::All;
	Inspect.GateClauses.Add({TargetReady, ENexusUtilityGateComparison::Equal, 1.0});
	static_cast<void>(AddOption(Asset, IdleOption, IdleBucket));
	return Asset;
}

void FUtilityLiveProfileFixture::AddBucket(UNexusUtilityProfile& Asset, int32 Id, int32 Rank)
{
	FNexusUtilityBucket& Bucket = Asset.Buckets.AddDefaulted_GetRef();
	Bucket.Id = Id;
	Bucket.Rank = Rank;
}

FNexusUtilityOption& FUtilityLiveProfileFixture::AddOption(UNexusUtilityProfile& Asset, int32 Id, int32 Bucket)
{
	FNexusUtilityOption& Option = Asset.Options.AddDefaulted_GetRef();
	Option.Id = Id;
	Option.HfsmStateId = Id;
	Option.BucketId = Bucket;
	return Option;
}
}
#endif
