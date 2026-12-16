#include "UtilityAssetToolkit.h"
#include "SUtilityChoicePicker.h"
#include "SUtilityEditorFade.h"
#include "UtilityEditorStyle.h"
#include "Utility/NexusUtilityProfile.h"
#include "AssetRegistry/AssetData.h"
#include "IDetailsView.h"
#include "InputCoreTypes.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Styling/AppStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#include <type_traits>

#define LOCTEXT_NAMESPACE "NexusUtilityStructure"

namespace Nexus::Utility
{
namespace
{
using FItem = FUtilityEditorNavigationItem;
using EKind = EUtilityEditorItemKind;

constexpr EKind CategoryKinds[]{EKind::Fact, EKind::Bucket, EKind::Option};
constexpr float CategoryHeaderHeight = 38.0F;
constexpr float EntryHeight = 30.0F;
constexpr float DeleteWidth = 28.0F;

int32 CategoryIndex(EKind Kind)
{
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(CategoryKinds)); ++Index)
	{
		if (CategoryKinds[Index] == Kind)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FText CategoryTitle(EKind Kind)
{
	switch (Kind)
	{
	case EKind::Fact:
		return LOCTEXT("Facts", "Facts");
	case EKind::Bucket:
		return LOCTEXT("Buckets", "Buckets");
	default:
		return LOCTEXT("Options", "Options");
	}
}

FText CategoryHint(EKind Kind)
{
	switch (Kind)
	{
	case EKind::Fact:
		return LOCTEXT("FactsHint", "Inputs the profile reads");
	case EKind::Bucket:
		return LOCTEXT("BucketsHint", "Priority groups");
	default:
		return LOCTEXT("OptionsHint", "Choices the profile scores");
	}
}

template <typename ItemType>
void AddStructureGroup(TArray<TSharedPtr<FItem>>& Items, const TArray<TSharedPtr<FItem>>& Previous,
	const TArray<ItemType>& Authored, EKind Kind, bool bChanged)
{
	if (!bChanged)
	{
		for (const TSharedPtr<FItem>& Item : Previous)
		{
			if (Item->Kind == Kind)
			{
				Items.Add(Item);
			}
		}
		return;
	}

	TMap<int32, TSharedPtr<FItem>> ReusableIds;
	TMap<int32, TSharedPtr<FItem>> ReusableIndices;
	TSet<int32> DuplicateIds;
	for (const TSharedPtr<FItem>& Item : Previous)
	{
		if (Item->Kind != Kind)
		{
			continue;
		}
		if (Item->Index == INDEX_NONE)
		{
			Items.Add(Item);
			continue;
		}
		ReusableIndices.Add(Item->Index, Item);
		if (Item->Id > 0 && !DuplicateIds.Contains(Item->Id))
		{
			if (ReusableIds.Remove(Item->Id) > 0)
			{
				DuplicateIds.Add(Item->Id);
			}
			else
			{
				ReusableIds.Add(Item->Id, Item);
			}
		}
	}
	if (Items.IsEmpty() || Items.Last()->Kind != Kind)
	{
		Items.Add(MakeShared<FItem>(Kind, INDEX_NONE, 0, NAME_None, CategoryTitle(Kind), CategoryHint(Kind)));
	}

	TSet<int32> AuthoredIds;
	for (const ItemType& Item : Authored)
	{
		if (Item.Id > 0)
		{
			if (AuthoredIds.Contains(Item.Id))
			{
				DuplicateIds.Add(Item.Id);
			}
			AuthoredIds.Add(Item.Id);
		}
	}

	for (int32 Index = 0; Index < Authored.Num(); ++Index)
	{
		const ItemType& Data = Authored[Index];
		const FText Label = Data.Name.IsNone()
			? FText::Format(LOCTEXT("Unnamed", "Untitled · {0}"), FText::AsNumber(Index + 1))
			: FText::FromName(Data.Name);
		FText Meta;
		if constexpr (std::is_same_v<ItemType, FNexusUtilityFact>)
		{
			Meta = Data.Type == ENexusUtilityFactType::Bool ? LOCTEXT("Bool", "Bool") : LOCTEXT("Number", "Number");
		}
		else if constexpr (std::is_same_v<ItemType, FNexusUtilityBucket>)
		{
			Meta = FText::Format(LOCTEXT("Rank", "Rank {0}"), FText::AsNumber(Data.Rank));
		}

		const TSharedPtr<FItem>* Reused = Data.Id > 0 && !DuplicateIds.Contains(Data.Id)
			? ReusableIds.Find(Data.Id) : ReusableIndices.Find(Index);
		if (Reused && (*Reused)->Id == Data.Id && (*Reused)->Name == Data.Name
			&& (*Reused)->Label.EqualTo(Label) && (*Reused)->Meta.EqualTo(Meta))
		{
			// Stable identities let the virtualized list retain the existing styled row after array edits.
			(*Reused)->Index = Index;
			Items.Add(*Reused);
		}
		else
		{
			Items.Add(MakeShared<FItem>(Kind, Index, Data.Id, Data.Name, Label, FText::GetEmpty(), MoveTemp(Meta)));
		}
	}
}
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeProfileStructure()
{
	TSharedRef<SVerticalBox> Structure = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(10.0F, 10.0F, 10.0F, 6.0F)
		[
			SAssignNew(NavigationSearch, SSearchBox)
			.Style(FUtilityEditorStyle::Search())
			.HintText(LOCTEXT("FindAnItem", "Find an item…"))
			.InitialText(FText::FromString(NavigationFilter))
			.OnTextChanged(this, &FUtilityAssetToolkit::FilterNavigation)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(7.0F, 0.0F, 7.0F, 6.0F)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
			.Text(LOCTEXT("ProfileSettings", "Profile Settings"))
			.OnClicked_Lambda([this]
			{
				if (!NavigationItems.IsEmpty())
				{
					Navigate(NavigationItems[0], ESelectInfo::OnMouseClick);
				}
				return FReply::Handled();
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(9.0F, 0.0F, 9.0F, 6.0F)
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this] { return IsNavigationHiddenByFilter() ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(LOCTEXT("SelectionFiltered", "Selection hidden by search.")).AutoWrapText(true)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("ClearSearch", "Clear"))
				.OnClicked_Lambda([this]
				{
					NavigationSearch->SetText(FText::GetEmpty());
					return FReply::Handled();
				})
			]
		];

	for (const EKind Kind : CategoryKinds)
	{
		const int32 Group = CategoryIndex(Kind);
		FNavigationCategory& Category = NavigationCategories[Group];
		const FText Title = CategoryTitle(Kind);
		Structure->AddSlot().AutoHeight().Padding(7.0F, 0.0F, 7.0F, 3.0F)
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("CategoryHeader"))).Padding(3.0F)
			[
				SNew(SBox).MinDesiredHeight(CategoryHeaderHeight)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0F)
					[
						SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).ContentPadding(FMargin(7.0F, 4.0F))
						.ToolTipText(CategoryHint(Kind)).AccessibleText(Title)
						.OnClicked_Lambda([this, Group]
						{
							FNavigationCategory& Section = NavigationCategories[Group];
							Section.bExpanded = !Section.bExpanded;
							if (const TSharedPtr<SUtilityEditorFade> Fade = Section.Fade.Pin())
							{
								Fade->SetContentExpanded(Section.bExpanded && !Section.VisibleItems.IsEmpty(), true);
							}
							return FReply::Handled();
						})
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 6.0F, 0.0F)
							[
								SNew(STextBlock).Text_Lambda([this, Group]
								{
									return NavigationCategories[Group].bExpanded ? LOCTEXT("Expanded", "▾") : LOCTEXT("Collapsed", "▸");
								})
							]
							+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text_Lambda([this, Group] { return NavigationCategories[Group].CountText; })
								.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
							]
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0F, 0.0F, 0.0F, 0.0F)
					[
						SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("AddEntry", "+"))
						.ToolTipText(LOCTEXT("AddEntryTip", "Add an item to this group"))
						.AccessibleText(FText::Format(LOCTEXT("AddEntryAccessible", "Add to {0}"), Title))
						.OnClicked(this, &FUtilityAssetToolkit::AddProfileEntry, Kind)
					]
				]
			]
		];

		TSharedPtr<SUtilityEditorFade> Fade;
		Structure->AddSlot().FillHeight(1.0F).Padding(8.0F, 0.0F, 8.0F, 6.0F)
		[
			SAssignNew(Fade, SUtilityEditorFade)
			.MotionEnabled_Lambda([this] { return bUseUtilityMotion; })
			[
				SAssignNew(Category.List, SListView<FNavigationItem>)
				.ListItemsSource(&Category.VisibleItems)
				.SelectionMode(ESelectionMode::Single)
				.ClearSelectionOnClick(false)
				.EnableAnimatedScrolling(bUseUtilityMotion)
				.OnGenerateRow(this, &FUtilityAssetToolkit::MakeProfileRow)
				.OnSelectionChanged(this, &FUtilityAssetToolkit::Navigate)
				.OnKeyDownHandler(this, &FUtilityAssetToolkit::HandleNavigationKey, Kind)
			]
		];
		Category.Fade = Fade;
		Fade->SetContentExpanded(Category.bExpanded && !Category.VisibleItems.IsEmpty(), false);

		Structure->AddSlot().AutoHeight().Padding(12.0F, 3.0F, 12.0F, 9.0F)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			.Visibility_Lambda([this, Group]
			{
				const FNavigationCategory& Section = NavigationCategories[Group];
				return Section.bExpanded && Section.VisibleItems.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			.Text_Lambda([this, Group]
			{
				return NavigationCategories[Group].Total == 0 ? LOCTEXT("NoItems", "No items yet. Use + to add one.")
					: LOCTEXT("NoMatches", "No items match this search.");
			})
		];
	}

	RefreshNavigationFilter();
	return Structure;
}

