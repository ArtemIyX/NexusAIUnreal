#include "SSpatialQueryEditor.h"
#include "SpatialEditorWidgets.h"
#include "ScopedTransaction.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SSeparator.h"

namespace Nexus::Spatial::Editor
{
namespace
{
struct FWeightInfo
{
	FName Property;
	const TCHAR* Caption;
	const TCHAR* Description;
	double UNexusSpatialQuery::*Member;
	bool bFiringOnly = false;
};

const FWeightInfo Weights[] = {
	{GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, CoverageWeight), TEXT("Coverage"), TEXT("Amount of body protected"), &UNexusSpatialQuery::CoverageWeight},
	{GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, ProtectionWeight), TEXT("Protection"), TEXT("Strength of protection"), &UNexusSpatialQuery::ProtectionWeight},
	{GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, ProximityWeight), TEXT("Proximity"), TEXT("Preference for nearby positions"), &UNexusSpatialQuery::ProximityWeight},
	{GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, PathWeight), TEXT("Path"), TEXT("Preference for lower path cost"), &UNexusSpatialQuery::PathWeight},
	{GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, FiringPoseWeight), TEXT("Firing pose"), TEXT("Preference for effective firing poses"), &UNexusSpatialQuery::FiringPoseWeight, true}
};

TSharedRef<SWidget> Description(FText Caption, FText Detail)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Label(MoveTemp(Caption), true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)[Hint(MoveTemp(Detail))];
}

TSharedRef<SWidget> FlowStep(FText Caption, TAttribute<FText> Detail)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 1, 10, 0)
		[
			SNew(SBox).WidthOverride(24).HeightOverride(24)
			[
				SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Selection"))).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[Label(Text(TEXT("›")), true, TEXT("Accent"))]
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(MoveTemp(Caption), true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				SNew(STextBlock).Text(MoveTemp(Detail)).AutoWrapText(true).ColorAndOpacity(FStyle::Color(TEXT("Muted")))
			]
		];
}
}

void SSpatialQueryEditor::Construct(const FArguments& Arguments)
{
	Asset = Arguments._Asset;
	OnSave = Arguments._OnSave;
	UpdateValidation(true);
	const TSharedRef<SWidget> Authoring = MakeAuthoring();
	const TSharedRef<SWidget> Overview = MakeOverview();
	ChildSlot
	[
		SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Canvas"))).Padding(0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[MakeToolbar()]
			+ SVerticalBox::Slot().AutoHeight()[MakeAssetHeader()]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SSplitter).PhysicalSplitterHandleSize(4)
				+ SSplitter::Slot().Value(0.15F).MinSize(155)[Dock(Text(TEXT("Query settings")), MakeNavigation())]
				+ SSplitter::Slot().Value(0.62F).MinSize(360)[Authoring]
				+ SSplitter::Slot().Value(0.23F).MinSize(230)[Dock(Text(TEXT("Query overview")), Overview)]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(FMargin(12, 5))
				[
					SNew(STextBlock).Text(this, &SSpatialQueryEditor::StatusText).ColorAndOpacity(this, &SSpatialQueryEditor::StatusColor)
				]
			]
		]
	];
	RefreshIssues();
}

