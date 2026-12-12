#include "UtilityAssetToolkit.h"
#include "SUtilityCookedCurve.h"
#include "Utility/NexusUtilityProfile.h"
#include "AssetRegistry/AssetData.h"
#include "IDetailsView.h"
#include "PropertyPath.h"
#include "Widgets/Text/STextBlock.h"

namespace Nexus::Utility
{
void FUtilityAssetToolkit::RebuildNavigation()
{
	NavigationItems.Reset();
	Navigation.Reset();
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		const int32 Buckets = FMath::Min(Asset->Buckets.Num(), static_cast<int32>(FUtilityProfileLimits::MaxBuckets));
		for (int32 Index = 0; Index < Buckets; ++Index)
		{
			const FNexusUtilityBucket& Bucket = Asset->Buckets[Index];
			NavigationItems.Add(MakeShared<FUtilityEditorNavigationItem>(Index, Bucket.Id, false,
				FText::Format(NSLOCTEXT("NexusUtility", "BucketNav", "Bucket {0} · {1}"), FText::AsNumber(Bucket.Id), FText::FromName(Bucket.Name))));
		}
		const int32 Options = FMath::Min(Asset->Options.Num(), static_cast<int32>(FUtilityProfileLimits::MaxOptions));
		for (int32 Index = 0; Index < Options; ++Index)
		{
			const FNexusUtilityOption& Option = Asset->Options[Index];
			NavigationItems.Add(MakeShared<FUtilityEditorNavigationItem>(Index, Option.Id, true,
				FText::Format(NSLOCTEXT("NexusUtility", "OptionNav", "Option {0} · {1}"), FText::AsNumber(Option.Id), FText::FromName(Option.Name))));
		}
	}
	if (NavigationCombo)
	{
		NavigationCombo->ClearSelection();
		NavigationCombo->RefreshOptions();
	}
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeNavigationEntry(FNavigationItem Item)
{
	return SNew(STextBlock).Text(Item ? Item->Label : FText::GetEmpty());
}

FText FUtilityAssetToolkit::GetNavigationText() const
{
	return Navigation ? Navigation->Label : NSLOCTEXT("NexusUtility", "PickBucketOption", "Jump to a bucket or option");
}

void FUtilityAssetToolkit::Navigate(FNavigationItem Item, ESelectInfo::Type)
{
	Navigation = MoveTemp(Item);
	if (Navigation && AuthoringDetails)
	{
		const FName PropertyName = Navigation->bIsOption ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options)
			: GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets);
		if (FArrayProperty* Property = FindFProperty<FArrayProperty>(UNexusUtilityProfile::StaticClass(), PropertyName))
		{
			const TSharedRef<FPropertyPath> Root = FPropertyPath::CreateEmpty()->ExtendPath(FPropertyInfo(Property));
			const TSharedRef<FPropertyPath> Entry = Root->ExtendPath(FPropertyInfo(Property->Inner, Navigation->Index));
			AuthoringDetails->ScrollPropertyIntoView(*Root, true);
			AuthoringDetails->ScrollPropertyIntoView(*Entry, true);
			AuthoringDetails->HighlightProperty(*Entry);
		}
	}
	RefreshCurve();
}

void FUtilityAssetToolkit::RefreshCurve()
{
	if (!Curves)
	{
		return;
	}
	Curves->ClearChildren();
	if (!Cooked || !Navigation || !Navigation->bIsOption || Navigation->Id <= 0)
	{
		return;
	}
	const FUtilityProfileOption* Option = Cooked->GetCooked().FindOption(static_cast<FUtilityOptionId>(Navigation->Id));
	if (!Option || Option->ConsiderationCount == 0)
	{
		Curves->AddSlot().AutoHeight()[SNew(STextBlock).Text(NSLOCTEXT("NexusUtility", "NoCookedCurve", "No cooked considerations for this option."))];
		return;
	}
	for (const FUtilityProfileConsideration& Spec : std::span{Option->Considerations}.first(Option->ConsiderationCount))
	{
		Curves->AddSlot().AutoHeight().Padding(2.0F, 2.0F)
		[
			SNew(STextBlock).Text(FText::Format(NSLOCTEXT("NexusUtility", "CookedCurve", "Fact {0} · {1} to {2} · {3} cooked samples"),
				FText::AsNumber(Spec.FactId), FText::AsNumber(Spec.Minimum), FText::AsNumber(Spec.Maximum),
				FText::AsNumber(Spec.Samples.size())))
		];
		Curves->AddSlot().AutoHeight()[SNew(SUtilityCookedCurve, Spec)];
	}
}

