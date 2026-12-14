#include "Utility/UtilityWeightFitter.h"
#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureRunner.h"
#include "Utility/NexusUtilityProfile.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include <algorithm>

namespace Nexus::Utility
{
class FUtilityFitApply
{
public:
	[[nodiscard]] static bool SameBytes(const FUtilityRuntimeProfileLease& First, const FUtilityRuntimeProfileLease& Second);
	[[nodiscard]] static bool SameSets(const FUtilityFitEvidence& Evidence, TConstArrayView<const UNexusUtilityFixtureSet*> Sets);
	[[nodiscard]] static EUtilityFitApplyStatus Commit(UNexusUtilityProfile& Profile, const FUtilityRuntimeProfile& Candidate,
		const FUtilityFitEvidence& Evidence);

private:
	using FAssignment = TArray<float, TInlineAllocator<FUtilityProfileLimits::MaxOptions>>;
	[[nodiscard]] static bool SameFixtures(const FUtilityFitSetSnapshot& Snapshot, const UNexusUtilityFixtureSet& Set);
	[[nodiscard]] static bool IsCurrent(const UNexusUtilityProfile& Profile, const FUtilityFitEvidence& Evidence);
	[[nodiscard]] static bool PrepareAssignment(const UNexusUtilityProfile& Profile, const FUtilityCookedProfile& Cooked, FAssignment& Out);
	static void Cancel(FScopedTransaction& Transaction, UNexusUtilityProfile& Profile, bool bWasTransactional);
};

EUtilityFitApplyStatus FUtilityWeightFitter::Apply(UNexusUtilityProfile& Profile,
	TConstArrayView<const UNexusUtilityFixtureSet*> Sets, const FUtilityFitResult& Proposal)
{
	if (!IsInGameThread() || !IsValid(&Profile) || Proposal.Status != EUtilityFitStatus::VerifiedProposal || !Proposal.Evidence)
	{
		return EUtilityFitApplyStatus::InvalidProposal;
	}
	// A synchronous Modify listener may replace the caller's proposal while Apply is in progress.
	const TSharedPtr<const FUtilityFitEvidence> PinnedEvidence = Proposal.Evidence;
	const FUtilityFitEvidence& Evidence = *PinnedEvidence;
	TArray<FUtilityFitCase> Cases;
	if (Evidence.Asset.Get() != &Profile || FUtilityFitModel::CollectCases(Profile, Sets, Cases) != EUtilityFitReason::None
		|| !FUtilityFitApply::SameSets(Evidence, Sets) || !FUtilityFitApply::SameBytes(Evidence.Active, Profile.AcquireRevision()))
	{
		return EUtilityFitApplyStatus::Stale;
	}

	FUtilityRuntimeProfileLease Source;
	if (Profile.CookAuthoring(Source) || !FUtilityFitApply::SameBytes(Evidence.Source, Source))
	{
		return EUtilityFitApplyStatus::Stale;
	}
	FUtilityRuntimeProfileLease Candidate;
	if (Proposal.Weights.Num() != static_cast<int32>(Source->GetCooked().GetOptions().size())
		|| FUtilityFitModel::CookWeights(Source->GetCooked(), Proposal.Weights, Candidate)
		|| !FUtilityFitApply::SameBytes(Evidence.Candidate, Candidate))
	{
		return EUtilityFitApplyStatus::InvalidProposal;
	}

	FUtilityFixtureRunner Runner;
	TArray<FUtilityFitScenario> Verified;
	if (!FUtilityFitModel::Verify(Runner, *Candidate, Cases, Verified))
	{
		return EUtilityFitApplyStatus::InvalidProposal;
	}
	return FUtilityFitApply::Commit(Profile, *Candidate, Evidence);
}

bool FUtilityFitApply::SameBytes(const FUtilityRuntimeProfileLease& First, const FUtilityRuntimeProfileLease& Second)
{
	if (!First || !Second)
	{
		return !First && !Second;
	}
	const std::span<const std::byte> A = First->GetCooked().GetBytes();
	const std::span<const std::byte> B = Second->GetCooked().GetBytes();
	return std::equal(A.begin(), A.end(), B.begin(), B.end());
}

bool FUtilityFitApply::SameSets(const FUtilityFitEvidence& Evidence, TConstArrayView<const UNexusUtilityFixtureSet*> Sets)
{
	if (Evidence.Sets.Num() != Sets.Num())
	{
		return false;
	}
	for (const FUtilityFitSetSnapshot& Snapshot : Evidence.Sets)
	{
		const UNexusUtilityFixtureSet* Set = Snapshot.Asset.Get();
		if (!Set || !Sets.Contains(Set) || Snapshot.Id != Set->SetId || !SameFixtures(Snapshot, *Set))
		{
			return false;
		}
	}
	return true;
}

bool FUtilityFitApply::SameFixtures(const FUtilityFitSetSnapshot& Snapshot, const UNexusUtilityFixtureSet& Set)
{
	if (Snapshot.Fixtures.Num() != Set.Fixtures.Num())
	{
		return false;
	}
	const UScriptStruct* Type = FNexusUtilityDecisionFixture::StaticStruct();
	for (int32 Index = 0; Index < Snapshot.Fixtures.Num(); ++Index)
	{
		if (!Type->CompareScriptStruct(&Snapshot.Fixtures[Index], &Set.Fixtures[Index], 0))
		{
			return false;
		}
	}
	return true;
}

bool FUtilityFitApply::IsCurrent(const UNexusUtilityProfile& Profile, const FUtilityFitEvidence& Evidence)
{
	if (!IsValid(&Profile) || Evidence.Asset.Get() != &Profile || !SameBytes(Evidence.Active, Profile.AcquireRevision()))
	{
		return false;
	}
	for (const FUtilityFitSetSnapshot& Snapshot : Evidence.Sets)
	{
		const UNexusUtilityFixtureSet* Set = Snapshot.Asset.Get();
		if (!Set || Snapshot.Id != Set->SetId || Set->Profile.Get() != &Profile || !SameFixtures(Snapshot, *Set))
		{
			return false;
		}
	}
	FUtilityRuntimeProfileLease Source;
	return !Profile.CookAuthoring(Source) && SameBytes(Evidence.Source, Source);
}

bool FUtilityFitApply::PrepareAssignment(const UNexusUtilityProfile& Profile, const FUtilityCookedProfile& Cooked,
	FAssignment& Out)
{
	if (Profile.Options.Num() != static_cast<int32>(Cooked.GetOptions().size()))
	{
		return false;
	}
	std::array<bool, FUtilityProfileLimits::MaxOptions> Assigned{};
	for (const FNexusUtilityOption& Option : Profile.Options)
	{
		const FUtilityProfileOption* Proposed = Cooked.FindOption(static_cast<FUtilityOptionId>(Option.Id));
		if (!Proposed)
		{
			return false;
		}
		const FUtilityIndex Row = Proposed - Cooked.GetOptions().data();
		if (Assigned[Row] || (Option.bIsWeightLocked && Option.Weight != Proposed->Weight))
		{
			return false;
		}
		Assigned[Row] = true;
		Out.Add(Proposed->Weight);
	}
	return true;
}

void FUtilityFitApply::Cancel(FScopedTransaction& Transaction, UNexusUtilityProfile& Profile, bool bWasTransactional)
{
	Transaction.Cancel();
	if (!bWasTransactional && IsValid(&Profile))
	{
		Profile.ClearFlags(RF_Transactional);
	}
}

EUtilityFitApplyStatus FUtilityFitApply::Commit(UNexusUtilityProfile& Profile, const FUtilityRuntimeProfile& Candidate,
	const FUtilityFitEvidence& Evidence)
{
	if (!GEditor || !GEditor->CanTransact() || GEditor->IsTransactionActive())
	{
		return EUtilityFitApplyStatus::TransactionUnavailable;
	}
	const bool bWasTransactional = Profile.HasAnyFlags(RF_Transactional);
	Profile.SetFlags(RF_Transactional);
	FScopedTransaction Transaction(TEXT("NexusUtilityFit"), NSLOCTEXT("NexusUtility", "ApplyFit", "Apply Utility Weight Fit"), &Profile);
	if (!Transaction.IsOutstanding() || !Profile.Modify(false))
	{
		Cancel(Transaction, Profile, bWasTransactional);
		return EUtilityFitApplyStatus::TransactionUnavailable;
	}
	const FUtilityCookedProfile& Cooked = Candidate.GetCooked();
	FAssignment Assignment;
	// Modify broadcasts to editor listeners. Nothing from the original authoring view is borrowed across it.
	if (!IsCurrent(Profile, Evidence) || !PrepareAssignment(Profile, Cooked, Assignment))
	{
		Cancel(Transaction, Profile, bWasTransactional);
		return EUtilityFitApplyStatus::Stale;
	}
	const std::span<const std::byte> Bytes = Cooked.GetBytes();
	if (Profile.InstallCooked({reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size())}))
	{
		Cancel(Transaction, Profile, bWasTransactional);
		return EUtilityFitApplyStatus::PublicationFailed;
	}
	for (int32 Index = 0; Index < Assignment.Num(); ++Index)
	{
		if (Profile.Options[Index].Weight != Assignment[Index])
		{
			Profile.Options[Index].Weight = Assignment[Index];
		}
	}
	Profile.MarkPackageDirty();
	FProperty* Options = FindFProperty<FProperty>(UNexusUtilityProfile::StaticClass(),
		GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options));
	FPropertyChangedEvent Changed(Options, EPropertyChangeType::ValueSet);
	Profile.PostEditChangeProperty(Changed);
	return EUtilityFitApplyStatus::Applied;
}
}