void SSpatialQueryEditor::Refresh()
{
	DraggedWeight = NAME_None;
	UpdateValidation(true);
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeToolbar()
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(12, 7))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(Text(TEXT("Save")), FOnClicked::CreateSP(this, &SSpatialQueryEditor::Save))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[Button(Text(TEXT("Reset Defaults")), FOnClicked::CreateSP(this, &SSpatialQueryEditor::ResetDefaults))]
		+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Validate Query")), FOnClicked::CreateSP(this, &SSpatialQueryEditor::Validate), true)]
		+ SHorizontalBox::Slot().FillWidth(1)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(this, &SSpatialQueryEditor::StatusText).ColorAndOpacity(this, &SSpatialQueryEditor::StatusColor)
		]
	];
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeAssetHeader()
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(16, 11))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
		[
			SNew(SBox).WidthOverride(40).HeightOverride(40)
			[SNew(SImage).Image(FStyle::Get().GetBrush(TEXT("ClassThumbnail.NexusSpatialQuery")))]
		]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(Asset->GetName()) : FText::GetEmpty(); })
				.Font(FStyle::Font(TEXT("AssetTitle")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
			[
				SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(Asset->GetPathName()) : FText::GetEmpty(); })
				.ColorAndOpacity(FStyle::Color(TEXT("Muted")))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 20, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Hint(Text(TEXT("Query type")))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)[SNew(STextBlock).Text(this, &SSpatialQueryEditor::KindText)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Hint(Text(TEXT("Built-in tactical query")))]
	];
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeNavigation()
{
	const TSharedRef<SVerticalBox> Navigation = SNew(SVerticalBox);
	const TPair<FName, const TCHAR*> Items[] = {
		{TEXT("Query"), TEXT("Query Type")}, {TEXT("Search"), TEXT("Search Settings")},
		{TEXT("Weights"), TEXT("Scoring Weights")}, {TEXT("Budgets"), TEXT("Budgets")}
	};
	for (const auto& Item : Items)
	{
		const FName Key = Item.Key;
		Navigation->AddSlot().AutoHeight().Padding(8, 4)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).Padding(1)
			.BorderBackgroundColor_Lambda([this, Key] { return ActiveSection == Key ? FStyle::Color(TEXT("Accent")) : FStyle::Color(TEXT("Chrome")); })
			[
				SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Left).ContentPadding(FMargin(10, 9))
				.ButtonColorAndOpacity_Lambda([this, Key] { return ActiveSection == Key ? FStyle::Color(TEXT("Selection")) : FLinearColor::White; })
				.Text(Text(Item.Value)).OnClicked_Lambda([this, Key]
				{
					ActiveSection = Key;
					if (AuthoringScroll)
					{
						if (const TWeakPtr<SWidget>* Entry = Sections.Find(Key))
						{
							AuthoringScroll->ScrollDescendantIntoView(Entry->Pin(), true, EDescendantScrollDestination::TopOrLeft);
						}
					}
					return FReply::Handled();
				})
			]
		];
	}
	Navigation->AddSlot().FillHeight(1);
	Navigation->AddSlot().AutoHeight().Padding(12)[Hint(Text(TEXT("Parameters compile into immutable runtime query data.")))];
	return Navigation;
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeAuthoring()
{
	const TSharedRef<SWidget> Query = MakeQueryKinds();
	const TSharedRef<SWidget> Search = MakeSearchSettings();
	const TSharedRef<SWidget> Scoring = MakeWeights();
	const TSharedRef<SWidget> Budgets = MakeBudgets();
	Sections.Add(TEXT("Query"), Query);
	Sections.Add(TEXT("Search"), Search);
	Sections.Add(TEXT("Weights"), Scoring);
	Sections.Add(TEXT("Budgets"), Budgets);
	return SAssignNew(AuthoringScroll, SScrollBox)
		+ SScrollBox::Slot().Padding(16, 12)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 11)
			[Description(Text(TEXT("Configure tactical query")), Text(TEXT("Select a built-in query, define constraints, and tune candidate ranking.")))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Query]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Search]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.12F).VAlign(VAlign_Top).Padding(0, 0, 6, 0)[Scoring]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Top).Padding(6, 0, 0, 0)[Budgets]
			]
		];
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeQueryKinds()
{
	const TSharedRef<SHorizontalBox> ChoicesBox = SNew(SHorizontalBox);
	const auto Add = [this, &ChoicesBox](ENexusSpatialQueryKind Kind, const TCHAR* Caption, const TCHAR* Detail)
	{
		ChoicesBox->AddSlot().FillWidth(1).Padding(3)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).Padding(1)
			.BorderBackgroundColor_Lambda([this, Kind] { return FStyle::Color(Asset.IsValid() && Asset->Kind == Kind ? TEXT("Accent") : TEXT("Outline")); })
			[
				SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Fill).ContentPadding(FMargin(12, 10))
				.ButtonColorAndOpacity_Lambda([this, Kind] { return Asset.IsValid() && Asset->Kind == Kind ? FStyle::Color(TEXT("Selection")) : FLinearColor::White; })
				.OnClicked_Lambda([this, Kind]
				{
					SetValue(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, Kind), &UNexusSpatialQuery::Kind, Kind);
					return FReply::Handled();
				})
				[Description(Text(Caption), Text(Detail))]
			]
		];
	};
	Add(ENexusSpatialQueryKind::FindCover, TEXT("Find Cover"), TEXT("Locate positions that protect the agent from a threat."));
	Add(ENexusSpatialQueryKind::FindFiringPosition, TEXT("Find Firing Position"), TEXT("Rank positions with a useful firing pose against the target."));
	return Panel(Text(TEXT("Query type")), ChoicesBox, Hint(Text(TEXT("Select one"))));
}

