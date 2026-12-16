#include "UtilityAssetToolkit.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/UtilityEditorFallback.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "NexusUtilityEntries"

namespace Nexus::Utility
{
namespace
{
using EKind = EUtilityEditorItemKind;

template <typename ItemType>
int32 NextId(const TArray<ItemType>& Items, int32 ItemType::*Member = &ItemType::Id)
{
	int32 Highest = 0;
	for (const ItemType& Item : Items)
	{
		Highest = FMath::Max(Highest, Item.*Member);
	}
	if (Highest < MAX_int32)
	{
		return Highest + 1;
	}
	int32 Unused = 1;
	while (Items.ContainsByPredicate([Unused, Member](const ItemType& Item) { return Item.*Member == Unused; }))
	{
		++Unused;
	}
	return Unused;
}

template <typename Edit>
void ChangeEntries(UNexusUtilityProfile& Asset, FName Name, const FText& TransactionLabel,
	EPropertyChangeType::Type ChangeType, Edit&& Change)
{
	FProperty* Property = FindFProperty<FProperty>(UNexusUtilityProfile::StaticClass(), Name);
	const FScopedTransaction Transaction(TransactionLabel);
	Asset.Modify();
	Asset.PreEditChange(Property);
	Change();
	FPropertyChangedEvent Event(Property, ChangeType);
	Asset.PostEditChangeProperty(Event);
	Asset.MarkPackageDirty();
}

template <typename ItemType, typename Initialize>
int32 AppendEntry(UNexusUtilityProfile& Asset, TArray<ItemType>& Items, int32 Limit, FName Property,
	const FText& TransactionLabel, const TSharedPtr<IPropertyHandle>& Reference, Initialize&& InitializeItem)
{
	if (Items.Num() >= Limit)
	{
		return INDEX_NONE;
	}
	const int32 Index = Items.Num();
	const int32 Id = NextId(Items);
	bool bAssigned = true;
	ChangeEntries(Asset, Property, TransactionLabel, EPropertyChangeType::ArrayAdd, [&]
	{
		ItemType& Item = Items.AddDefaulted_GetRef();
		Item.Id = Id;
		InitializeItem(Item, Id);

		if (Reference && Reference->SetValue(Id, EPropertyValueSetFlags::NotTransactable) != FPropertyAccess::Success)
		{
			Items.Pop();
			bAssigned = false;
		}
	});
	return bAssigned ? Index : INDEX_NONE;
}

FName FindFactReference(const FNexusUtilityOption& Option, int32 Id)
{
	if (Option.PersonalityFactId == Id)
	{
		return GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, PersonalityFactId);
	}
	if (Option.Considerations.ContainsByPredicate([Id](const FNexusUtilityConsideration& Entry) { return Entry.FactId == Id; }))
	{
		return GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Considerations);
	}
	if (Option.GateClauses.ContainsByPredicate([Id](const FNexusUtilityGateClause& Entry) { return Entry.FactId == Id; }))
	{
		return GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, GateClauses);
	}
	return NAME_None;
}

const FNexusUtilityDecisionFixture* FindReferencingFixture(const UNexusUtilityFixtureSet* Set, EKind Kind, int32 Id)
{
	if (!Set || Id <= 0)
	{
		return nullptr;
	}
	for (const FNexusUtilityDecisionFixture& Fixture : Set->Fixtures)
	{
		if (Kind == EKind::Fact)
		{
			const auto Matches = [Id](const FNexusUtilityFixtureFact& Fact) { return Fact.Id == Id; };
			if (Fixture.Facts.ContainsByPredicate(Matches) || Fixture.Targets.ContainsByPredicate([&Matches](const FNexusUtilityFixtureTarget& Target)
			{
				return Target.Facts.ContainsByPredicate(Matches);
			}))
			{
				return &Fixture;
			}
		}
		if (Kind == EKind::Option)
		{
			if (Fixture.ExpectedWinner.OptionId == Id || Fixture.Current.OptionId == Id
				|| Fixture.ExpectedOrder.ContainsByPredicate([Id](const FNexusUtilityFixtureChoice& Choice) { return Choice.OptionId == Id; })
				|| Fixture.Cooldowns.ContainsByPredicate([Id](const FNexusUtilityFixtureCooldown& Cooldown) { return Cooldown.OptionId == Id; }))
			{
				return &Fixture;
			}
		}
	}
	return nullptr;
}
}

