#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SButton;
class SComboButton;

namespace Nexus::Utility
{
struct FUtilityPickerChoice
{
	int64 Value = 0;
	FText Label;
	FText UnavailableReason;
	FText ToolTip;
};

DECLARE_DELEGATE_OneParam(FOnUtilityGatherChoices, TArray<FUtilityPickerChoice>&);
DECLARE_DELEGATE_OneParam(FOnUtilityPickerChosen, int64);

class SUtilityChoicePicker final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityChoicePicker)
		: _IsEditable(true)
	{
	}
		SLATE_ATTRIBUTE(TOptional<int64>, CurrentValue)
		SLATE_ATTRIBUTE(TOptional<int64>, UnsetValue)
		SLATE_ATTRIBUTE(FText, Placeholder)
		SLATE_ATTRIBUTE(FText, EmptyMessage)
		SLATE_ATTRIBUTE(FText, ActionText)
		SLATE_ATTRIBUTE(bool, IsEditable)
		SLATE_EVENT(FOnUtilityGatherChoices, OnGatherChoices)
		SLATE_EVENT(FOnUtilityPickerChosen, OnChosen)
		SLATE_EVENT(FSimpleDelegate, OnAction)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	void RefreshChoices();
	bool SupportsKeyboardFocus() const override;
	FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;

private:
	using FChoice = TSharedPtr<FUtilityPickerChoice>;

	[[nodiscard]] TSharedRef<SWidget> MakeMenu();
	[[nodiscard]] TSharedRef<ITableRow> MakeChoiceRow(FChoice Choice, const TSharedRef<STableViewBase>& Owner) const;
	[[nodiscard]] FText GetTriggerText() const;
	[[nodiscard]] FSlateColor GetTriggerColor() const;
	void HandleChoice(FChoice Choice);
	[[nodiscard]] FReply HandleMenuKey(const FGeometry& Geometry, const FKeyEvent& Event);
	[[nodiscard]] FReply HandleAction();
	void FocusMenu();
	void CloseMenu();
	void UpdateCurrentPresentation() const;

	TAttribute<TOptional<int64>> CurrentValue;
	TAttribute<TOptional<int64>> UnsetValue;
	TAttribute<FText> Placeholder;
	TAttribute<FText> EmptyMessage;
	TAttribute<FText> ActionText;
	TAttribute<bool> IsEditable;
	FOnUtilityGatherChoices OnGatherChoices;
	FOnUtilityPickerChosen OnChosen;
	FSimpleDelegate OnAction;
	TArray<FChoice> Choices;
	TMap<int64, FChoice> ChoicesByValue;
	TSharedPtr<SComboButton> Trigger;
	TSharedPtr<SListView<FChoice>> ChoiceList;
	TSharedPtr<SButton> Action;
	mutable TOptional<int64> PresentedValue;
	mutable FText PresentedText;
	mutable bool bNeedsCurrentPresentation = true;
	mutable bool bUnavailableValue = false;
	bool bHasAvailableChoices = false;
	bool bHasAssignableChoices = false;
};
}