template<typename NumberType>
TSharedRef<SWidget> SSpatialQueryEditor::MakeNumberRow(FName Property, FText Caption, FText Detail, NumberType UNexusSpatialQuery::*Member)
{
	const TSharedRef<SNumericEntryBox<NumberType>> Entry = Number<NumberType>(
		[this, Member] { return Asset.IsValid() ? Asset.Get()->*Member : NumberType{}; },
		[this, Member, Property](NumberType Value) { SetValue(Property, Member, Value); }, Caption);
	Fields.Add(Property, Entry);
	return SNew(SBorder).Padding(FMargin(6, 4))
		.BorderImage_Lambda([this, Property]
		{
			return FStyle::Brush(Issues.ContainsByPredicate([Property](const FIssue& Issue) { return Issue.Field == Property; })
				? TEXT("ValidationField") : TEXT("Panel"));
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 7, 0)
			[Description(MoveTemp(Caption), MoveTemp(Detail))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).WidthOverride(88)[Entry]]
		];
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeSearchSettings()
{
	const TSharedRef<SCheckBox> Fallback = SNew(SCheckBox)
		.IsChecked_Lambda([this] { return Asset.IsValid() && Asset->bAllowsNavFallback ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
		{
			SetValue(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, bAllowsNavFallback), &UNexusSpatialQuery::bAllowsNavFallback, State == ECheckBoxState::Checked);
		});
	return Panel(Text(TEXT("Search settings")),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, QueryId), Text(TEXT("Query ID")), Text(TEXT("Stable identifier for cooked data")), &UNexusSpatialQuery::QueryId)]
			+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, MaxPathCost), Text(TEXT("Maximum path cost (m)")), Text(TEXT("Maximum accepted path cost")), &UNexusSpatialQuery::MaxPathCost)]
			+ SVerticalBox::Slot().AutoHeight().Padding(6, 7)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Description(Text(TEXT("Navigation fallback")), Text(TEXT("Allow navigation-based fallback")))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Fallback]
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, Radius), Text(TEXT("Search radius (m)")), Text(TEXT("Maximum distance from origin")), &UNexusSpatialQuery::Radius)]
			+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, MinCoverage), Text(TEXT("Minimum coverage")), Text(TEXT("Required cover fraction (0–1)")), &UNexusSpatialQuery::MinCoverage)]
		],
		Hint(Text(TEXT("Distances in metres"))));
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeWeight(FName Property, FText Caption, FText Detail, double UNexusSpatialQuery::*Member, bool bFiringOnly)
{
	const TSharedRef<SNumericEntryBox<double>> Entry = Number<double>(
		[this, Property, Member] { return WeightValue(Property, Member); },
		[this, Property, Member](double Value) { SetValue(Property, Member, Value); }, Caption);
	Fields.Add(Property, Entry);
	return SNew(SBorder).Padding(FMargin(5, 3))
		.BorderImage_Lambda([this, Property]
		{
			return FStyle::Brush(Issues.ContainsByPredicate([Property](const FIssue& Issue) { return Issue.Field == Property; })
				? TEXT("ValidationField") : TEXT("Panel"));
		})
		.IsEnabled_Lambda([this, bFiringOnly] { return !bFiringOnly || IsFiring(); })
		.ToolTipText(bFiringOnly ? Text(TEXT("Used by Find Firing Position.")) : Detail)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Description(MoveTemp(Caption), MoveTemp(Detail))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 7, 0, 0)
				[
					SNew(SSlider).MinValue(0).MaxValue(1).StepSize(0.05F)
					.SliderBarColor(FStyle::Color(TEXT("Outline"))).SliderHandleColor(FStyle::Color(TEXT("Accent")))
					.Value_Lambda([this, Property, Member] { return static_cast<float>(FMath::Clamp(WeightValue(Property, Member), 0.0, 1.0)); })
					.OnMouseCaptureBegin_Lambda([this, Property, Member]
					{
						DraggedValue = WeightValue(Property, Member);
						DraggedWeight = Property;
					})
					.OnValueChanged_Lambda([this, Property, Member](float Value)
					{
						if (DraggedWeight == Property)
						{
							DraggedValue = Value;
						}
						else
						{
							SetValue(Property, Member, static_cast<double>(Value));
						}
					})
					.OnMouseCaptureEnd_Lambda([this, Property, Member]
					{
						if (DraggedWeight == Property)
						{
							DraggedWeight = NAME_None;
							SetValue(Property, Member, DraggedValue);
						}
					})
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(64)[Entry]]
		];
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeWeights()
{
	const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	for (const FWeightInfo& Weight : Weights)
	{
		Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 9)
		[MakeWeight(Weight.Property, Text(Weight.Caption), Text(Weight.Description), Weight.Member, Weight.bFiringOnly)];
	}
	return Panel(Text(TEXT("Scoring weights")), Rows, Hint(Text(TEXT("0–1"))));
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeBudgets()
{
	return Panel(Text(TEXT("Execution budgets")),
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, CandidateLimit), Text(TEXT("Candidate limit")), Text(TEXT("Maximum evaluated positions")), &UNexusSpatialQuery::CandidateLimit)]
		+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, ResultLimit), Text(TEXT("Result limit")), Text(TEXT("Maximum ranked results returned")), &UNexusSpatialQuery::ResultLimit)]
		+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, TopK), Text(TEXT("Top K")), Text(TEXT("Maximum packet candidates")), &UNexusSpatialQuery::TopK)]
		+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, RayLimit), Text(TEXT("Ray limit")), Text(TEXT("Visibility ray allowance")), &UNexusSpatialQuery::RayLimit)]
		+ SVerticalBox::Slot().AutoHeight()[MakeNumberRow(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, SearchNodeLimit), Text(TEXT("Search node limit")), Text(TEXT("Path search allowance")), &UNexusSpatialQuery::SearchNodeLimit)]
		+ SVerticalBox::Slot().AutoHeight().Padding(6, 8)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Selection"))).Padding(9)
			[Hint(Text(TEXT("Larger budgets allow more search work per query.")))]
		],
		Hint(Text(TEXT("Hard limits"))));
}

