#include "Utility/UtilityRuntimeProfile.h"

#include "UtilityRuntimeBindings.h"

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