void FUtilityAssetToolkit::RebuildFixtures()
{
	FixtureItems.Reset();
	FixtureIndex = INDEX_NONE;
	if (const UNexusUtilityFixtureSet* Set = FixtureSet.Get())
	{
		const int32 Count = FMath::Min(Set->Fixtures.Num(), FUtilityFixtureRunner::MaxFixtures);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FixtureItems.Add(MakeShared<int32>(Index));
		}
		if (Count > 0)
		{
			FixtureIndex = 0;
		}
	}
	if (FixtureCombo)
	{
		FixtureCombo->ClearSelection();
		FixtureCombo->RefreshOptions();
	}
}

FString FUtilityAssetToolkit::GetFixtureSetPath() const
{
	return FixtureSet.IsValid() ? FSoftObjectPath(FixtureSet.Get()).ToString() : FString{};
}

void FUtilityAssetToolkit::SelectFixtureSet(const FAssetData& Asset)
{
	UNexusUtilityFixtureSet* Set = Cast<UNexusUtilityFixtureSet>(Asset.GetAsset());
	if (IsValid(Set) && (!Profile.IsValid() || Set->Profile.LoadSynchronous() != Profile.Get()))
	{
		Status = NSLOCTEXT("NexusUtility", "WrongFixtureProfile", "This fixture set references another profile. Use its Utility editor.");
		return;
	}
	if (UNexusUtilityFixtureSet* Previous = FixtureSet.Get())
	{
		RemoveEditingObject(Previous);
	}
	FixtureSet = Set;
	if (IsValid(Set))
	{
		AddEditingObject(Set);
	}
	if (FixtureDetails)
	{
		FixtureDetails->SetObject(Set);
	}
	Proposal = {};
	RebuildFixtures();
}

const FNexusUtilityDecisionFixture* FUtilityAssetToolkit::GetFixture() const
{
	const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
	return Set && Set->Fixtures.IsValidIndex(FixtureIndex) ? &Set->Fixtures[FixtureIndex] : nullptr;
}

void FUtilityAssetToolkit::SelectFixture(FFixtureItem Item, ESelectInfo::Type)
{
	if (Item)
	{
		FixtureIndex = *Item;
	}
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeFixtureEntry(FFixtureItem Item) const
{
	const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
	const FNexusUtilityDecisionFixture* Fixture = Item && Set && Set->Fixtures.IsValidIndex(*Item) ? &Set->Fixtures[*Item] : nullptr;
	return SNew(STextBlock).Text(Fixture ? FText::Format(NSLOCTEXT("NexusUtility", "FixtureEntry", "Fixture {0} · {1}"),
		FText::AsNumber(Fixture->Id), FText::FromName(Fixture->Name)) : FText::GetEmpty());
}

FText FUtilityAssetToolkit::GetFixtureText() const
{
	const FNexusUtilityDecisionFixture* Fixture = GetFixture();
	return Fixture ? FText::Format(NSLOCTEXT("NexusUtility", "FixtureSelection", "Fixture {0} · {1}"),
		FText::AsNumber(Fixture->Id), FText::FromName(Fixture->Name)) : NSLOCTEXT("NexusUtility", "NoFixtureSelected", "Select a fixture");
}
}