TSharedRef<SWidget> SSpatialQueryEditor::MakeOverview()
{
	const TSharedRef<SVerticalBox> Bars = SNew(SVerticalBox);
	for (const FWeightInfo& Weight : Weights)
	{
		Bars->AddSlot().AutoHeight().Padding(0, 5)
		[
			SNew(SBox).Visibility_Lambda([this, bFiringOnly = Weight.bFiringOnly]
			{
				return !bFiringOnly || IsFiring() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SBox).WidthOverride(86)[Hint(Text(Weight.Caption))]]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4, 0)
				[
					SNew(SBox).HeightOverride(6)
					[
						SNew(SProgressBar).FillColorAndOpacity(FStyle::Color(TEXT("Accent")))
						.Percent_Lambda([this, Property = Weight.Property, Member = Weight.Member]
						{
							return TOptional<float>(static_cast<float>(FMath::Clamp(WeightValue(Property, Member), 0.0, 1.0)));
						})
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text_Lambda([this, Property = Weight.Property, Member = Weight.Member]
					{
						return Text(FString::Printf(TEXT("%.2f"), WeightValue(Property, Member)));
					})
				]
			]
		];
	}
	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(12)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(Text(TEXT("VALIDATION")), true, TEXT("Muted"))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 14)[SAssignNew(IssueList, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 10)[Label(Text(TEXT("EXECUTION FLOW")), true, TEXT("Muted"))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
			[FlowStep(Text(TEXT("Search positions")), TAttribute<FText>::CreateLambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("%s · within %.2f m"), *KindText().ToString(), Asset->Radius)) : FText::GetEmpty(); }))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
			[FlowStep(Text(TEXT("Evaluate candidates")), TAttribute<FText>::CreateLambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("Max %d candidates · coverage ≥ %.2f"), Asset->CandidateLimit, Asset->MinCoverage)) : FText::GetEmpty(); }))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
			[FlowStep(Text(TEXT("Rank by weights")), TAttribute<FText>::CreateLambda([this] { return Text(IsFiring() ? TEXT("Five tactical scoring factors") : TEXT("Four tactical scoring factors")); }))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
			[FlowStep(Text(TEXT("Return results")), TAttribute<FText>::CreateLambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("Up to %d ranked positions"), Asset->ResultLimit)) : FText::GetEmpty(); }))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 10)[Label(Text(TEXT("SCORING EMPHASIS")), true, TEXT("Muted"))]
			+ SVerticalBox::Slot().AutoHeight()[Bars]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 12)[Hint(Text(TEXT("Bars show the authored weights.")))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SSeparator)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 6)[Label(Text(TEXT("COOKED DATA")), true, TEXT("Muted"))]
			+ SVerticalBox::Slot().AutoHeight()[Label(Text(TEXT("Spatial Query Definition")), true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)[Hint(Text(TEXT("Portable query data is generated from these settings.")))]
		];
}