int32 FUtilityAssetToolkit::AppendProfileEntry(EKind Kind, const TSharedPtr<IPropertyHandle>& Reference)
{
	UNexusUtilityProfile* Asset = Profile.Get();
	if (!Asset || (Reference && (!Reference->IsValidHandle() || Reference->IsEditConst())))
	{
		return INDEX_NONE;
	}

	const TGuardValue<bool> AuthoringEdit(bCreatingReference, true);
	switch (Kind)
	{
	case EKind::Fact:
	{
		const bool bPersonality = Reference && Reference->GetProperty()
			&& Reference->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, PersonalityFactId);
		return AppendEntry(*Asset, Asset->Facts, FUtilityProfileLimits::MaxFacts,
			GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts), LOCTEXT("AddFact", "Add Utility Fact"), Reference,
			[bPersonality](FNexusUtilityFact& Fact, int32 Id)
			{
				Fact.Name = FName(*FString::Printf(TEXT("Fact %d"), Id));
				if (bPersonality)
				{
					Fact.Source = ENexusUtilityFactSource::Personality;
				}
			});
	}
	case EKind::Bucket:
		return AppendEntry(*Asset, Asset->Buckets, FUtilityProfileLimits::MaxBuckets,
			GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets), LOCTEXT("AddBucket", "Add Utility Bucket"), Reference,
			[Asset](FNexusUtilityBucket& Bucket, int32 Id)
			{
				Bucket.Name = FName(*FString::Printf(TEXT("Bucket %d"), Id));
				while (Asset->Buckets.ContainsByPredicate([&Bucket](const FNexusUtilityBucket& Entry)
				{
					return &Entry != &Bucket && Entry.Rank == Bucket.Rank;
				}))
				{
					++Bucket.Rank;
				}
			});
	case EKind::Option:
		return AppendEntry(*Asset, Asset->Options, FUtilityProfileLimits::MaxOptions,
			GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options), LOCTEXT("AddOption", "Add Utility Option"), Reference,
			[Asset](FNexusUtilityOption& Option, int32 Id)
			{
				Option.Name = FName(*FString::Printf(TEXT("Option %d"), Id));
				Option.HfsmStateId = Id;
				if (Asset->Buckets.Num() == 1)
				{
					Option.BucketId = Asset->Buckets[0].Id;
				}
			});
	default:
		return INDEX_NONE;
	}
}

FText FUtilityEditorFallback::DescribeIssue(const UNexusUtilityProfile& Asset)
{
	const FNexusUtilityOption* Option = Asset.Options.FindByPredicate([Id = Asset.FallbackOptionId](const FNexusUtilityOption& Candidate)
	{
		return Id > 0 && Candidate.Id == Id;
	});
	if (!Option)
	{
		return LOCTEXT("ChooseFallback", "Choose a fallback option or click Create fallback to set one up.");
	}
	const FNexusUtilityBucket* Bucket = Asset.Buckets.FindByPredicate([Id = Option->BucketId](const FNexusUtilityBucket& Candidate)
	{
		return Id > 0 && Candidate.Id == Id;
	});
	if (!Bucket || Asset.Options.ContainsByPredicate([Option](const FNexusUtilityOption& Other)
	{
		return &Other != Option && Other.BucketId == Option->BucketId;
	}))
	{
		return LOCTEXT("FallbackNeedsOwnBucket", "Put the fallback option in a bucket by itself.");
	}
	if (Asset.Buckets.ContainsByPredicate([Bucket](const FNexusUtilityBucket& Other)
	{
		return &Other != Bucket && Other.Rank <= Bucket->Rank;
	}))
	{
		return LOCTEXT("FallbackLowestPriority", "Give the fallback bucket a smaller priority rank than every other bucket.");
	}
	if (Bucket->ActivationThreshold != 0.0)
	{
		return LOCTEXT("FallbackThreshold", "Set the fallback bucket's Activation threshold to 0 so it can always qualify.");
	}
	if (Option->EnterGate != ENexusUtilityGateMode::Always || !Option->GateClauses.IsEmpty() || !Option->Considerations.IsEmpty())
	{
		return LOCTEXT("FallbackEntryRule", "Set the fallback Entry rule to Always and remove its conditions and considerations.");
	}
	if (Option->Target != ENexusUtilityTargetBinding::None || Option->PersonalityFactId != 0 || Option->CooldownTicks != 0)
	{
		return LOCTEXT("FallbackDependencies", "Clear the fallback option's target and personality fact, and set its cooldown to 0.");
	}
	if (!(Option->Weight > 0.0F))
	{
		return LOCTEXT("FallbackWeight", "Give the fallback option a positive weight.");
	}
	return FText::GetEmpty();
}