TSharedRef<ITableRow> FUtilityAssetToolkit::MakeProfileRow(FNavigationItem Item, const TSharedRef<STableViewBase>& Owner)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_MakeProfileRow);
	return SNew(STableRow<FNavigationItem>, Owner).Style(FUtilityEditorStyle::Row()).Padding(FMargin(2.0F, 2.0F))
	[
		SNew(SBox).MinDesiredHeight(EntryHeight).VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center).Padding(10.0F, 0.0F, 5.0F, 0.0F)
			[
				SNew(STextBlock).Text(Item->Label).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ToolTipText(Item->Label)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 5.0F, 0.0F)
			[
				SNew(STextBlock).Text(Item->Meta)
				.Visibility(Item->Meta.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[
				SNew(STextBlock).Text(LOCTEXT("ValidationMark", "!"))
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Error")))
				.Visibility_Lambda([this, Item]
				{
					return ValidationDiagnostic.MatchesItem(Item->Kind, Item->Index)
						? EVisibility::HitTestInvisible : EVisibility::Hidden;
				})
				.ToolTipText_Lambda([this] { return ValidationDiagnostic.Message; })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[
				SNew(SBox).WidthOverride(DeleteWidth)
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::DangerButton()).ContentPadding(2.0F).IsFocusable(false)
					.Text(LOCTEXT("DeleteRow", "×")).ToolTipText(LOCTEXT("DeleteEntryTip", "Delete selected item"))
					.AccessibleText(FText::Format(LOCTEXT("DeleteEntryAccessible", "Delete {0}"), Item->Label))
					.Visibility_Lambda([this, Item] { return Navigation == Item ? EVisibility::Visible : EVisibility::Hidden; })
					.OnClicked(this, &FUtilityAssetToolkit::DeleteNavigationItem, Item)
				]
			]
		]
	];
}

