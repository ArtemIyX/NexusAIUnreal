#include "SUtilityPreviewFacts.h"

#include "NexusUtilityPreviewInput.h"
#include "UtilityEditorStyle.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/Profile/UtilityProfileFact.h"
#include "Utility/Profile/UtilityProfileLimits.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityPreviewFacts"

namespace Nexus::Utility
{
namespace
{
bool IsAgentFact(const FNexusUtilityFact& Fact)
{
	return Fact.Id > 0 && (Fact.Source == ENexusUtilityFactSource::OwnBody || Fact.Source == ENexusUtilityFactSource::Personality);
}

bool CanUseSampleType(const FNexusUtilityFact& Fact, const FNexusUtilityFixtureFact* Sample)
{
	return Sample && Sample->Type == Fact.Type && Sample->Source == Fact.Source
		&& FUtilityProfileFact::FitsType(static_cast<EUtilityFactType>(Fact.Type), Sample->Value);
}
}

void SUtilityPreviewFacts::Construct(const FArguments& Arguments)
{
	Profile = Arguments._Profile;
	Draft = Arguments._Draft;
	OnChanged = Arguments._OnChanged;
	ChildSlot[SAssignNew(Rows, SVerticalBox)];
	Refresh();
}

void SUtilityPreviewFacts::Refresh()
{
	Rows->ClearChildren();
	TSet<int32> Displayed;
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		for (const FNexusUtilityFact& Fact : Asset->Facts)
		{
			if (!IsAgentFact(Fact) || Displayed.Contains(Fact.Id))
			{
				continue;
			}
			Displayed.Add(Fact.Id);
			Rows->AddSlot().AutoHeight().Padding(0.0F, 4.0F)[MakeRow(Fact)];
			if (Displayed.Num() == FUtilityProfileLimits::MaxFacts)
			{
				break;
			}
		}
	}
	if (Displayed.IsEmpty())
	{
		Rows->AddSlot().AutoHeight().Padding(0.0F, 4.0F)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoAgentFacts", "Agent facts appear here. Enter target facts in Advanced Inputs."))
			.AutoWrapText(true)
		];
	}
}

TSharedRef<SWidget> SUtilityPreviewFacts::MakeRow(const FNexusUtilityFact& Fact)
{
	const FText Name = Fact.Name.IsNone()
		? FText::Format(LOCTEXT("Unnamed", "Fact {0}"), FText::AsNumber(Fact.Id))
		: FText::FromName(Fact.Name);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(Name)
			.ToolTipText(FText::Format(LOCTEXT("FactRange", "Authored range: {0} to {1}."),
				FText::AsNumber(Fact.Minimum), FText::AsNumber(Fact.Maximum)))
			.Font(FAppStyle::GetFontStyle("PropertyWindow.BoldFont"))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 3.0F, 0.0F, 0.0F)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
			[
				MakeInput(Fact, Name)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0F, 0.0F, 0.0F, 0.0F)
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
				.Text(LOCTEXT("Clear", "Clear"))
				.AccessibleText(FText::Format(LOCTEXT("ClearFact", "Clear {0} sample"), Name))
				.ToolTipText(LOCTEXT("ClearTooltip", "Remove this sample. The profile default applies to scoring when one exists."))
				.IsEnabled(this, &SUtilityPreviewFacts::HasSample, Fact.Id)
				.OnClicked(this, &SUtilityPreviewFacts::ClearSample, Fact.Id)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 2.0F, 0.0F, 0.0F)
		[
			SNew(STextBlock)
			.Text(this, &SUtilityPreviewFacts::GetSampleStatus, Fact.Id)
			.AutoWrapText(true)
			.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
		];
}

TSharedRef<SWidget> SUtilityPreviewFacts::MakeInput(const FNexusUtilityFact& Fact, const FText& Name)
{
	switch (Fact.Type)
	{
	case ENexusUtilityFactType::Bool:
		return SNew(SCheckBox)
			.AccessibleText(Name)
			.IsChecked(this, &SUtilityPreviewFacts::GetCheckedState, Fact.Id)
			.OnCheckStateChanged(this, &SUtilityPreviewFacts::SetCheckedState, Fact.Id)
			.ToolTipText(LOCTEXT("BoolTooltip", "Set an explicit true or false value. Clear removes the value."))
			[
				SNew(STextBlock).Text(LOCTEXT("IsTrue", "True"))
			];
	case ENexusUtilityFactType::Int32:
		return SNew(SNumericEntryBox<int32>).EditableTextBoxStyle(FUtilityEditorStyle::Field())
			.AccessibleText(Name)
			.Value(this, &SUtilityPreviewFacts::GetIntValue, Fact.Id)
			.UndeterminedString(LOCTEXT("UnsetInteger", "Enter a whole number"))
			.AllowSpin(false)
			.OnValueCommitted(this, &SUtilityPreviewFacts::CommitInt, Fact.Id);
	case ENexusUtilityFactType::Float32:
		return SNew(SNumericEntryBox<double>).EditableTextBoxStyle(FUtilityEditorStyle::Field())
			.AccessibleText(Name)
			.Value(this, &SUtilityPreviewFacts::GetFloatValue, Fact.Id)
			.UndeterminedString(LOCTEXT("UnsetNumber", "Enter a number"))
			.AllowSpin(false)
			.OnValueCommitted(this, &SUtilityPreviewFacts::CommitFloat, Fact.Id);
	}
	return SNew(STextBlock).Text(LOCTEXT("UnknownType", "Set a supported type in the profile."));
}

const FNexusUtilityFact* SUtilityPreviewFacts::FindFact(int32 Id) const
{
	const UNexusUtilityProfile* Asset = Profile.Get();
	return Asset ? Asset->Facts.FindByPredicate([Id](const FNexusUtilityFact& Fact)
	{
		return Fact.Id == Id && IsAgentFact(Fact);
	}) : nullptr;
}