FText FUtilityEditorFallback::CreateAndAssign(UNexusUtilityProfile& Asset)
{
	if (DescribeIssue(Asset).IsEmpty())
	{
		return LOCTEXT("FallbackAlreadyReady", "This profile already has a fallback option that is ready to use.");
	}
	if (Asset.Buckets.Num() >= FUtilityProfileLimits::MaxBuckets || Asset.Options.Num() >= FUtilityProfileLimits::MaxOptions)
	{
		return LOCTEXT("FallbackCapacity", "Create fallback needs one free bucket and one free option. Remove an unused entry or choose an existing fallback.");
	}

	TSet<int32> Ranks;
	for (const FNexusUtilityBucket& Bucket : Asset.Buckets)
	{
		if (Bucket.Rank < 0 || Ranks.Contains(Bucket.Rank))
		{
			return LOCTEXT("FallbackInvalidRanks", "Give existing buckets unique, nonnegative priority ranks before creating a fallback.");
		}
		Ranks.Add(Bucket.Rank);
	}
	int32 FirstUnusedRank = 0;
	while (Ranks.Contains(FirstUnusedRank))
	{
		++FirstUnusedRank;
	}

	FNexusUtilityBucket Bucket;
	Bucket.Id = NextId(Asset.Buckets);
	Bucket.Name = FName(*FString::Printf(TEXT("Fallback Bucket %d"), Bucket.Id));
	FNexusUtilityOption Option;
	Option.Id = NextId(Asset.Options);
	Option.Name = FName(*FString::Printf(TEXT("Fallback Option %d"), Option.Id));
	Option.BucketId = Bucket.Id;
	Option.HfsmStateId = NextId(Asset.Options, &FNexusUtilityOption::HfsmStateId);

	const FScopedTransaction Transaction(LOCTEXT("CreateFallbackTransaction", "Create Utility Fallback"));
	Asset.Modify();
	Asset.PreEditChange(nullptr);
	// Shift the occupied run from zero toward the first gap, preserving every bucket's priority order.
	for (FNexusUtilityBucket& Existing : Asset.Buckets)
	{
		if (Existing.Rank < FirstUnusedRank)
		{
			++Existing.Rank;
		}
	}
	Asset.Buckets.Add(MoveTemp(Bucket));
	Asset.FallbackOptionId = Option.Id;
	Asset.Options.Add(MoveTemp(Option));
	FPropertyChangedEvent Event(nullptr, EPropertyChangeType::ValueSet);
	Asset.PostEditChangeProperty(Event);
	Asset.MarkPackageDirty();
	return FText::GetEmpty();
}