void FUtilityAssetToolkit::RebuildNavigation(EKind ChangedKind)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_RebuildNavigation);
	const FNavigationItem PreviousSelection = Navigation;
	const int32 PreviousIndex = PreviousSelection ? PreviousSelection->Index : INDEX_NONE;
	const TArray<FNavigationItem> PreviousItems = MoveTemp(NavigationItems);
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		if (PreviousItems.IsEmpty())
		{
			ChangedKind = EKind::None;
			NavigationItems.Add(MakeShared<FItem>(EKind::Profile, INDEX_NONE, 0, NAME_None,
				LOCTEXT("ProfileSettings", "Profile Settings"), FText::GetEmpty()));
		}
		else
		{
			NavigationItems.Add(PreviousItems[0]);
		}
		AddStructureGroup(NavigationItems, PreviousItems, Asset->Facts, EKind::Fact,
			ChangedKind == EKind::None || ChangedKind == EKind::Fact);
		AddStructureGroup(NavigationItems, PreviousItems, Asset->Buckets, EKind::Bucket,
			ChangedKind == EKind::None || ChangedKind == EKind::Bucket);
		AddStructureGroup(NavigationItems, PreviousItems, Asset->Options, EKind::Option,
			ChangedKind == EKind::None || ChangedKind == EKind::Option);
	}
	else
	{
		ChangedKind = EKind::None;
	}

	if (PreviousSelection && !NavigationItems.Contains(PreviousSelection))
	{
		const FNavigationItem* Match = NavigationItems.FindByPredicate([&PreviousSelection, PreviousIndex](const FNavigationItem& Entry)
		{
			return Entry->Kind == PreviousSelection->Kind && Entry->Index == PreviousIndex
				&& Entry->Id == PreviousSelection->Id;
		});
		if (!Match && PreviousSelection->Id > 0)
		{
			Match = NavigationItems.FindByPredicate([&PreviousSelection](const FNavigationItem& Entry)
			{
				return Entry->Kind == PreviousSelection->Kind && Entry->Index != INDEX_NONE && Entry->Id == PreviousSelection->Id;
			});
		}
		if (!Match && PreviousIndex != INDEX_NONE)
		{
			Match = NavigationItems.FindByPredicate([&PreviousSelection, PreviousIndex](const FNavigationItem& Entry)
			{
				return Entry->Kind == PreviousSelection->Kind && Entry->Index == PreviousIndex && Entry->Name == PreviousSelection->Name;
			});
		}
		if (!Match)
		{
			Match = NavigationItems.FindByPredicate([&PreviousSelection](const FNavigationItem& Entry)
			{
				return Entry->Kind == PreviousSelection->Kind && Entry->Index == INDEX_NONE;
			});
		}
		Navigation = Match ? *Match : nullptr;
	}
	if (!Navigation && !NavigationItems.IsEmpty())
	{
		const FNavigationItem* FirstOption = NavigationItems.FindByPredicate([](const FNavigationItem& Entry) { return Entry->bIsOption; });
		Navigation = FirstOption ? *FirstOption : NavigationItems[0];
	}

	RefreshNavigationFilter(ChangedKind);
}

