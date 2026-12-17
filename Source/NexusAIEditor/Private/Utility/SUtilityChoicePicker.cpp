#include "SUtilityChoicePicker.h"

#include "UtilityEditorStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityChoicePicker"

namespace Nexus::Utility
{
namespace
{
constexpr float PickerRowHeight = 32.0F;
constexpr float PickerMaximumHeight = 260.0F;
constexpr float PickerMinimumWidth = 205.0F;
constexpr float PickerMaximumWidth = 380.0F;

class SUtilityPickerTrigger final : public SComboButton
{
public:
	virtual bool SupportsKeyboardFocus() const override
	{
		return true;
	}
};
}

void SUtilityChoicePicker::Construct(const FArguments& Arguments)
{
	CurrentValue = Arguments._CurrentValue;
	UnsetValue = Arguments._UnsetValue;
	Placeholder = Arguments._Placeholder;
	EmptyMessage = Arguments._EmptyMessage;
	ActionText = Arguments._ActionText;
	IsEditable = Arguments._IsEditable;
	OnGatherChoices = Arguments._OnGatherChoices;
	OnChosen = Arguments._OnChosen;
	OnAction = Arguments._OnAction;
	RefreshChoices();

	ChildSlot
	[
		SAssignNew(Trigger, SUtilityPickerTrigger)
		.ButtonStyle(FUtilityEditorStyle::Button())
		.HasDownArrow(false)
		.ContentPadding(FMargin(9.0F, 5.0F))
		.HAlign(HAlign_Fill)
		.IsEnabled(IsEditable)
		.OnGetMenuContent(this, &SUtilityChoicePicker::MakeMenu)
		.OnComboBoxOpened(this, &SUtilityChoicePicker::FocusMenu)
		.ButtonContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(this, &SUtilityChoicePicker::GetTriggerText)
				.ColorAndOpacity(this, &SUtilityChoicePicker::GetTriggerColor)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0F, 0.0F, 0.0F, 0.0F)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush(TEXT("Icons.ChevronDown")))
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Accent")))
			]
		]
	];
}

bool SUtilityChoicePicker::SupportsKeyboardFocus() const
{
	return true;
}

FReply SUtilityChoicePicker::OnFocusReceived(const FGeometry&, const FFocusEvent& Event)
{
	return FReply::Handled().SetUserFocus(Trigger.ToSharedRef(), Event.GetCause());
}

void SUtilityChoicePicker::RefreshChoices()
{
	TArray<FUtilityPickerChoice> Gathered;
	OnGatherChoices.ExecuteIfBound(Gathered);

	Choices.Reset(Gathered.Num());
	ChoicesByValue.Reset();
	bHasAvailableChoices = false;
	bHasAssignableChoices = false;
	const TOptional<int64> Unset = UnsetValue.Get(TOptional<int64>());
	for (FUtilityPickerChoice& Choice : Gathered)
	{
		if (ChoicesByValue.Contains(Choice.Value))
		{
			continue;
		}
		FChoice Entry = MakeShared<FUtilityPickerChoice>(MoveTemp(Choice));
		const bool bAvailable = Entry->UnavailableReason.IsEmpty();
		bHasAvailableChoices |= bAvailable;
		bHasAssignableChoices |= bAvailable && (!Unset.IsSet() || Entry->Value != Unset.GetValue());
		ChoicesByValue.Add(Entry->Value, Entry);
		Choices.Add(MoveTemp(Entry));
	}

	bNeedsCurrentPresentation = true;
	if (ChoiceList && Trigger && Trigger->IsOpen())
	{
		ChoiceList->RequestListRefresh();
		FocusMenu();
	}
}

