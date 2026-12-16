#include "UtilityAssetToolkit.h"
#include "UtilityEditorStyle.h"
#include "UtilityProfileDetails.h"
#include "Utility/NexusUtilityProfile.h"
#include "Framework/Application/SlateApplication.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleDefaults.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityForms"

namespace Nexus::Utility
{
namespace
{
using FHandle = TSharedPtr<IPropertyHandle>;

FHandle FindRootProperty(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
{
	for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
	{
		const FHandle Handle = Node->CreatePropertyHandle();
		if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name)
		{
			return Handle;
		}
		if (Node->GetNodeType() != EDetailNodeType::Item)
		{
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children);
			if (FHandle Found = FindRootProperty(Children, Name))
			{
				return Found;
			}
		}
	}
	return {};
}

FName ArrayName(EUtilityEditorItemKind Kind)
{
	switch (Kind)
	{
	case EUtilityEditorItemKind::Fact: return GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts);
	case EUtilityEditorItemKind::Bucket: return GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets);
	case EUtilityEditorItemKind::Option: return GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options);
	default: return NAME_None;
	}
}

TSharedRef<SWidget> MakeNameInput(const TSharedRef<IPropertyHandle>& Handle, const FText& Label)
{
	return SNew(SEditableTextBox)
		.Style(FUtilityEditorStyle::Field())
		.AccessibleText(Label)
		.IsReadOnly_Lambda([Handle] { return !Handle->IsValidHandle() || Handle->IsEditConst(); })
		.Text_Lambda([Handle]
		{
			FName Value;
			return Handle->GetValue(Value) == FPropertyAccess::Success && !Value.IsNone()
				? FText::FromName(Value) : FText::GetEmpty();
		})
		.HintText(LOCTEXT("EnterName", "Enter a name"))
		.OnTextCommitted_Lambda([Handle](const FText& Text, ETextCommit::Type)
		{
			if (Handle->IsValidHandle())
			{
				Handle->SetValue(FName(*Text.ToString().TrimStartAndEnd()));
			}
		});
}

template <typename Number>
TSharedRef<SWidget> MakeNumberInput(const TSharedRef<IPropertyHandle>& Handle, const FText& Label)
{
	return SNew(SNumericEntryBox<Number>)
		.EditableTextBoxStyle(FUtilityEditorStyle::Field())
		.AccessibleText(Label)
		.IsEnabled_Lambda([Handle] { return Handle->IsValidHandle() && !Handle->IsEditConst(); })
		.Value_Lambda([Handle]
		{
			Number Value{};
			return Handle->GetValue(Value) == FPropertyAccess::Success ? TOptional<Number>{Value} : TOptional<Number>{};
		})
		.OnValueCommitted_Lambda([Handle](Number Value, ETextCommit::Type)
		{
			if (Handle->IsValidHandle() && !Handle->IsEditConst())
			{
				Handle->SetValue(Value);
			}
		});
}

TSharedRef<SWidget> Section(const FText& Title, const TSharedRef<SWidget>& Body)
{
	return SNew(SBorder)
		.BorderImage(FUtilityEditorStyle::Brush(TEXT("Panel")))
		.Padding(1.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(11.0F, 7.0F)
			[
				SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FUtilityEditorStyle::Brush(TEXT("Chrome")))
				.Padding(11.0F)
				[
					Body
				]
			]
		];
}

struct FProfileForm
{
	IPropertyRowGenerator& Generator;
	FOnUtilityPickerCreate CreateReference;
	FName Focus;
	int32 FocusRuleIndex;
	FName FocusRuleProperty;
	TFunction<FText(FName, FName, int32)> GetIssue;
	TSharedPtr<SWidget> FocusRow;
	TSharedPtr<SWidget> FocusInput;
	FName RuleSection;
	int32 RuleIndex = INDEX_NONE;

	FHandle Property(const FHandle& Parent, FName Name) const
	{
		return Parent ? Parent->GetChildHandle(Name) : FindRootProperty(Generator.GetRootTreeNodes(), Name);
	}