void FUtilityAssetToolkit::FilterNavigation(const FText& Search)
{
	const FString Filter = Search.ToString().TrimStartAndEnd();
	if (Filter == NavigationFilter)
	{
		return;
	}

	const bool bWasFiltering = !NavigationFilter.IsEmpty();
	if (!bWasFiltering)
	{
		for (FNavigationCategory& Category : NavigationCategories)
		{
			Category.UnfilteredScrollOffset = Category.List ? Category.List->GetScrollOffset() : 0.0F;
		}
	}
	NavigationFilter = Filter;
	RefreshNavigationFilter();
	if (bWasFiltering && NavigationFilter.IsEmpty())
	{
		for (const FNavigationCategory& Category : NavigationCategories)
		{
			if (Category.List)
			{
				Category.List->SetScrollOffset(Category.UnfilteredScrollOffset);
			}
		}
	}
}

void FUtilityAssetToolkit::RefreshNavigationFilter(EKind ChangedKind)
{
	for (const EKind Kind : CategoryKinds)
	{
		if (ChangedKind != EKind::None && ChangedKind != Kind)
		{
			continue;
		}

		FNavigationCategory& Category = NavigationCategories[CategoryIndex(Kind)];
		TArray<FNavigationItem> Visible;
		Category.Total = 0;
		for (const FNavigationItem& Item : NavigationItems)
		{
			if (Item->Kind == Kind && Item->Index != INDEX_NONE)
			{
				++Category.Total;
				if (NavigationFilter.IsEmpty() || Item->SearchText.Contains(NavigationFilter))
				{
					Visible.Add(Item);
				}
			}
		}

		Category.CountText = NavigationFilter.IsEmpty() ? FText::AsNumber(Category.Total)
			: FText::Format(LOCTEXT("MatchCount", "{0} / {1}"), FText::AsNumber(Visible.Num()), FText::AsNumber(Category.Total));
		if (Visible != Category.VisibleItems)
		{
			Category.VisibleItems = MoveTemp(Visible);
			if (const TSharedPtr<SUtilityEditorFade> Fade = Category.Fade.Pin())
			{
				Fade->SetContentExpanded(Category.bExpanded && !Category.VisibleItems.IsEmpty(), false);
			}
			if (Category.List)
			{
				Category.List->RequestListRefresh();
			}
		}
	}
	SynchronizeNavigationSelection();
}

void FUtilityAssetToolkit::SynchronizeNavigationSelection()
{
	for (const FNavigationCategory& Category : NavigationCategories)
	{
		if (!Category.List)
		{
			continue;
		}
		const FNavigationItem Desired = Navigation && Category.VisibleItems.Contains(Navigation) ? Navigation : nullptr;
		if (Desired && !Category.List->IsItemSelected(Desired))
		{
			Category.List->SetSelection(Desired, ESelectInfo::Direct);
		}
		else if (!Desired && Category.List->GetNumItemsSelected() != 0)
		{
			Category.List->ClearSelection();
		}
	}
}

