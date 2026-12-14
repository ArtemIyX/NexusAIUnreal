#include "UtilityProfileWire.h"

#include "UtilityProfileArchive.h"
#include "Utility/Profile/UtilityProfileCodec.h"

namespace Nexus::Utility
{
bool FUtilityProfileWire::TransferHeader(FUtilityProfileArchive& Archive, FUtilityProfileHeader& Header) noexcept
{
	constexpr std::uint32_t Magic = 0x4C54554E; // NUTL
	std::uint32_t WireMagic = Magic;
	std::uint32_t Version = FUtilityProfileCodec::FormatVersion;
	Archive.Word(WireMagic);
	Archive.Word(Version);
	Archive.Word(Header.Settings.Id);
	Archive.Word(Header.Settings.FallbackOptionId);
	Archive.Word(Header.Settings.LayoutAbi);
	Archive.Word(Header.Settings.LayoutHash);
	Archive.Float(Header.Settings.SwitchMargin);
	Archive.Enum(Header.Settings.Selection);
	Archive.Word(Header.Settings.TopCount);
	Archive.Float(Header.Settings.TopWindow);
	Archive.Word(Header.FactCount);
	Archive.Word(Header.BucketCount);
	Archive.Word(Header.OptionCount);
	return Archive.IsValid() && WireMagic == Magic && Version == FUtilityProfileCodec::FormatVersion;
}

bool FUtilityProfileWire::TransferRows(FUtilityProfileArchive& Archive, const FUtilityProfileHeader& Header,
	const FUtilityProfileStorageView& Storage, FUtilityIndex& OutFactBytes) noexcept
{
	const FUtilityIndex Start = Archive.GetPosition();
	FUtilityProfileFact ScratchFact;
	for (FUtilityIndex Index = 0; Index < Header.FactCount && Archive.IsValid(); ++Index)
	{
		TransferFact(Archive, Storage.Facts.empty() ? ScratchFact : Storage.Facts[Index]);
	}
	OutFactBytes = Archive.GetPosition() - Start;
	FUtilityProfileBucket ScratchBucket;
	for (FUtilityIndex Index = 0; Index < Header.BucketCount && Archive.IsValid(); ++Index)
	{
		TransferBucket(Archive, Storage.Buckets.empty() ? ScratchBucket : Storage.Buckets[Index]);
	}
	FUtilityProfileOption ScratchOption;
	for (FUtilityIndex Index = 0; Index < Header.OptionCount && Archive.IsValid(); ++Index)
	{
		if (!TransferOption(Archive, Storage.Options.empty() ? ScratchOption : Storage.Options[Index]))
		{
			return false;
		}
	}
	return Archive.IsValid();
}

void FUtilityProfileWire::TransferFact(FUtilityProfileArchive& Archive, FUtilityProfileFact& Fact) noexcept
{
	Archive.Word(Fact.Id);
	Archive.Enum(Fact.Type);
	Archive.Enum(Fact.Unit);
	Archive.Enum(Fact.Source);
	Archive.Bool(Fact.bIsSafety);
	Archive.Bool(Fact.bHasDefault);
	Archive.Float(Fact.Minimum);
	Archive.Float(Fact.Maximum);
	Archive.Float(Fact.DefaultValue);
}

void FUtilityProfileWire::TransferBucket(FUtilityProfileArchive& Archive, FUtilityProfileBucket& Bucket) noexcept
{
	Archive.Word(Bucket.Id);
	Archive.Word(Bucket.Rank);
	Archive.Float(Bucket.Threshold);
}

bool FUtilityProfileWire::TransferOption(FUtilityProfileArchive& Archive, FUtilityProfileOption& Option) noexcept
{
	Archive.Word(Option.Id);
	Archive.Word(Option.BucketId);
	Archive.Word(Option.HfsmStateId);
	Archive.Float(Option.Weight);
	Archive.Float(Option.MinWeight);
	Archive.Float(Option.MaxWeight);
	Archive.Bool(Option.bIsWeightLocked);
	Archive.Word(Option.MinimumTicks);
	Archive.Word(Option.CooldownTicks);
	Archive.Float(Option.Inertia);
	Archive.Enum(Option.Target);
	Archive.Word(Option.PersonalityFactId);
	Archive.Float(Option.MinPersonalityMultiplier);
	Archive.Float(Option.MaxPersonalityMultiplier);
	Archive.Enum(Option.Gate);
	Archive.Word(Option.ClauseCount);
	Archive.Word(Option.ConsiderationCount);
	if (!Archive.IsValid() || Option.ClauseCount > Option.Clauses.size()
		|| Option.ConsiderationCount > Option.Considerations.size())
	{
		return false;
	}
	TransferClauses(Archive, Option);
	TransferConsiderations(Archive, Option);
	return Archive.IsValid();
}

void FUtilityProfileWire::TransferClauses(FUtilityProfileArchive& Archive, FUtilityProfileOption& Option) noexcept
{
	for (FUtilityGateClause& Clause : std::span{Option.Clauses}.first(Option.ClauseCount))
	{
		Archive.Word(Clause.FactId);
		Archive.Enum(Clause.Comparison);
		Archive.Float(Clause.Operand);
	}
}

void FUtilityProfileWire::TransferConsiderations(FUtilityProfileArchive& Archive,
	FUtilityProfileOption& Option) noexcept
{
	for (FUtilityProfileConsideration& Consideration : std::span{Option.Considerations}.first(Option.ConsiderationCount))
	{
		Archive.Word(Consideration.FactId);
		Archive.Float(Consideration.Minimum);
		Archive.Float(Consideration.Maximum);
		for (FUtilityValue& Sample : Consideration.Samples)
		{
			Archive.Float(Sample);
		}
	}
}
}
