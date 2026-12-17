#pragma once

#include "Utility/SUtilityChoicePicker.h"
#include "Utility/UtilityEditorStyle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"

namespace Nexus::Spatial::Editor
{
using FStyle = Utility::FUtilityEditorStyle;
using FChoice = Utility::FUtilityPickerChoice;

inline FText Text(const TCHAR* Value) { return FText::FromString(Value); }
inline FText Text(const FString& Value) { return FText::FromString(Value); }

inline TSharedRef<STextBlock> Label(FText Value, bool bBold = false, FName Tone = TEXT("Text"))
{
	return SNew(STextBlock).Text(MoveTemp(Value))
		.Font(FAppStyle::GetFontStyle(bBold ? TEXT("NormalFontBold") : TEXT("NormalFont")))
		.ColorAndOpacity(FStyle::Color(Tone));
}

inline TSharedRef<STextBlock> Hint(FText Value)
{
	return SNew(STextBlock).Text(MoveTemp(Value)).AutoWrapText(true)
		.Font(FAppStyle::GetFontStyle(TEXT("SmallFont"))).ColorAndOpacity(FStyle::Color(TEXT("Muted")));
}

inline TSharedRef<SWidget> Button(FText Caption, FOnClicked Action, bool bPrimary = false, bool bDanger = false)
{
	return SNew(SButton).ButtonStyle(bDanger ? FStyle::DangerButton() : bPrimary ? FStyle::PrimaryButton() : FStyle::Button())
		.HAlign(HAlign_Center).Text(MoveTemp(Caption)).OnClicked(MoveTemp(Action));
}

inline TSharedRef<SWidget> Header(FText Title, const TSharedRef<SWidget>& Trailing = SNullWidget::NullWidget)
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(FMargin(10, 8))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(MoveTemp(Title), true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Trailing]
	];
}

inline TSharedRef<SWidget> Panel(FText Title, const TSharedRef<SWidget>& Content, const TSharedRef<SWidget>& Trailing = SNullWidget::NullWidget)
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Outline"))).Padding(1)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Header(MoveTemp(Title), Trailing)]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Panel"))).Padding(12)[Content]
		]
	];
}

inline TSharedRef<SWidget> Dock(FText Title, const TSharedRef<SWidget>& Content, const TSharedRef<SWidget>& Trailing = SNullWidget::NullWidget)
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Outline"))).Padding(1)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Header(MoveTemp(Title), Trailing)]
		+ SVerticalBox::Slot().FillHeight(1)[SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(0)[Content]]
	];
}

inline TSharedRef<SWidget> Field(FText Caption, const TSharedRef<SWidget>& Control, FText Description = FText::GetEmpty())
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 5)[Label(MoveTemp(Caption), true)]
		+ SVerticalBox::Slot().AutoHeight()[Control]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 6)[Hint(MoveTemp(Description))];
}

template<typename NumberType>
TSharedRef<SNumericEntryBox<NumberType>> Number(TFunction<NumberType()> Get, TFunction<void(NumberType)> Set,
	FText Caption, TOptional<NumberType> Minimum = {}, TOptional<NumberType> Maximum = {})
{
	return SNew(SNumericEntryBox<NumberType>)
		.EditableTextBoxStyle(FStyle::Field()).AccessibleText(MoveTemp(Caption))
		.MinValue(Minimum).MaxValue(Maximum).AllowSpin(false)
		.Value_Lambda([Get = MoveTemp(Get)] { return TOptional<NumberType>(Get()); })
		.OnValueCommitted_Lambda([Set = MoveTemp(Set)](NumberType Value, ETextCommit::Type Commit)
		{
			if (Commit != ETextCommit::OnCleared)
			{
				Set(Value);
			}
		});
}

inline TSharedRef<SEditableTextBox> Name(TFunction<FText()> Get, TFunction<void(FText)> Set, FText Caption)
{
	return SNew(SEditableTextBox).Style(FStyle::Field()).AccessibleText(MoveTemp(Caption))
		.Text_Lambda([Get = MoveTemp(Get)] { return Get(); })
		.OnTextCommitted_Lambda([Set = MoveTemp(Set)](const FText& Value, ETextCommit::Type Commit)
		{
			if (Commit != ETextCommit::OnCleared)
			{
				Set(Value);
			}
		});
}

inline TSharedRef<SWidget> Choices(TFunction<int64()> Get, TArray<FChoice> Entries, TFunction<void(int64)> Set,
	FText Placeholder = Text(TEXT("Choose a value")))
{
	return SNew(Utility::SUtilityChoicePicker)
		.CurrentValue_Lambda([Get = MoveTemp(Get)] { return TOptional<int64>(Get()); })
		.Placeholder(MoveTemp(Placeholder)).EmptyMessage(Text(TEXT("No compatible choices")))
		.OnGatherChoices_Lambda([Entries = MoveTemp(Entries)](TArray<FChoice>& Out) { Out = Entries; })
		.OnChosen_Lambda([Set = MoveTemp(Set)](int64 Value) { Set(Value); });
}
}
