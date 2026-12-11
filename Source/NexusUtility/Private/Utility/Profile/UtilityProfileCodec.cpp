#include "Utility/Profile/UtilityProfileCodec.h"

#include "UtilityProfileArchive.h"
#include "UtilityProfileValidator.h"
#include "UtilityProfileWire.h"

#include <algorithm>
#include <utility>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityProfileCodec::ValidateCountLimits(const FUtilityProfileDefinition& Definition) noexcept
{
	using FLimits = FUtilityProfileLimits;
	if (Definition.Facts.size() > FLimits::MaxFacts || Definition.Buckets.size() > FLimits::MaxBuckets
		|| Definition.Options.size() > FLimits::MaxOptions)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const FUtilityProfileOption& Option : Definition.Options)
	{
		if (Option.ClauseCount > FLimits::MaxGateClauses || Option.ConsiderationCount > FLimits::MaxConsiderations)
		{
			return {EUtilityProfileStatus::CountLimit, Option.Id};
		}
	}
	return {};
}

FUtilityProfileError FUtilityProfileCodec::Cook(const FUtilityProfileDefinition& Definition,
	FUtilityCookedLease& OutProfile) noexcept
{
	if (const FUtilityProfileError Error = ValidateCountLimits(Definition))
	{
		return Error;
	}
	RuntimeSupport::TShared<FUtilityCookedProfile> Candidate = RuntimeSupport::TryMakeShared<FUtilityCookedProfile>();
	if (!Candidate || !Candidate->Facts.TryAssign(Definition.Facts.begin(), Definition.Facts.end())
		|| !Candidate->Buckets.TryAssign(Definition.Buckets.begin(), Definition.Buckets.end())
		|| !Candidate->Options.TryAssign(Definition.Options.begin(), Definition.Options.end()))
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}

	std::sort(Candidate->Facts.begin(), Candidate->Facts.end(), &FUtilityProfileValidator::FactSortsBefore);
	std::sort(Candidate->Buckets.begin(), Candidate->Buckets.end(), &FUtilityProfileValidator::BucketSortsBefore);
	std::sort(Candidate->Options.begin(), Candidate->Options.end(), &FUtilityProfileValidator::OptionSortsBefore);
	for (FUtilityProfileFact& Fact : Candidate->Facts)
	{
		if (!Fact.bHasDefault)
		{
			Fact.DefaultValue = 0.0;
		}
	}
	for (FUtilityProfileOption& Option : Candidate->Options)
	{
		const std::span<FUtilityGateClause> Clauses = std::span{Option.Clauses}.first(Option.ClauseCount);
		std::sort(Clauses.begin(), Clauses.end(), &FUtilityProfileValidator::ClauseSortsBefore);
	}

	Candidate->Settings = Definition.Settings;
	if (const FUtilityProfileError Error = FUtilityProfileValidator::Validate(*Candidate))
	{
		return Error;
	}

	FUtilityProfileHeader Header{Candidate->Settings, static_cast<std::uint32_t>(Candidate->Facts.size()),
		static_cast<std::uint32_t>(Candidate->Buckets.size()), static_cast<std::uint32_t>(Candidate->Options.size())};
	const FUtilityProfileStorageView Storage{{Candidate->Facts.data(), Candidate->Facts.size()},
		{Candidate->Buckets.data(), Candidate->Buckets.size()}, {Candidate->Options.data(), Candidate->Options.size()}};
	FUtilityProfileArchive Measure;
	FUtilityIndex FactBytes = 0;
	if (!FUtilityProfileWire::TransferHeader(Measure, Header))
	{
		return {EUtilityProfileStatus::InvalidHeader};
	}
	const FUtilityIndex FactOffset = Measure.GetPosition();
	if (!FUtilityProfileWire::TransferRows(Measure, Header, Storage, FactBytes))
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	if (!Candidate->Bytes.TryResize(Measure.GetPosition()))
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	FUtilityProfileArchive Writer(std::span<std::byte>{Candidate->Bytes.data(), Candidate->Bytes.size()});
	if (!FUtilityProfileWire::TransferHeader(Writer, Header)
		|| !FUtilityProfileWire::TransferRows(Writer, Header, Storage, FactBytes))
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	Candidate->Settings = Header.Settings;
	RecordFingerprints(*Candidate, FactOffset, FactBytes);
	OutProfile = std::move(Candidate);
	return {};
}

FUtilityProfileError FUtilityProfileCodec::Load(std::span<const std::byte> Bytes, FUtilityCookedLease& OutProfile) noexcept
{
	using FLimits = FUtilityProfileLimits;
	if (Bytes.size() > FLimits::MaxCookedBytes)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	FUtilityProfileArchive Reader(Bytes);
	FUtilityProfileHeader Header;
	if (!FUtilityProfileWire::TransferHeader(Reader, Header))
	{
		return {EUtilityProfileStatus::InvalidHeader};
	}
	if (Header.FactCount > FLimits::MaxFacts || Header.BucketCount > FLimits::MaxBuckets
		|| Header.OptionCount > FLimits::MaxOptions)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	const FUtilityIndex FactOffset = Reader.GetPosition();
	FUtilityIndex FactBytes = 0;
	if (!FUtilityProfileWire::TransferRows(Reader, Header, {}, FactBytes) || Reader.GetPosition() != Bytes.size())
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}

	RuntimeSupport::TShared<FUtilityCookedProfile> Candidate = RuntimeSupport::TryMakeShared<FUtilityCookedProfile>();
	if (!Candidate || !Candidate->Facts.TryResize(Header.FactCount) || !Candidate->Buckets.TryResize(Header.BucketCount)
		|| !Candidate->Options.TryResize(Header.OptionCount))
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	FUtilityProfileArchive DataReader(Bytes.subspan(FactOffset));
	const FUtilityProfileStorageView Storage{{Candidate->Facts.data(), Candidate->Facts.size()},
		{Candidate->Buckets.data(), Candidate->Buckets.size()}, {Candidate->Options.data(), Candidate->Options.size()}};
	if (!FUtilityProfileWire::TransferRows(DataReader, Header, Storage, FactBytes))
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	Candidate->Settings = Header.Settings;
	if (const FUtilityProfileError Error = FUtilityProfileValidator::Validate(*Candidate))
	{
		return Error;
	}
	if (!Candidate->Bytes.TryAssign(Bytes.begin(), Bytes.end()))
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	RecordFingerprints(*Candidate, FactOffset, FactBytes);
	OutProfile = std::move(Candidate);
	return {};
}

void FUtilityProfileCodec::RecordFingerprints(FUtilityCookedProfile& Profile, FUtilityIndex FactOffset,
	FUtilityIndex FactBytes) noexcept
{
	const std::span<const std::byte> Bytes = Profile.GetBytes();
	const std::uint64_t LayoutStamp = Profile.Settings.LayoutHash ^ Profile.Settings.LayoutAbi;
	Profile.SchemaFingerprint = Hash(Bytes.subspan(FactOffset, FactBytes), LayoutStamp);
	Profile.Revision = Hash(Bytes, 0);
}

std::uint64_t FUtilityProfileCodec::Hash(std::span<const std::byte> Bytes, std::uint64_t Seed) noexcept
{
	constexpr std::uint64_t OffsetBasis = 14'695'981'039'346'656'037ULL;
	constexpr std::uint64_t Prime = 1'099'511'628'211ULL;
	std::uint64_t Result = OffsetBasis ^ Seed;
	for (const std::byte Byte : Bytes)
	{
		Result ^= std::to_integer<std::uint64_t>(Byte);
		Result *= Prime;
	}
	return Result;
}
}