bool FUtilityAssetToolkit::IsNavigationHiddenByFilter() const
{
	return !NavigationFilter.IsEmpty() && Navigation && Navigation->Index != INDEX_NONE
		&& !Navigation->SearchText.Contains(NavigationFilter);
}

FReply FUtilityAssetToolkit::HandleNavigationKey(const FGeometry&, const FKeyEvent& Event, EKind Kind)
{
	if (Event.GetKey() == EKeys::Delete && !Event.IsRepeat() && Navigation && Navigation->Kind == Kind)
	{
		const FNavigationCategory& Category = NavigationCategories[CategoryIndex(Kind)];
		if (Category.bExpanded && Category.List && Category.List->HasKeyboardFocus() && Category.List->IsItemSelected(Navigation))
		{
			return DeleteNavigationItem(Navigation);
		}
	}
	return FReply::Unhandled();
}

FReply FUtilityAssetToolkit::DeleteNavigationItem(FNavigationItem Item)
{
	if (Item && Navigation == Item && Item->Index != INDEX_NONE)
	{
		return RemoveSelectedProfileEntry();
	}
	return FReply::Handled();
}

void FUtilityAssetToolkit::PlayNavigationFeedback(EKind Kind)
{
	const int32 Group = CategoryIndex(Kind);
	if (Group != INDEX_NONE)
	{
		if (const TSharedPtr<SUtilityEditorFade> Fade = NavigationCategories[Group].Fade.Pin())
		{
			Fade->PlayFeedback();
		}
	}
}

void FUtilityAssetToolkit::SetNavigationMotionEnabled(bool bEnabled)
{
	for (const FNavigationCategory& Category : NavigationCategories)
	{
		if (!bEnabled)
		{
			if (const TSharedPtr<SUtilityEditorFade> Fade = Category.Fade.Pin())
			{
				Fade->FinishMotion();
			}
		}
		if (Category.List)
		{
			Category.List->SetIsScrollAnimationEnabled(bEnabled);
			if (!bEnabled)
			{
				Category.List->EndInertialScrolling(true);
			}
		}
	}
}

void FUtilityAssetToolkit::Navigate(FNavigationItem Item, ESelectInfo::Type SelectInfo)
{
	if (!Item || SelectInfo == ESelectInfo::Direct || Navigation == Item)
	{
		return;
	}
	Navigation = MoveTemp(Item);
	AuthoringFocus = NAME_None;
	SynchronizeNavigationSelection();
	ActivateAuthoringTab();
	RequestAuthoringForm();
}

void FUtilityAssetToolkit::ActivateAuthoringTab()
{
	if (const TSharedPtr<FTabManager> Manager = GetTabManager())
	{
		const TSharedPtr<SDockTab> Tab = Manager->FindExistingLiveTab(AuthoringTab);
		if (!Tab || !Tab->IsForeground())
		{
			Manager->TryInvokeTab(AuthoringTab);
		}
	}
}

void FUtilityAssetToolkit::RevealNavigationItem(FNavigationItem Item, FName FocusField)
{
	if (!Item)
	{
		return;
	}
	const bool bSameItem = Navigation == Item;
	Navigate(Item, ESelectInfo::OnNavigation);
	if (bSameItem)
	{
		ActivateAuthoringTab();
	}

	const int32 Group = CategoryIndex(Item->Kind);
	if (Group != INDEX_NONE && Item->Index != INDEX_NONE)
	{
		FNavigationCategory& Category = NavigationCategories[Group];
		Category.bExpanded = true;
		if (!Category.VisibleItems.Contains(Item))
		{
			if (NavigationSearch)
			{
				NavigationSearch->SetText(FText::GetEmpty());
			}
			FilterNavigation(FText::GetEmpty());
		}
		if (const TSharedPtr<SUtilityEditorFade> Fade = Category.Fade.Pin())
		{
			Fade->SetContentExpanded(!Category.VisibleItems.IsEmpty(), false);
		}
		SynchronizeNavigationSelection();
		if (Category.List)
		{
			Category.List->RequestScrollIntoView(Item);
		}
	}
	if (!FocusField.IsNone())
	{
		RequestAuthoringForm(FocusField);
	}
}