template<typename ValueType>
void SSpatialQueryEditor::SetValue(FName Property, ValueType UNexusSpatialQuery::*Member, ValueType Value)
{
	UNexusSpatialQuery* Query = Asset.Get();
	if (!Query || Query->*Member == Value)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("NexusSpatial", "EditQuery", "Edit spatial query"));
	FProperty* Changed = FindFProperty<FProperty>(UNexusSpatialQuery::StaticClass(), Property);
	Query->Modify();
	Query->PreEditChange(Changed);
	Query->*Member = Value;
	FPropertyChangedEvent Event(Changed, EPropertyChangeType::ValueSet);
	Query->PostEditChangeProperty(Event);
	Query->MarkPackageDirty();
	UpdateValidation(false);
}

bool SSpatialQueryEditor::IsFiring() const
{
	return Asset.IsValid() && Asset->Kind == ENexusSpatialQueryKind::FindFiringPosition;
}

FText SSpatialQueryEditor::KindText() const
{
	return Text(IsFiring() ? TEXT("Find Firing Position") : TEXT("Find Cover"));
}

double SSpatialQueryEditor::WeightValue(FName Property, double UNexusSpatialQuery::*Member) const
{
	return DraggedWeight == Property ? DraggedValue : Asset.IsValid() ? Asset.Get()->*Member : 0.0;
}

void SSpatialQueryEditor::UpdateValidation(bool bExplicit)
{
	Issues.Reset();
	bValidated = bExplicit;
	const UNexusSpatialQuery* Query = Asset.Get();
	if (!Query)
	{
		RefreshIssues();
		return;
	}
	const auto Check = [this](FName Field, double Value, double Minimum, double Maximum, const TCHAR* Message)
	{
		if (!FMath::IsFinite(Value) || Value < Minimum || Value > Maximum)
		{
			Issues.Add({Field, Text(Message)});
		}
	};
	if (Query->QueryId <= 0)
	{
		Issues.Add({GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, QueryId), Text(TEXT("Query ID must be positive."))});
	}
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, Radius), Query->Radius, 0.001, 100, TEXT("Search radius must be positive and no greater than 100 m."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, MaxPathCost), Query->MaxPathCost, 0, 10000, TEXT("Maximum path cost must be between 0 and 10000 m."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, MinCoverage), Query->MinCoverage, 0, 1, TEXT("Minimum coverage must be between 0 and 1."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, CandidateLimit), Query->CandidateLimit, 1, 128, TEXT("Candidate limit must be 1–128."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, ResultLimit), Query->ResultLimit, 1, 16, TEXT("Result limit must be 1–16."));
	if (Query->ResultLimit > Query->CandidateLimit)
	{
		Issues.Add({GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, ResultLimit), Text(TEXT("Result limit cannot exceed the candidate limit."))});
	}
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, TopK), Query->TopK, 1, 16, TEXT("Top K must be 1–16."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, RayLimit), Query->RayLimit, 1, 1024, TEXT("Ray limit must be 1–1024."));
	Check(GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, SearchNodeLimit), Query->SearchNodeLimit, 1, 2048, TEXT("Search node limit must be 1–2048."));
	double Total = 0;
	for (const FWeightInfo& Weight : Weights)
	{
		Check(Weight.Property, Query->*Weight.Member, 0, 1, TEXT("Scoring weight must be between 0 and 1."));
		if (!Weight.bFiringOnly || IsFiring())
		{
			Total += Query->*Weight.Member;
		}
	}
	if (Total <= 0)
	{
		Issues.Add({GET_MEMBER_NAME_CHECKED(UNexusSpatialQuery, CoverageWeight), Text(TEXT("At least one active scoring weight must be greater than zero."))});
	}

	// The production compiler remains authoritative for all limits and invariants.
	FSpatialCookedQueryLease Candidate;
	const ESpatialStatus Status = Query->CookAuthoring(Candidate);
	if (Issues.IsEmpty() && Status != ESpatialStatus::Ready)
	{
		Issues.Add({NAME_None, Text(Status == ESpatialStatus::AllocationFailure ? TEXT("Could not allocate the cooked query.")
			: Status == ESpatialStatus::Capacity ? TEXT("Query exceeds a supported capacity.") : TEXT("The query could not compile. Check the query settings."))});
	}
	RefreshIssues();
}