TSharedRef<SWidget> SUtilityChoicePicker::MakeMenu()
{
	ChoiceList.Reset();
	Action.Reset();
	RefreshChoices();

	const bool bShowAction = OnAction.IsBound() && !ActionText.Get(FText::GetEmpty()).IsEmpty();
	const FText EmptyText = EmptyMessage.Get(FText::GetEmpty());

	return SNew(SBox).MinDesiredWidth(PickerMinimumWidth).MaxDesiredWidth(PickerMaximumWidth)
	[
		SNew(SBorder)
		.BorderImage(FUtilityEditorStyle::Brush(TEXT("Panel")))
		.Padding(6.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox)
				.HeightOverride_Lambda([this] { return FOptionalSize{FMath::Min(Choices.Num() * PickerRowHeight, PickerMaximumHeight)}; })
				.Visibility_Lambda([this] { return Choices.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
				[
					SAssignNew(ChoiceList, SListView<FChoice>)
					.ListItemsSource(&Choices)
					.SelectionMode(ESelectionMode::Single)
					.OnGenerateRow(this, &SUtilityChoicePicker::MakeChoiceRow)
					.OnMouseButtonClick(this, &SUtilityChoicePicker::HandleChoice)
					.OnIsSelectableOrNavigable_Lambda([](FChoice Choice)
					{
						return Choice && Choice->UnavailableReason.IsEmpty();
					})
					.OnKeyDownHandler(this, &SUtilityChoicePicker::HandleMenuKey)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(8.0F, 5.0F)
			[
				SNew(STextBlock)
				.Text(EmptyText)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
				.Visibility_Lambda([this, bHasEmptyText = !EmptyText.IsEmpty()]
				{
					return !bHasAssignableChoices && bHasEmptyText ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 4.0F, 0.0F, 0.0F)
			[
				SAssignNew(Action, SButton)
				.ButtonStyle(FUtilityEditorStyle::Button())
				.Text(ActionText.Get(FText::GetEmpty()))
				.Visibility(bShowAction ? EVisibility::Visible : EVisibility::Collapsed)
				.OnClicked(this, &SUtilityChoicePicker::HandleAction)
			]
		]
	];
}

TSharedRef<ITableRow> SUtilityChoicePicker::MakeChoiceRow(FChoice Choice, const TSharedRef<STableViewBase>& Owner) const
{
	const bool bAvailable = Choice->UnavailableReason.IsEmpty();
	const TOptional<int64> Value = CurrentValue.Get(TOptional<int64>());
	const bool bSelected = Value.IsSet() && Value.GetValue() == Choice->Value;
	const FText ToolTip = bAvailable
		? (Choice->ToolTip.IsEmpty() ? Choice->Label : Choice->ToolTip)
		: Choice->UnavailableReason;
	return SNew(STableRow<FChoice>, Owner)
		.Style(FUtilityEditorStyle::Row())
		.Padding(FMargin(8.0F, 3.0F))
		.ToolTipText(ToolTip)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Text(Choice->Label)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.ColorAndOpacity(FUtilityEditorStyle::Color(bAvailable ? TEXT("Text") : TEXT("Muted")))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Text(Choice->UnavailableReason)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
					.Visibility(bAvailable ? EVisibility::Collapsed : EVisibility::Visible)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0F, 0.0F, 0.0F, 0.0F)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush(TEXT("Icons.Check")))
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Accent")))
				.Visibility(bSelected ? EVisibility::Visible : EVisibility::Hidden)
			]
		];
}

void SUtilityChoicePicker::UpdateCurrentPresentation() const
{
	const TOptional<int64> Value = CurrentValue.Get(TOptional<int64>());
	if (!bNeedsCurrentPresentation && PresentedValue == Value)
	{
		return;
	}
	PresentedValue = Value;
	bNeedsCurrentPresentation = false;
	bUnavailableValue = false;
	if (Value)
	{
		if (const FChoice* Choice = ChoicesByValue.Find(Value.GetValue()))
		{
			PresentedText = (*Choice)->Label;
			bUnavailableValue = !(*Choice)->UnavailableReason.IsEmpty();
			return;
		}
		if (UnsetValue.Get(TOptional<int64>()) != Value)
		{
			bUnavailableValue = true;
			PresentedText = FText::Format(LOCTEXT("MissingChoice", "Unavailable selection · #{0}"), FText::AsNumber(Value.GetValue()));
			return;
		}
	}
	PresentedText = Placeholder.Get(LOCTEXT("ChooseValue", "Choose a value"));
}

FText SUtilityChoicePicker::GetTriggerText() const
{
	UpdateCurrentPresentation();
	return PresentedText;
}

FSlateColor SUtilityChoicePicker::GetTriggerColor() const
{
	UpdateCurrentPresentation();
	return FUtilityEditorStyle::Color(bUnavailableValue ? TEXT("Warning") : TEXT("Text"));
}

void SUtilityChoicePicker::FocusMenu()
{
	if (ChoiceList && bHasAvailableChoices)
	{
		const TOptional<int64> Value = CurrentValue.Get(TOptional<int64>());
		const FChoice* Choice = Value ? ChoicesByValue.Find(Value.GetValue()) : nullptr;
		if (!Choice || !(*Choice)->UnavailableReason.IsEmpty())
		{
			Choice = Choices.FindByPredicate([](const FChoice& Candidate) { return Candidate->UnavailableReason.IsEmpty(); });
		}
		if (Choice)
		{
			ChoiceList->SetSelection(*Choice);
			ChoiceList->RequestScrollIntoView(*Choice);
		}
		Trigger->SetMenuContentWidgetToFocus(ChoiceList);
	}
	else if (Action && OnAction.IsBound() && !ActionText.Get(FText::GetEmpty()).IsEmpty())
	{
		Trigger->SetMenuContentWidgetToFocus(Action);
	}
}

void SUtilityChoicePicker::CloseMenu()
{
	if (Trigger)
	{
		Trigger->SetIsOpen(false);
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetKeyboardFocus(Trigger, EFocusCause::SetDirectly);
		}
	}
}

void SUtilityChoicePicker::HandleChoice(FChoice Choice)
{
	if (Choice && Choice->UnavailableReason.IsEmpty() && IsEditable.Get(true))
	{
		const int64 Value = Choice->Value;
		CloseMenu();
		bNeedsCurrentPresentation = true;
		OnChosen.ExecuteIfBound(Value);
	}
}

FReply SUtilityChoicePicker::HandleMenuKey(const FGeometry&, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape)
	{
		CloseMenu();
		return FReply::Handled();
	}
	if (ChoiceList && Event.GetKey() == EKeys::Enter)
	{
		TArray<FChoice> Selected;
		ChoiceList->GetSelectedItems(Selected);
		if (Selected.Num() == 1)
		{
			HandleChoice(Selected[0]);
		}
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SUtilityChoicePicker::HandleAction()
{
	if (IsEditable.Get(true))
	{
		CloseMenu();
		OnAction.ExecuteIfBound();
	}
	return FReply::Handled();
}
}
#undef LOCTEXT_NAMESPACE