const FNexusUtilityFixtureFact* SUtilityPreviewFacts::FindSample(int32 Id) const
{
	const UNexusUtilityPreviewInput* Input = Draft.Get();
	return Input ? Input->Input.Facts.FindByPredicate([Id](const FNexusUtilityFixtureFact& Fact)
	{
		return Fact.Id == Id;
	}) : nullptr;
}

FText SUtilityPreviewFacts::GetSampleStatus(int32 Id) const
{
	const FNexusUtilityFact* Fact = FindFact(Id);
	if (!Fact)
	{
		return FText::GetEmpty();
	}
	if (const FNexusUtilityFixtureFact* Sample = FindSample(Id))
	{
		if (!CanUseSampleType(*Fact, Sample))
		{
			return LOCTEXT("InvalidSample", "Sample no longer matches this fact. Enter a new value or clear it.");
		}
		if (!(Sample->Value >= Fact->Minimum && Sample->Value <= Fact->Maximum))
		{
			return FText::Format(LOCTEXT("OutOfRange", "Outside the authored range ({0} to {1})."),
				FText::AsNumber(Fact->Minimum), FText::AsNumber(Fact->Maximum));
		}
		return FText::GetEmpty();
	}
	if (!Fact->bHasDefault)
	{
		return LOCTEXT("MissingSample", "No sample supplied.");
	}
	const FText Default = Fact->Type == ENexusUtilityFactType::Bool
		? (Fact->DefaultValue == 1.0 ? LOCTEXT("True", "True") : LOCTEXT("False", "False"))
		: FText::AsNumber(Fact->DefaultValue);
	return FText::Format(LOCTEXT("DefaultSample", "Scoring default: {0}. Gates still require a sample."), Default);
}

ECheckBoxState SUtilityPreviewFacts::GetCheckedState(int32 Id) const
{
	const FNexusUtilityFact* Fact = FindFact(Id);
	const FNexusUtilityFixtureFact* Sample = FindSample(Id);
	if (!Fact || Fact->Type != ENexusUtilityFactType::Bool || !CanUseSampleType(*Fact, Sample))
	{
		return ECheckBoxState::Undetermined;
	}
	return Sample->Value == 1.0 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

TOptional<int32> SUtilityPreviewFacts::GetIntValue(int32 Id) const
{
	const FNexusUtilityFact* Fact = FindFact(Id);
	const FNexusUtilityFixtureFact* Sample = FindSample(Id);
	if (Fact && Fact->Type == ENexusUtilityFactType::Int32 && CanUseSampleType(*Fact, Sample))
	{
		return static_cast<int32>(Sample->Value);
	}
	return {};
}

TOptional<double> SUtilityPreviewFacts::GetFloatValue(int32 Id) const
{
	const FNexusUtilityFact* Fact = FindFact(Id);
	const FNexusUtilityFixtureFact* Sample = FindSample(Id);
	if (Fact && Fact->Type == ENexusUtilityFactType::Float32 && CanUseSampleType(*Fact, Sample))
	{
		return Sample->Value;
	}
	return {};
}

bool SUtilityPreviewFacts::HasSample(int32 Id) const
{
	return FindSample(Id) != nullptr;
}

FReply SUtilityPreviewFacts::ClearSample(int32 Id)
{
	if (UNexusUtilityPreviewInput* Input = Draft.Get())
	{
		const int32 Removed = Input->Input.Facts.RemoveAll([Id](const FNexusUtilityFixtureFact& Fact)
		{
			return Fact.Id == Id;
		});
		if (Removed > 0)
		{
			OnChanged.ExecuteIfBound();
		}
	}
	return FReply::Handled();
}

void SUtilityPreviewFacts::SetCheckedState(ECheckBoxState State, int32 Id)
{
	SetSample(State == ECheckBoxState::Checked ? 1.0 : 0.0, Id);
}

void SUtilityPreviewFacts::CommitInt(int32 Value, ETextCommit::Type CommitType, int32 Id)
{
	CommitFloat(static_cast<double>(Value), CommitType, Id);
}

void SUtilityPreviewFacts::CommitFloat(double Value, ETextCommit::Type CommitType, int32 Id)
{
	if (CommitType != ETextCommit::OnCleared)
	{
		SetSample(Value, Id);
	}
}

void SUtilityPreviewFacts::SetSample(double Value, int32 Id)
{
	const FNexusUtilityFact* Fact = FindFact(Id);
	UNexusUtilityPreviewInput* Input = Draft.Get();
	if (!Fact || !Input
		|| !FUtilityProfileFact::FitsType(static_cast<EUtilityFactType>(Fact->Type), Value))
	{
		return;
	}
	TArray<FNexusUtilityFixtureFact>& Samples = Input->Input.Facts;
	int32 First = INDEX_NONE;
	int32 Count = 0;
	for (int32 Index = 0; Index < Samples.Num(); ++Index)
	{
		if (Samples[Index].Id == Id)
		{
			if (First == INDEX_NONE)
			{
				First = Index;
			}
			++Count;
		}
	}
	if (Count == 1 && CanUseSampleType(*Fact, &Samples[First]) && Samples[First].Value == Value)
	{
		return;
	}
	if (!Count && Samples.Num() >= FUtilityProfileLimits::MaxFacts)
	{
		return;
	}
	Samples.RemoveAll([Id](const FNexusUtilityFixtureFact& Sample)
	{
		return Sample.Id == Id;
	});
	Samples.Add({Id, Fact->Type, Fact->Source, Value});
	OnChanged.ExecuteIfBound();
}
}

#undef LOCTEXT_NAMESPACE
