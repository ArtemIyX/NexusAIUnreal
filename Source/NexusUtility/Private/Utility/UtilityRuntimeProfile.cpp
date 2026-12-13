#include "Utility/UtilityRuntimeProfile.h"

#include "UtilityRuntimeBindings.h"
#include "Profile/UtilityProfileArchive.h"
#include "Profile/UtilityProfileWire.h"

#include <array>
#include <limits>
#include <utility>

namespace Nexus::Utility
{
FUtilityRuntimeProfile::FUtilityRuntimeProfile(FConstructionToken) noexcept
{
}
FUtilityRuntimeProfile::~FUtilityRuntimeProfile() = default;

FUtilityProfileError FUtilityRuntimeProfile::Cook(FUtilityProfileDefinition Definition, FUtilityRuntimeProfileLease& OutProfile) noexcept
{
	if (const FUtilityProfileError Error = FUtilityProfileCodec::ValidateCountLimits(Definition))
	{
		return Error;
	}
	FWritableLease Candidate = RuntimeSupport::TryMakeShared<FUtilityRuntimeProfile>(FConstructionToken{});
	if (!Candidate)
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	Candidate->Bindings = RuntimeSupport::TryMakeUnique<FUtilityRuntimeBindings>();
	if (!Candidate->Bindings)
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	if (const FUtilityProfileError Error = Candidate->Bindings->PrepareLayout(Definition.Facts))
	{
		return Error;
	}
	Definition.Settings.LayoutAbi = Blackboard::FBlackboardAbi::Version;
	Definition.Settings.LayoutHash = Candidate->Bindings->Layout.GetHash();
	if (const FUtilityProfileError Error = FUtilityProfileCodec::Cook(Definition, Candidate->Cooked))
	{
		return Error;
	}
	return Finish(std::move(Candidate), OutProfile);
}

FUtilityProfileError FUtilityRuntimeProfile::Load(std::span<const std::byte> Bytes, FUtilityRuntimeProfileLease& OutProfile) noexcept
{
	return LoadPrepared(Bytes, OutProfile, true);
}

FUtilityProfileError FUtilityRuntimeProfile::MeasureScalarCanonical(std::span<const std::byte> Bytes,
	FUtilityRuntimeProfileCapacity& OutCapacity) noexcept
{
	if (!Bytes.empty())
	{
		const auto Input = reinterpret_cast<std::uintptr_t>(Bytes.data());
		const auto Output = reinterpret_cast<std::uintptr_t>(&OutCapacity);
		if (Input <= Output ? Output - Input < Bytes.size() : Input - Output < sizeof(OutCapacity))
		{
			return {EUtilityProfileStatus::InvalidBytes};
		}
	}
	if (Bytes.size() > FUtilityProfileLimits::MaxCookedBytes) { return {EUtilityProfileStatus::CountLimit}; }
	FUtilityProfileArchive Reader(Bytes);
	FUtilityProfileHeader Header;
	if (!FUtilityProfileWire::TransferHeader(Reader, Header)) { return {EUtilityProfileStatus::InvalidHeader}; }
	if (Header.FactCount > FUtilityProfileLimits::MaxFacts || Header.BucketCount > FUtilityProfileLimits::MaxBuckets ||
		Header.OptionCount > FUtilityProfileLimits::MaxOptions) { return {EUtilityProfileStatus::CountLimit}; }
	std::array<FUtilityProfileFact, FUtilityProfileLimits::MaxFacts> Facts;
	std::array<FUtilityProfileBucket, FUtilityProfileLimits::MaxBuckets> Buckets;
	std::array<FUtilityProfileOption, FUtilityProfileLimits::MaxOptions> Options;
	const FUtilityProfileStorageView Storage{std::span{Facts}.first(Header.FactCount),
		std::span{Buckets}.first(Header.BucketCount), std::span{Options}.first(Header.OptionCount)};
	FUtilityIndex FactBytes = 0;
	if (!FUtilityProfileWire::TransferRows(Reader, Header, Storage, FactBytes) || Reader.GetPosition() != Bytes.size())
	{
		return {EUtilityProfileStatus::InvalidBytes};
	}
	if (Header.Settings.LayoutAbi != Blackboard::FBlackboardAbi::Version || !Header.Settings.LayoutHash ||
		Header.Settings.LayoutHash > (std::numeric_limits<Blackboard::FBlackboardLayoutHash>::max)())
	{
		return {EUtilityProfileStatus::InvalidLayout, Header.Settings.Id};
	}
	if (Header.Settings.Selection > EUtilitySelectionMode::WeightedTopN) { return {EUtilityProfileStatus::InvalidSelection, Header.Settings.Id}; }
	for (const auto& Fact : Storage.Facts)
	{
		if (Fact.Unit > EUtilityFactUnit::Metres) { return {EUtilityProfileStatus::InvalidFact, Fact.Id}; }
	}
	FUtilityRuntimeProfileCapacity Capacity;
	if (const auto Error = FUtilityRuntimeBindings::MeasureScalar(Storage.Facts, Storage.Options,
		static_cast<Blackboard::FBlackboardLayoutHash>(Header.Settings.LayoutHash), Capacity)) { return Error; }
	const auto CookedBytes = RuntimeSupport::SharedAllocationSize<FUtilityCookedProfile>() +
		Storage.Facts.size_bytes() + Storage.Buckets.size_bytes() + Storage.Options.size_bytes() + Bytes.size();
	const auto RuntimeBytes = RuntimeSupport::SharedAllocationSize<FUtilityRuntimeProfile>();
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (CookedBytes > Maximum - RuntimeBytes || Capacity.ReservedBytes > Maximum - RuntimeBytes - CookedBytes)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	Capacity.ReservedBytes += CookedBytes + RuntimeBytes;
	Capacity.ColdPeakBytes = Capacity.ReservedBytes;
	Capacity.AllocationCount += 2 + std::size_t(!Storage.Facts.empty()) + std::size_t(!Storage.Buckets.empty()) +
		std::size_t(!Storage.Options.empty()) + std::size_t(!Bytes.empty());
	OutCapacity = Capacity;
	return {};
}

FUtilityProfileError FUtilityRuntimeProfile::LoadScalar(std::span<const std::byte> Bytes, FUtilityRuntimeProfileLease& OutProfile) noexcept
{
	return LoadPrepared(Bytes, OutProfile, false);
}

FUtilityProfileError FUtilityRuntimeProfile::LoadPrepared(std::span<const std::byte> Bytes,
	FUtilityRuntimeProfileLease& OutProfile, bool bPrepareStaticEvaluator) noexcept
{
	FUtilityCookedLease Loaded;
	if (const FUtilityProfileError Error = FUtilityProfileCodec::Load(Bytes, Loaded))
	{
		return Error;
	}
	if (Loaded->GetSettings().LayoutAbi != Blackboard::FBlackboardAbi::Version)
	{
		return {EUtilityProfileStatus::InvalidLayout, Loaded->GetSettings().Id};
	}
	FWritableLease Candidate = RuntimeSupport::TryMakeShared<FUtilityRuntimeProfile>(FConstructionToken{});
	if (!Candidate)
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	Candidate->Bindings = RuntimeSupport::TryMakeUnique<FUtilityRuntimeBindings>();
	if (!Candidate->Bindings)
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	Candidate->Cooked = std::move(Loaded);
	if (const FUtilityProfileError Error = Candidate->Bindings->PrepareLayout(Candidate->Cooked->GetFacts()))
	{
		return Error;
	}
	if (Candidate->Bindings->Layout.GetHash() != Candidate->Cooked->GetSettings().LayoutHash)
	{
		return {EUtilityProfileStatus::InvalidLayout, Candidate->Cooked->GetSettings().Id};
	}
	return Finish(std::move(Candidate), OutProfile, bPrepareStaticEvaluator);
}

FUtilityProfileError FUtilityRuntimeProfile::Finish(FWritableLease&& Candidate,
	FUtilityRuntimeProfileLease& OutProfile, bool bPrepareStaticEvaluator) noexcept
{
	if (const FUtilityProfileError Error = Candidate->Bindings->Bind(*Candidate->Cooked))
	{
		return Error;
	}
	if (bPrepareStaticEvaluator)
	{
		Candidate->Bindings->PrepareStaticEvaluator(*Candidate->Cooked);
	}
	OutProfile = std::move(Candidate);
	return {};
}

std::size_t FUtilityRuntimeProfile::GetRetainedStorageBytes() const noexcept
{
	return RuntimeSupport::SharedAllocationSize<FUtilityRuntimeProfile>()
		+ RuntimeSupport::SharedAllocationSize<FUtilityCookedProfile>() - sizeof(FUtilityCookedProfile)
		+ Cooked->GetPreparedStorageBytes() + Bindings->GetPreparedStorageBytes();
}

const FUtilityPreparedProfile* FUtilityRuntimeProfile::GetStaticEvaluator() const noexcept
{
	return Bindings->GetStaticEvaluator();
}

FUtilityProfileError FUtilityRuntimeProfile::PrepareFacts(
	std::span<const FUtilityFactSample> Samples, FUtilityFactSnapshot& OutFacts) const noexcept
{
	const std::span<const FUtilityProfileFact> Facts = Cooked->GetFacts();
	if (Samples.size() > Facts.size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	FUtilityFactSnapshot Candidate;
	Candidate.Schema = Cooked->GetSchemaFingerprint();
	for (FUtilityIndex Index = 0; Index < Facts.size(); ++Index)
	{
		if (Facts[Index].bHasDefault)
		{
			Candidate.Values[Index] = Facts[Index].DefaultValue;
		}
	}
	for (const FUtilityFactSample& Sample : Samples)
	{
		const FUtilityProfileFact* Fact = Cooked->FindFact(Sample.Id);
		if (!Fact || Fact->Type != Sample.Type || Fact->Source != Sample.Source || !Fact->Accepts(Sample.Value))
		{
			return {EUtilityProfileStatus::InvalidFact, Sample.Id};
		}
		const FUtilityIndex Index = static_cast<FUtilityIndex>(Fact - Facts.data());
		if (Candidate.bIsExplicit[Index])
		{
			return {EUtilityProfileStatus::InvalidFact, Sample.Id};
		}
		Candidate.bIsExplicit[Index] = true;
		Candidate.Values[Index] = Sample.Value;
	}
	OutFacts = Candidate;
	return {};
}

FUtilityProfileError FUtilityRuntimeProfile::EvaluateGate(
	FUtilityOptionId OptionId, const FUtilityFactSnapshot& Facts, bool& bOutEligible) const noexcept
{
	if (Facts.GetSchemaFingerprint() != Cooked->GetSchemaFingerprint())
	{
		return {EUtilityProfileStatus::InvalidLayout, OptionId};
	}
	const FUtilityProfileOption* Option = Cooked->FindOption(OptionId);
	if (!Option)
	{
		return {EUtilityProfileStatus::InvalidOption, OptionId};
	}
	const FUtilityIndex Index = static_cast<FUtilityIndex>(Option - Cooked->GetOptions().data());
	return Bindings->EvaluateGate(Index, *Cooked, Facts, bOutEligible);
}

FUtilityProfileError FUtilityRuntimeProfile::EvaluateGates(const FUtilityFactSnapshot& Agent,
	const FUtilityFactSnapshot* Target, std::span<std::uint8_t> OutEligibility) const noexcept
{
	const std::uint64_t Schema = Cooked->GetSchemaFingerprint();
	if (Agent.GetSchemaFingerprint() != Schema || (Target && Target->GetSchemaFingerprint() != Schema))
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (OutEligibility.size() < Cooked->GetOptions().size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	return Bindings->EvaluateGates(*Cooked, Agent, Target, OutEligibility);
}
}