FReply FUtilityAssetToolkit::RevealPreviewOption(FUtilityOptionId Id)
{
	if (const FNavigationItem* Item = NavigationItems.FindByPredicate([Id](const FNavigationItem& Entry)
	{
		return Entry->bIsOption && Entry->Id > 0 && static_cast<FUtilityOptionId>(Entry->Id) == Id;
	}))
	{
		RevealNavigationItem(*Item);
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::JumpToValidationField()
{
	if (ValidationDiagnostic.ItemKind != EKind::None)
	{
		if (const FNavigationItem* Item = NavigationItems.FindByPredicate([&Diagnostic = ValidationDiagnostic](const FNavigationItem& Entry)
		{
			return Diagnostic.MatchesItem(Entry->Kind, Entry->Index);
		}))
		{
			RevealNavigationItem(*Item, ValidationDiagnostic.Property);
		}
	}
	return FReply::Handled();
}

void FUtilityAssetToolkit::RebuildFixtures()
{
	const int32 PreviousIndex = FixtureIndex;
	FixtureIndex = INDEX_NONE;
	if (const UNexusUtilityFixtureSet* Set = FixtureSet.Get())
	{
		for (int32 Index = 0; Index < Set->Fixtures.Num(); ++Index)
		{
			if (SelectedFixtureId > 0 && Set->Fixtures[Index].Id == SelectedFixtureId
				&& (FixtureIndex == INDEX_NONE || Index == PreviousIndex))
			{
				FixtureIndex = Index;
			}
		}
		if (FixtureIndex == INDEX_NONE && !Set->Fixtures.IsEmpty())
		{
			FixtureIndex = 0;
		}
	}
	const FNexusUtilityDecisionFixture* Fixture = GetFixture();
	SelectedFixtureId = Fixture ? Fixture->Id : 0;
	if (!Fixture)
	{
		bUseFixtureInput = false;
	}
	if (FixtureCombo)
	{
		FixtureCombo->RefreshChoices();
	}
}

FString FUtilityAssetToolkit::GetFixtureSetPath() const
{
	return FixtureSet.IsValid() ? FSoftObjectPath(FixtureSet.Get()).ToString() : FString{};
}

void FUtilityAssetToolkit::SelectFixtureSet(const FAssetData& Asset)
{
	UNexusUtilityFixtureSet* Set = Cast<UNexusUtilityFixtureSet>(Asset.GetAsset());
	if (IsValid(Set) && !Set->Profile.IsNull() && (!Profile.IsValid() || Set->Profile.LoadSynchronous() != Profile.Get()))
	{
		SetStatus(NSLOCTEXT("NexusUtility", "WrongFixtureProfile", "This fixture set references another profile. Use its Utility editor."), EStatusTone::Warning);
		return;
	}
	if (FixtureSet.Get() == Set)
	{
		return;
	}
	if (UNexusUtilityFixtureSet* Previous = FixtureSet.Get())
	{
		RemoveEditingObject(Previous);
	}
	FixtureSet = Set;
	bUseFixtureInput = false;
	FixtureIndex = INDEX_NONE;
	SelectedFixtureId = 0;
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
	InvalidatePreview();
	if (IsValid(Set) && Set->Profile.IsNull())
	{
		SetStatus(LOCTEXT("UnboundFixtureSet", "In the Fixture Set tab, assign this profile before previewing fixtures."), EStatusTone::Warning);
		GetTabManager()->TryInvokeTab(FixtureTab);
	}
	else if (IsValid(Set) && Set->Fixtures.IsEmpty())
	{
		SetStatus(LOCTEXT("EmptyFixtureSet", "In the Fixture Set tab, add a fixture with sample inputs."), EStatusTone::Warning);
		GetTabManager()->TryInvokeTab(FixtureTab);
	}
}

const FNexusUtilityDecisionFixture* FUtilityAssetToolkit::GetFixture() const
{
	const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
	return Set && Set->Fixtures.IsValidIndex(FixtureIndex) ? &Set->Fixtures[FixtureIndex] : nullptr;
}

void FUtilityAssetToolkit::SelectFixture(int32 Index)
{
	const bool bFixture = Index != INDEX_NONE;
	if (bFixture != bUseFixtureInput || (bFixture && Index != FixtureIndex))
	{
		bUseFixtureInput = bFixture;
		if (bFixture)
		{
			FixtureIndex = Index;
			const FNexusUtilityDecisionFixture* Fixture = GetFixture();
			SelectedFixtureId = Fixture ? Fixture->Id : 0;
		}
		InvalidatePreview();
	}
}
}

#undef LOCTEXT_NAMESPACE