	TSharedRef<SWidget> Field(const FHandle& Parent, FName Name, const FText& Label, const FText& Hint = FText::GetEmpty())
	{
		const FHandle Handle = Property(Parent, Name);
		if (!Handle || !Handle->IsValidHandle())
		{
			return SNullWidget::NullWidget;
		}

		TSharedPtr<SWidget> Value;
		if (CastField<FNameProperty>(Handle->GetProperty()))
		{
			Value = MakeNameInput(Handle.ToSharedRef(), Label);
		}
		else if (CastField<FIntProperty>(Handle->GetProperty()) && Name != TEXT("BucketId") && Name != TEXT("FactId")
			&& Name != TEXT("FallbackOptionId") && Name != TEXT("PersonalityFactId"))
		{
			Value = MakeNumberInput<int32>(Handle.ToSharedRef(), Label);
		}
		else if (CastField<FFloatProperty>(Handle->GetProperty()))
		{
			Value = MakeNumberInput<float>(Handle.ToSharedRef(), Label);
		}
		else if (CastField<FDoubleProperty>(Handle->GetProperty()))
		{
			Value = MakeNumberInput<double>(Handle.ToSharedRef(), Label);
		}
		else if (Name == TEXT("Curve"))
		{
			if (const TSharedPtr<IDetailTreeNode> Node = Generator.FindTreeNode(Handle))
			{
				const FNodeWidgets Widgets = Node->CreateNodeWidgets();
				Value = Widgets.WholeRowWidget ? Widgets.WholeRowWidget : Widgets.ValueWidget;
			}
		}
		if (!Value)
		{
			Value = FUtilityProfileDetails::MakeValue(Handle.ToSharedRef(), CreateReference);
		}

		const auto Issue = [Resolve = GetIssue, Name, Section = RuleSection, Index = RuleIndex]
		{
			return Resolve(Name, Section, Index);
		};
		const TSharedRef<SWidget> Caption = SNew(STextBlock).Text(Label)
			.ColorAndOpacity_Lambda([Issue]
			{
				return FUtilityEditorStyle::Color(Issue().IsEmpty() ? TEXT("Text") : TEXT("Error"));
			});
		const TSharedRef<SVerticalBox> Control = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Field"))).Padding(FMargin(5.0F, 1.0F))
				[
					SNew(SBox).MinDesiredHeight(30.0F).VAlign(VAlign_Center)
					[
						Value.ToSharedRef()
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 4.0F, 0.0F, 0.0F)
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text_Lambda([Issue, Hint] { const FText Message = Issue(); return Message.IsEmpty() ? Hint : Message; })
				.Visibility_Lambda([Issue, Hint]
				{
					return Hint.IsEmpty() && Issue().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
				})
				.ColorAndOpacity_Lambda([Issue]
				{
					return FUtilityEditorStyle::Color(Issue().IsEmpty() ? TEXT("Muted") : TEXT("Error"));
				})
			];

		TSharedPtr<SWidget> Content;
		if (Name == TEXT("Name") || Name == TEXT("BucketId"))
		{
			Content = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.0F, 6.0F, 10.0F, 0.0F)
				[
					SNew(SBox).WidthOverride(100.0F)[Caption]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0F)[Control];
		}
		else
		{
			Content = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 5.0F)[Caption]
				+ SVerticalBox::Slot().AutoHeight()[Control];
		}
		const TSharedRef<SWidget> Row = SNew(SBorder)
			.BorderImage_Lambda([Issue]
			{
				return Issue().IsEmpty() ? FStyleDefaults::GetNoBrush() : FUtilityEditorStyle::Brush(TEXT("ValidationField"));
			})
			.Padding(FMargin(9.0F, 6.0F))
			[
				Content.ToSharedRef()
			];
		if (!FocusRow && (RuleSection.IsNone() ? Name == Focus
			: RuleSection == Focus && RuleIndex == FocusRuleIndex && Name == FocusRuleProperty))
		{
			FocusRow = Row;
			FocusInput = Value;
		}
		return Row;
	}

	void Add(const TSharedRef<SVerticalBox>& Box, const FHandle& Parent, FName Name, const FText& Label,
		const FText& Hint = FText::GetEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 9.0F)[Field(Parent, Name, Label, Hint)];
	}

	void Pair(const TSharedRef<SVerticalBox>& Box, const FHandle& Parent, FName Left, const FText& LeftLabel,
		FName Right, const FText& RightLabel, const FText& RightHint = FText::GetEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 9.0F)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F).Padding(0.0F, 0.0F, 5.0F, 0.0F)
			[
				Field(Parent, Left, LeftLabel)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0F).Padding(5.0F, 0.0F, 0.0F, 0.0F)
			[
				Field(Parent, Right, RightLabel, RightHint)
			]
		];
	}

	void AddRules(const TSharedRef<SVerticalBox>& Box, const FHandle& Parent, bool bCurves)
	{
		const FName PropertyName = bCurves ? TEXT("Considerations") : TEXT("GateClauses");
		const FHandle Handle = Property(Parent, PropertyName);
		const TSharedPtr<IPropertyHandleArray> Array = Handle ? Handle->AsArray() : nullptr;
		uint32 Count = 0;
		if (!Array || Array->GetNumElements(Count) != FPropertyAccess::Success)
		{
			return;
		}
		const auto SectionIssue = [Resolve = GetIssue, PropertyName] { return Resolve(PropertyName, NAME_None, INDEX_NONE); };
		const TSharedRef<SWidget> IssueRow = SNew(SBorder)
			.BorderImage(FUtilityEditorStyle::Brush(TEXT("ValidationField"))).Padding(8.0F)
			.Visibility_Lambda([SectionIssue]
			{
				return SectionIssue().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
			})
			[
				SNew(STextBlock).Text_Lambda(SectionIssue).AutoWrapText(true)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Error")))
			];
		Box->AddSlot().AutoHeight()[IssueRow];
		if (PropertyName == Focus && FocusRuleIndex == INDEX_NONE)
		{
			FocusRow = IssueRow;
		}
		RuleSection = PropertyName;
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			const int32 ItemIndex = static_cast<int32>(Index);
			RuleIndex = ItemIndex;
			const TSharedRef<IPropertyHandle> Item = Array->GetElement(ItemIndex);
			const TSharedRef<SVerticalBox> Entry = SNew(SVerticalBox);
			if (bCurves)
			{
				Pair(Entry, Item, TEXT("FactId"), LOCTEXT("InputFact", "Input fact"), TEXT("CurveShape"), LOCTEXT("CurveShape", "Curve shape"));
				Pair(Entry, Item, TEXT("Minimum"), LOCTEXT("InputMinimum", "Input minimum"), TEXT("Maximum"), LOCTEXT("InputMaximum", "Input maximum"));
				const FNexusUtilityConsideration* Data = nullptr;
				TArray<void*> Raw;
				Item->AccessRawData(Raw);
				if (Raw.Num() == 1)
				{
					Data = static_cast<const FNexusUtilityConsideration*>(Raw[0]);
				}
				if (Data && Data->CurveShape == ENexusUtilityCurveShape::Custom)
				{
					Add(Entry, Item, TEXT("Curve"), LOCTEXT("CustomCurve", "Custom curve"));
				}
			}
			else
			{
				Add(Entry, Item, TEXT("FactId"), LOCTEXT("ConditionFact", "Fact"));
				Pair(Entry, Item, TEXT("Comparison"), LOCTEXT("Comparison", "Comparison"), TEXT("Operand"), LOCTEXT("CompareTo", "Compare to"));
			}
			Entry->AddSlot().AutoHeight().HAlign(HAlign_Right)
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::DangerButton())
				.Text(bCurves ? LOCTEXT("RemoveCurve", "Remove consideration") : LOCTEXT("RemoveGate", "Remove condition"))
				.IsEnabled(!Handle->IsEditConst())
				.OnClicked_Lambda([Handle, ItemIndex]
				{
					if (const TSharedPtr<IPropertyHandleArray> Items = Handle->AsArray())
					{
						Items->DeleteItem(ItemIndex);
					}
					return FReply::Handled();
				})
			];
			Box->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 9.0F)
			[
				SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Panel"))).Padding(9.0F)
				[
					Entry
				]
			];
		}
		RuleSection = NAME_None;
		RuleIndex = INDEX_NONE;
		const uint32 Limit = bCurves ? FUtilityProfileLimits::MaxConsiderations : FUtilityProfileLimits::MaxGateClauses;
		if (Count >= Limit)
		{
			Box->AddSlot().AutoHeight()
			[
				SNew(STextBlock).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
				.Text(FText::Format(bCurves
					? LOCTEXT("ConsiderationLimit", "All {0} consideration slots are in use. Remove one to add another.")
					: LOCTEXT("ConditionLimit", "All {0} condition slots are in use. Remove one to add another."),
					FText::AsNumber(Limit)))
				.AutoWrapText(true)
			];
			return;
		}
		Box->AddSlot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
			.Text(bCurves ? LOCTEXT("AddCurve", "+ Consideration") : LOCTEXT("AddGate", "+ Condition"))
			.IsEnabled(!Handle->IsEditConst())
			.OnClicked_Lambda([Handle]
			{
				if (const TSharedPtr<IPropertyHandleArray> Items = Handle->AsArray())
				{
					Items->AddItem();
				}
				return FReply::Handled();
			})
		];
	}
};
}

