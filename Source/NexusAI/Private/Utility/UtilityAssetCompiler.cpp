#include "UtilityAssetCompiler.h"

#if WITH_EDITOR
Nexus::Utility::FUtilityProfileError UNexusUtilityProfile::CookAuthoring(
	Nexus::Utility::FUtilityRuntimeProfileLease& OutProfile) const
{
	return Nexus::Utility::FUtilityAssetCompiler::Compile(*this, OutProfile);
}

namespace Nexus::Utility
{
FUtilityProfileError FUtilityAssetCompiler::Compile(const UNexusUtilityProfile& Asset, FUtilityRuntimeProfileLease& Out)
{
	using FLimits = FUtilityProfileLimits;
	if (Asset.Facts.Num() > FLimits::MaxFacts || Asset.Buckets.Num() > FLimits::MaxBuckets
		|| Asset.Options.Num() > FLimits::MaxOptions)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const FNexusUtilityOption& Option : Asset.Options)
	{
		if (Option.GateClauses.Num() > FLimits::MaxGateClauses || Option.Considerations.Num() > FLimits::MaxConsiderations)
		{
			const std::uint32_t Id = Option.Id > 0 ? static_cast<std::uint32_t>(Option.Id) : 0;
			return {EUtilityProfileStatus::CountLimit, Id};
		}
	}
	const bool bIsBest = Asset.Selection == ENexusUtilitySelectionMode::Best;
	if (Asset.ProfileId <= 0 || Asset.FallbackOptionId <= 0 || (!bIsBest && (Asset.TopCount < 2
		|| Asset.TopCount > FLimits::MaxOptions)))
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	FUtilityProfileSettings Settings;
	Settings.Id = static_cast<std::uint32_t>(Asset.ProfileId);
	Settings.FallbackOptionId = static_cast<FUtilityOptionId>(Asset.FallbackOptionId);
	Settings.SwitchMargin = Asset.SwitchMargin;
	Settings.Selection = static_cast<EUtilitySelectionMode>(Asset.Selection);
	if (!bIsBest)
	{
		Settings.TopCount = static_cast<std::uint8_t>(Asset.TopCount);
		Settings.TopWindow = Asset.TopWindow;
	}

	TArray<FUtilityProfileFact> Facts;
	if (const FUtilityProfileError Error = CopyFacts(Asset, Facts))
	{
		return Error;
	}
	TArray<FUtilityProfileBucket> Buckets;
	if (const FUtilityProfileError Error = CopyBuckets(Asset, Buckets))
	{
		return Error;
	}
	TArray<FUtilityProfileOption> Options;
	Options.Reserve(Asset.Options.Num());
	for (const FNexusUtilityOption& Option : Asset.Options)
	{
		if (const FUtilityProfileError Error = CopyOption(Option, Options.AddDefaulted_GetRef()))
		{
			return Error;
		}
	}
	const FUtilityProfileDefinition Definition{Settings, {Facts.GetData(), static_cast<FUtilityIndex>(Facts.Num())},
		{Buckets.GetData(), static_cast<FUtilityIndex>(Buckets.Num())},
		{Options.GetData(), static_cast<FUtilityIndex>(Options.Num())}};
	return FUtilityRuntimeProfile::Cook(Definition, Out);
}

FUtilityProfileError FUtilityAssetCompiler::CopyFacts(const UNexusUtilityProfile& Asset, TArray<FUtilityProfileFact>& Out)
{
	Out.Reserve(Asset.Facts.Num());
	for (const FNexusUtilityFact& Fact : Asset.Facts)
	{
		if (Fact.Id <= 0)
		{
			return {EUtilityProfileStatus::InvalidFact};
		}
		Out.Add({static_cast<std::uint32_t>(Fact.Id), static_cast<EUtilityFactType>(Fact.Type),
			static_cast<EUtilityFactUnit>(Fact.Unit), static_cast<EUtilityFactSource>(Fact.Source), Fact.bIsSafety,
			Fact.bHasDefault, Fact.Minimum, Fact.Maximum, Fact.DefaultValue});
	}
	return {};
}

FUtilityProfileError FUtilityAssetCompiler::CopyBuckets(
	const UNexusUtilityProfile& Asset, TArray<FUtilityProfileBucket>& Out)
{
	Out.Reserve(Asset.Buckets.Num());
	for (const FNexusUtilityBucket& Bucket : Asset.Buckets)
	{
		if (Bucket.Id <= 0 || Bucket.Rank < 0)
		{
			return {EUtilityProfileStatus::InvalidBucket};
		}
		Out.Add({static_cast<std::uint32_t>(Bucket.Id), static_cast<FUtilityBucketRank>(Bucket.Rank),
			Bucket.ActivationThreshold});
	}
	return {};
}

FUtilityProfileError FUtilityAssetCompiler::CopyOption(const FNexusUtilityOption& Authored, FUtilityProfileOption& Out)
{
	if (Authored.Id <= 0 || Authored.BucketId <= 0 || Authored.HfsmStateId <= 0
		|| Authored.MinimumTicks < 0 || Authored.CooldownTicks < 0 || Authored.PersonalityFactId < 0)
	{
		return {EUtilityProfileStatus::InvalidOption};
	}
	Out.Id = static_cast<FUtilityOptionId>(Authored.Id);
	Out.BucketId = static_cast<std::uint32_t>(Authored.BucketId);
	Out.HfsmStateId = static_cast<std::uint32_t>(Authored.HfsmStateId);
	Out.Weight = Authored.Weight;
	Out.MinWeight = Authored.MinWeight;
	Out.MaxWeight = Authored.MaxWeight;
	Out.bIsWeightLocked = Authored.bIsWeightLocked;
	Out.MinimumTicks = static_cast<std::uint32_t>(Authored.MinimumTicks);
	Out.CooldownTicks = static_cast<std::uint32_t>(Authored.CooldownTicks);
	Out.Inertia = Authored.Inertia;
	Out.Target = static_cast<EUtilityTargetBinding>(Authored.Target);
	Out.PersonalityFactId = static_cast<std::uint32_t>(Authored.PersonalityFactId);
	Out.MinPersonalityMultiplier = Authored.MinPersonalityMultiplier;
	Out.MaxPersonalityMultiplier = Authored.MaxPersonalityMultiplier;
	Out.Gate = static_cast<EUtilityGateMode>(Authored.EnterGate);
	return CopyOptionInputs(Authored, Out);
}
}
#endif