void SSpatialQueryEditor::RefreshIssues()
{
	if (!IssueList)
	{
		return;
	}
	IssueList->ClearChildren();
	if (Issues.IsEmpty())
	{
		IssueList->AddSlot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FStyle::Brush(bValidated ? TEXT("SuccessPanel") : TEXT("ImportWarningPanel"))).Padding(9)
			[SNew(STextBlock).AutoWrapText(true).Text(StatusText()).ColorAndOpacity(StatusColor())]
		];
		return;
	}
	for (const FIssue& Issue : Issues)
	{
		IssueList->AddSlot().AutoHeight().Padding(0, 0, 0, 5)
		[
			SNew(SButton).ButtonStyle(FStyle::DangerButton()).HAlign(HAlign_Left)
			.OnClicked_Lambda([this, Field = Issue.Field] { return Reveal(Field); })
			[SNew(STextBlock).Text(Issue.Message).AutoWrapText(true).ColorAndOpacity(FStyle::Color(TEXT("Error")))]
		];
	}
}

FReply SSpatialQueryEditor::Reveal(FName Property)
{
	if (const TWeakPtr<SWidget>* Found = Fields.Find(Property))
	{
		if (const TSharedPtr<SWidget> Widget = Found->Pin())
		{
			AuthoringScroll->ScrollDescendantIntoView(Widget, true, EDescendantScrollDestination::Center);
			FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::SetDirectly);
		}
	}
	return FReply::Handled();
}

FText SSpatialQueryEditor::StatusText() const
{
	return Issues.IsEmpty() ? Text(bValidated ? TEXT("Valid configuration") : TEXT("Changes pending validation"))
		: Text(FString::Printf(TEXT("%d validation issue%s"), Issues.Num(), Issues.Num() == 1 ? TEXT("") : TEXT("s")));
}

FSlateColor SSpatialQueryEditor::StatusColor() const
{
	return FStyle::Color(!Issues.IsEmpty() ? TEXT("Error") : bValidated ? TEXT("Success") : TEXT("Warning"));
}

FReply SSpatialQueryEditor::Validate()
{
	UpdateValidation(true);
	return FReply::Handled();
}

FReply SSpatialQueryEditor::Save()
{
	UpdateValidation(true);
	if (Issues.IsEmpty())
	{
		OnSave.ExecuteIfBound();
	}
	return FReply::Handled();
}

FReply SSpatialQueryEditor::ResetDefaults()
{
	if (UNexusSpatialQuery* Query = Asset.Get())
	{
		const FScopedTransaction Transaction(NSLOCTEXT("NexusSpatial", "ResetQuery", "Reset spatial query defaults"));
		const UNexusSpatialQuery* Defaults = GetDefault<UNexusSpatialQuery>();
		Query->Modify();
		Query->PreEditChange(nullptr);
		Query->Kind = Defaults->Kind;
		Query->Radius = Defaults->Radius;
		Query->MaxPathCost = Defaults->MaxPathCost;
		Query->MinCoverage = Defaults->MinCoverage;
		Query->bAllowsNavFallback = Defaults->bAllowsNavFallback;
		for (const FWeightInfo& Weight : Weights)
		{
			Query->*Weight.Member = Defaults->*Weight.Member;
		}
		Query->CandidateLimit = Defaults->CandidateLimit;
		Query->ResultLimit = Defaults->ResultLimit;
		Query->TopK = Defaults->TopK;
		Query->RayLimit = Defaults->RayLimit;
		Query->SearchNodeLimit = Defaults->SearchNodeLimit;
		Query->PostEditChange();
		Query->MarkPackageDirty();
		UpdateValidation(true);
	}
	return FReply::Handled();
}
}