void FUtilityAssetToolkit::RequestAuthoringForm(FName FocusField)
{
	if (!FocusField.IsNone())
	{
		AuthoringFocus = FocusField;
	}
	if (AuthoringBody && !bAuthoringRefreshQueued)
	{
		bAuthoringRefreshQueued = true;
		AuthoringBody->RegisterActiveTimer(0.0F, FWidgetActiveTimerDelegate::CreateSP(this, &FUtilityAssetToolkit::RebuildAuthoringForm));
	}
}

EActiveTimerReturnType FUtilityAssetToolkit::RebuildAuthoringForm(double, float)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_RebuildAuthoringForm);
	bAuthoringRefreshQueued = false;
	if (!AuthoringBody || !AuthoringScroll)
	{
		return EActiveTimerReturnType::Stop;
	}

	UNexusUtilityProfile* Asset = Profile.Get();
	if (!Asset || !Navigation)
	{
		return EActiveTimerReturnType::Stop;
	}

	const EUtilityEditorItemKind Kind = Navigation->Kind;
	const int32 Index = Navigation->Index;
	const int32 Id = Navigation->Id;
	const bool bSelectionChanged = DisplayedAuthoringKind != Kind || DisplayedAuthoringIndex != Index || DisplayedAuthoringId != Id;
	const bool bGroup = Kind != EUtilityEditorItemKind::Profile && Index == INDEX_NONE;
	const TSharedRef<SVerticalBox> Replacement = SNew(SVerticalBox);
	TSharedPtr<SVerticalBox> NewCurves;
	TSharedPtr<IPropertyRowGenerator> NewGenerator;
	const auto PublishForm = [&]
	{
		AuthoringBody->SetContent(Replacement);
		if (bSelectionChanged)
		{
			AuthoringScroll->ScrollToStart();
		}
		AuthoringGenerator = MoveTemp(NewGenerator);
		Curves = MoveTemp(NewCurves);
		DisplayedAuthoringKind = Kind;
		DisplayedAuthoringIndex = Index;
		DisplayedAuthoringId = Id;
		RefreshCurve();
	};
	const FText Crumb = Kind == EUtilityEditorItemKind::Fact ? LOCTEXT("FactCrumb", "Facts")
		: Kind == EUtilityEditorItemKind::Bucket ? LOCTEXT("BucketCrumb", "Buckets")
		: Kind == EUtilityEditorItemKind::Option ? LOCTEXT("OptionCrumb", "Options") : FText::GetEmpty();

	TSharedRef<SVerticalBox> Form = SNew(SVerticalBox);
	Replacement->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 15.0F)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 5.0F)
		[
			SNew(STextBlock).Text(Crumb)
			.Visibility(Crumb.IsEmpty() || bGroup ? EVisibility::Collapsed : EVisibility::Visible)
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(Navigation->Label).Font(FUtilityEditorStyle::Font(TEXT("ItemTitle")))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(Navigation->Label)
		]
	];
	Replacement->AddSlot().AutoHeight()[Form];

	if (bGroup)
	{
		Form->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 9.0F)
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("ValidationField"))).Padding(8.0F)
			.Visibility_Lambda([this, Kind]
			{
				return ValidationDiagnostic.MatchesItem(Kind, INDEX_NONE) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			[
				SNew(STextBlock).Text_Lambda([this] { return ValidationDiagnostic.Message; }).AutoWrapText(true)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Error")))
			]
		];
		Form->AddSlot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::PrimaryButton())
			.Text(Kind == EUtilityEditorItemKind::Fact ? LOCTEXT("NewFact", "+ Fact")
				: Kind == EUtilityEditorItemKind::Bucket ? LOCTEXT("NewBucket", "+ Bucket") : LOCTEXT("NewOption", "+ Option"))
			.OnClicked(this, &FUtilityAssetToolkit::AddProfileEntry, Kind)
		];
		PublishForm();
		AuthoringFocus = NAME_None;
		return EActiveTimerReturnType::Stop;
	}

	const auto MakeGenerator = [this, Asset](const TSet<FString>& AllowedPaths)
	{
		FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		TSharedRef<IPropertyRowGenerator> Generator = Properties.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs{});
		Generator->SetPropertyGenerationAllowListPaths(AllowedPaths);
		Generator->SetObjects({Asset});
		Generator->OnFinishedChangingProperties().AddSP(this, &FUtilityAssetToolkit::HandleAuthoringChanged);
		Generator->OnRowsRefreshed().AddSP(this, &FUtilityAssetToolkit::RequestAuthoringForm, FName{});
		return Generator;
	};
	const bool bProfileSettings = Kind == EUtilityEditorItemKind::Profile;
	const FName Member = ArrayName(Kind);
	if (bSelectionChanged || !AuthoringGenerator)
	{
		if (bProfileSettings)
		{
			NewGenerator = MakeGenerator({
				TEXT("ProfileId"), TEXT("FallbackOptionId"), TEXT("Selection"), TEXT("SwitchMargin"), TEXT("TopCount"), TEXT("TopWindow")
			});
		}
		else
		{
			NewGenerator = MakeGenerator({FString::Printf(TEXT("%s[%d]"), *Member.ToString(), Index)});
		}
	}
	else
	{
		NewGenerator = AuthoringGenerator;
	}

	FHandle Item;
	if (!bProfileSettings)
	{
		const auto FindItem = [Member, Index](IPropertyRowGenerator& Generator) -> FHandle
		{
			const FHandle Property = FindRootProperty(Generator.GetRootTreeNodes(), Member);
			const TSharedPtr<IPropertyHandleArray> Array = Property ? Property->AsArray() : nullptr;
			uint32 Count = 0;
			if (Array && Array->GetNumElements(Count) == FPropertyAccess::Success
				&& Index >= 0 && static_cast<uint32>(Index) < Count)
			{
				return Array->GetElement(Index);
			}
			return {};
		};
		Item = FindItem(*NewGenerator);
		if (!Item || !Item->IsValidHandle())
		{
			// A registered details customization can change the generated row path.
			NewGenerator = MakeGenerator({Member.ToString()});
			Item = FindItem(*NewGenerator);
		}
		if (!Item || !Item->IsValidHandle())
		{
			Form->AddSlot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("ItemUnavailable", "This entry is unavailable. Select it again to refresh its fields."))
					.AutoWrapText(true)
			];
			PublishForm();
			AuthoringFocus = NAME_None;
			return EActiveTimerReturnType::Stop;
		}
	}
	const bool bFocusRule = ValidationDiagnostic.MatchesItem(Kind, Index) && AuthoringFocus == ValidationDiagnostic.Property;
	FProfileForm Builder{
		*NewGenerator,
		FOnUtilityPickerCreate::CreateSP(this, &FUtilityAssetToolkit::CreateReferenceItem),
		AuthoringFocus,
		bFocusRule ? ValidationDiagnostic.RuleIndex : INDEX_NONE,
		bFocusRule ? ValidationDiagnostic.RuleProperty : NAME_None,
		[this, Kind, Index](FName Name, FName Section, int32 Rule)
		{
			const FUtilityEditorDiagnostic& Issue = ValidationDiagnostic;
			return Issue.MatchesItem(Kind, Index) && Issue.MatchesField(Name, Section, Rule)
				? Issue.Message : FText::GetEmpty();
		}
	};
	if (Item)
	{
		Builder.Add(Form, Item, TEXT("Name"), LOCTEXT("Name", "Name"));
	}

	switch (Kind)
	{
	case EUtilityEditorItemKind::Profile:
		Builder.Add(Form, {}, TEXT("ProfileId"), LOCTEXT("ProfileId", "Profile ID"));
		Builder.Add(Form, {}, TEXT("FallbackOptionId"), LOCTEXT("Fallback", "Fallback option"),
			LOCTEXT("FallbackGuide", "Used when no higher-priority option qualifies. Create fallback adds a bucket just for this option, at the lowest priority, with an activation threshold of 0."));
		Form->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(9.0F, 0.0F, 0.0F, 12.0F)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::PrimaryButton())
			.Text(LOCTEXT("CreateFallback", "Create fallback"))
			.ToolTipText(LOCTEXT("CreateFallbackTip", "Creates and assigns an Always option. If priority 0 is taken, existing buckets keep their order and move up as needed."))
			.OnClicked(this, &FUtilityAssetToolkit::CreateFallback)
		];
		Form->AddSlot().AutoHeight().Padding(9.0F, 0.0F, 0.0F, 12.0F)
		[
			SNew(STextBlock).AutoWrapText(true)
			.Text_Lambda([this] { return FallbackCreationNotice; })
			.Visibility_Lambda([this]
			{
				return FallbackCreationNotice.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
			})
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Warning")))
		];
		Builder.Pair(Form, {}, TEXT("Selection"), LOCTEXT("Selection", "Selection"), TEXT("SwitchMargin"), LOCTEXT("SwitchMargin", "Switch margin"));
		if (Asset->Selection == ENexusUtilitySelectionMode::WeightedTopN)
		{
			Builder.Pair(Form, {}, TEXT("TopCount"), LOCTEXT("TopCount", "Top count"), TEXT("TopWindow"), LOCTEXT("TopWindow", "Top window"));
		}
		break;
	case EUtilityEditorItemKind::Fact:
		Builder.Pair(Form, Item, TEXT("Type"), LOCTEXT("FactType", "Type"), TEXT("Source"), LOCTEXT("FactSource", "Source"));
		Builder.Pair(Form, Item, TEXT("Minimum"), LOCTEXT("FactMinimum", "Minimum"), TEXT("Maximum"), LOCTEXT("FactMaximum", "Maximum"));
		Builder.Pair(Form, Item, TEXT("Unit"), LOCTEXT("FactUnit", "Unit"), TEXT("bIsSafety"), LOCTEXT("Safety", "Safety fact"));
		if (Asset->Facts[Navigation->Index].bHasDefault)
		{
			Builder.Pair(Form, Item, TEXT("bHasDefault"), LOCTEXT("UseDefault", "Use a default"),
				TEXT("DefaultValue"), LOCTEXT("DefaultValue", "Default value"));
		}
		else
		{
			Builder.Add(Form, Item, TEXT("bHasDefault"), LOCTEXT("UseDefault", "Use a default"));
		}
		break;
	case EUtilityEditorItemKind::Bucket:
		Builder.Pair(Form, Item, TEXT("Rank"), LOCTEXT("PriorityRank", "Priority rank"),
			TEXT("ActivationThreshold"), LOCTEXT("Threshold", "Activation threshold"), LOCTEXT("ThresholdHint", "Minimum score an option must reach."));
		break;
	case EUtilityEditorItemKind::Option:
	{
		Builder.Add(Form, Item, TEXT("BucketId"), LOCTEXT("Bucket", "Bucket"),
			LOCTEXT("BucketHint", "The priority group this option belongs to."));
		Builder.Add(Form, Item, TEXT("Weight"), LOCTEXT("Weight", "Weight"),
			LOCTEXT("WeightHint", "Scales this option’s score."));
		const TSharedRef<SVerticalBox> Response = SNew(SVerticalBox);
		Builder.AddRules(Response, Item, true);
		Response->AddSlot().AutoHeight().Padding(0.0F, 8.0F, 0.0F, 0.0F)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CurveStale", "Showing the last validated curve."))
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Warning")))
			.Visibility_Lambda([this, Id]
			{
				const FUtilityProfileOption* LastOption = bCookedCurveStale && Cooked && !bCurveUsesFrozenCapture && Id > 0
					? Cooked->GetCooked().FindOption(static_cast<FUtilityOptionId>(Id)) : nullptr;
				return LastOption && LastOption->ConsiderationCount > 0 ? EVisibility::Visible : EVisibility::Collapsed;
			})
		];
		Response->AddSlot().AutoHeight().Padding(0.0F, 8.0F, 0.0F, 0.0F)[SAssignNew(NewCurves, SVerticalBox)];
		Form->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 10.0F)[Section(LOCTEXT("ResponseCurve", "Response Curves"), Response)];
		const TSharedRef<SVerticalBox> Eligibility = SNew(SVerticalBox);
		Builder.Add(Eligibility, Item, TEXT("EnterGate"), LOCTEXT("EntryRule", "Entry rule"), LOCTEXT("EntryRuleHint", "Checked before scoring."));
		if (const FNexusUtilityOption& Option = Asset->Options[Index];
			Option.EnterGate != ENexusUtilityGateMode::Always || !Option.GateClauses.IsEmpty())
		{
			Builder.AddRules(Eligibility, Item, false);
		}
		Form->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 10.0F)[Section(LOCTEXT("Eligibility", "Eligibility"), Eligibility)];
		const TSharedRef<SVerticalBox> Advanced = SNew(SVerticalBox);
		Builder.Add(Advanced, Item, TEXT("Intent"), LOCTEXT("Intent", "Intent"));
		Builder.Pair(Advanced, Item, TEXT("HfsmStateId"), LOCTEXT("StateId", "HFSM state ID"), TEXT("Target"), LOCTEXT("Target", "Target"));
		Builder.Pair(Advanced, Item, TEXT("MinWeight"), LOCTEXT("MinWeight", "Minimum weight"), TEXT("MaxWeight"), LOCTEXT("MaxWeight", "Maximum weight"));
		Builder.Pair(Advanced, Item, TEXT("bIsWeightLocked"), LOCTEXT("LockWeight", "Lock weight"), TEXT("Inertia"), LOCTEXT("Inertia", "Inertia"));
		Builder.Pair(Advanced, Item, TEXT("MinimumTicks"), LOCTEXT("MinimumTicks", "Minimum ticks"), TEXT("CooldownTicks"), LOCTEXT("CooldownTicks", "Cooldown ticks"));
		Builder.Add(Advanced, Item, TEXT("PersonalityFactId"), LOCTEXT("Personality", "Personality fact"));
		Builder.Pair(Advanced, Item, TEXT("MinPersonalityMultiplier"), LOCTEXT("MinMultiplier", "Minimum multiplier"),
			TEXT("MaxPersonalityMultiplier"), LOCTEXT("MaxMultiplier", "Maximum multiplier"));
		const bool bShowAdvanced = Builder.FocusRow && AuthoringFocus != TEXT("BucketId") && AuthoringFocus != TEXT("Weight")
			&& AuthoringFocus != TEXT("GateClauses") && AuthoringFocus != TEXT("Considerations")
			&& AuthoringFocus != TEXT("EnterGate") && AuthoringFocus != TEXT("Name") && AuthoringFocus != TEXT("Id");
		Form->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 9.0F)
		[
			SNew(SExpandableArea).InitiallyCollapsed(!(bShowAdvanced || bAdvancedOptionExpanded))
			.AllowAnimatedTransition(bUseUtilityMotion)
			.OnAreaExpansionChanged_Lambda([this](bool bExpanded) { bAdvancedOptionExpanded = bExpanded; })
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("Advanced", "Advanced Option Settings"))]
			.BodyContent()[Advanced]
		];
		break;
	}
	default:
		break;
	}

	if (Item)
	{
		const TSharedRef<SVerticalBox> Identity = SNew(SVerticalBox);
		Builder.Add(Identity, Item, TEXT("Id"), LOCTEXT("EntryId", "Stable ID"),
			LOCTEXT("StableIdHint", "Other assets and fields can reference this ID."));
		Identity->AddSlot().AutoHeight().HAlign(HAlign_Left)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::DangerButton()).Text(LOCTEXT("Delete", "Delete item"))
			.OnClicked(this, &FUtilityAssetToolkit::RemoveSelectedProfileEntry)
		];
		Form->AddSlot().AutoHeight()
		[
			SNew(SExpandableArea).InitiallyCollapsed(!(AuthoringFocus == TEXT("Id") || bIdentityExpanded))
			.AllowAnimatedTransition(bUseUtilityMotion)
			.OnAreaExpansionChanged_Lambda([this](bool bExpanded) { bIdentityExpanded = bExpanded; })
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("Identity", "Identity and Management"))]
			.BodyContent()[Identity]
		];
	}

	PublishForm();
	if (Builder.FocusRow)
	{
		AuthoringScroll->ScrollDescendantIntoView(Builder.FocusRow, false, EDescendantScrollDestination::IntoView);
	}
	if (Builder.FocusInput && Builder.FocusInput->SupportsKeyboardFocus() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(Builder.FocusInput, EFocusCause::SetDirectly);
	}
	AuthoringFocus = NAME_None;
	return EActiveTimerReturnType::Stop;
}
}
#undef LOCTEXT_NAMESPACE