FReply FUtilityAssetToolkit::CreateFallback()
{
	if (UNexusUtilityProfile* Asset = Profile.Get())
	{
		const TGuardValue<bool> Guard(bCreatingReference, true);
		FallbackCreationNotice = FUtilityEditorFallback::CreateAndAssign(*Asset);
		if (!FallbackCreationNotice.IsEmpty())
		{
			SetStatus(FallbackCreationNotice, EStatusTone::Warning);
			return FReply::Handled();
		}
		InvalidateAuthoring();
		RequestAuthoringForm(TEXT("FallbackOptionId"));
		SetStatus(LOCTEXT("FallbackCreated", "Created and assigned a fallback. Undo restores the previous assignment and priorities."), EStatusTone::Success);
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::AddProfileEntry(EKind Kind)
{
	const int32 NewIndex = AppendProfileEntry(Kind);
	if (NewIndex == INDEX_NONE)
	{
		SetStatus(LOCTEXT("EntryLimit", "Cannot add another item. Check the profile and this group’s item limit."), EStatusTone::Warning);
		return FReply::Handled();
	}

	InvalidateAuthoring(Kind);
	if (const FNavigationItem* Found = NavigationItems.FindByPredicate([Kind, NewIndex](const FNavigationItem& Entry)
	{
		return Entry->Kind == Kind && Entry->Index == NewIndex;
	}))
	{
		const FNavigationItem Added = *Found;
		RevealNavigationItem(Added, TEXT("Name"));
		SetStatus(FText::Format(LOCTEXT("Added", "Added {0}. Enter a name in Details."), Added->Label), EStatusTone::Success);
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::CreateReferenceItem(EKind Kind, TSharedRef<IPropertyHandle> Handle)
{
	const FName Field = Handle->GetProperty() ? Handle->GetProperty()->GetFName() : NAME_None;
	if (AppendProfileEntry(Kind, Handle) == INDEX_NONE)
	{
		SetStatus(LOCTEXT("CouldNotAssign", "Could not create and assign the reference. Check the item limit and whether this field is editable."),
			EStatusTone::Warning);
		return FReply::Handled();
	}
	InvalidateAuthoring(Kind);
	RequestAuthoringForm(Field);
	SetStatus(LOCTEXT("Assigned", "Created and assigned the reference. You can undo both changes together."), EStatusTone::Success);
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::RemoveSelectedProfileEntry()
{
	UNexusUtilityProfile* Asset = Profile.Get();
	if (!Asset || !Navigation || Navigation->Index == INDEX_NONE)
	{
		return FReply::Handled();
	}
	const EKind Kind = Navigation->Kind;
	const int32 Index = Navigation->Index;
	const int32 Id = Navigation->Id;
	const FText Name = Navigation->Label;

	if (const FNexusUtilityDecisionFixture* Fixture = FindReferencingFixture(FixtureSet.Get(), Kind, Id))
	{
		const FText FixtureName = Fixture->Name.IsNone() ? FText::AsNumber(Fixture->Id) : FText::FromName(Fixture->Name);
		SetStatus(FText::Format(LOCTEXT("ReferencedByFixture", "Fixture {0} uses {1}. Update the fixture before deleting it."),
			FixtureName, Name), EStatusTone::Warning);
		bStatusTargetsFixtureSet = true;
		return FReply::Handled();
	}
	if (Id > 0 && (Kind == EKind::Fact || Kind == EKind::Bucket))
	{
		for (int32 OptionIndex = 0; OptionIndex < Asset->Options.Num(); ++OptionIndex)
		{
			const FNexusUtilityOption& Option = Asset->Options[OptionIndex];
			const FName Field = Kind == EKind::Fact ? FindFactReference(Option, Id)
				: Option.BucketId == Id ? GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, BucketId) : NAME_None;
			if (Field.IsNone())
			{
				continue;
			}
			const FText OptionName = Option.Name.IsNone() ? FText::AsNumber(Option.Id) : FText::FromName(Option.Name);
			SetStatus(FText::Format(LOCTEXT("ReferencedByOption", "Option {0} uses {1}. Update its reference before deleting."),
				OptionName, Name), EStatusTone::Warning);
			if (const FNavigationItem* Target = NavigationItems.FindByPredicate([OptionIndex](const FNavigationItem& Entry)
			{
				return Entry->Kind == EKind::Option && Entry->Index == OptionIndex;
			}))
			{
				StatusTarget = *Target;
				StatusTargetField = Field;
			}
			return FReply::Handled();
		}
	}

	switch (Kind)
	{
	case EKind::Fact:
		if (!Asset->Facts.IsValidIndex(Index))
		{
			return FReply::Handled();
		}
		ChangeEntries(*Asset, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts),
			LOCTEXT("DeleteFact", "Delete Utility Fact"), EPropertyChangeType::ArrayRemove, [Asset, Index] { Asset->Facts.RemoveAt(Index); });
		break;
	case EKind::Bucket:
		if (!Asset->Buckets.IsValidIndex(Index))
		{
			return FReply::Handled();
		}
		ChangeEntries(*Asset, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets),
			LOCTEXT("DeleteBucket", "Delete Utility Bucket"), EPropertyChangeType::ArrayRemove, [Asset, Index] { Asset->Buckets.RemoveAt(Index); });
		break;
	case EKind::Option:
		if (!Asset->Options.IsValidIndex(Index))
		{
			return FReply::Handled();
		}
		if (Id > 0 && Asset->FallbackOptionId == Id)
		{
			SetStatus(LOCTEXT("ReferencedOption", "Choose another fallback option before deleting this option."), EStatusTone::Warning);
			if (const FNavigationItem* Settings = NavigationItems.FindByPredicate([](const FNavigationItem& Entry)
			{
				return Entry->Kind == EKind::Profile;
			}))
			{
				StatusTarget = *Settings;
				StatusTargetField = GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, FallbackOptionId);
			}
			return FReply::Handled();
		}
		ChangeEntries(*Asset, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options),
			LOCTEXT("DeleteOption", "Delete Utility Option"), EPropertyChangeType::ArrayRemove, [Asset, Index] { Asset->Options.RemoveAt(Index); });
		break;
	default:
		return FReply::Handled();
	}

	InvalidateAuthoring(Kind);
	FNavigationItem Neighbour;
	for (const FNavigationCategory& Category : NavigationCategories)
	{
		for (const FNavigationItem& Row : Category.VisibleItems)
		{
			if (Row->Kind != Kind)
			{
				continue;
			}
			Neighbour = Row;
			if (Row->Index >= Index)
			{
				break;
			}
		}
	}
	if (Neighbour)
	{
		RevealNavigationItem(Neighbour);
	}
	RequestAuthoringForm();
	SetStatus(FText::Format(LOCTEXT("Deleted", "Deleted {0}. Use Undo to restore it."), Name), EStatusTone::Success);
	PlayNavigationFeedback(Kind);
	return FReply::Handled();
}
}
#undef LOCTEXT_NAMESPACE