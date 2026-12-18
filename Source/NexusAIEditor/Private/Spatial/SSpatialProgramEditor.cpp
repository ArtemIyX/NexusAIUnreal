#include "SSpatialProgramEditor.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SInvalidationPanel.h"

namespace Nexus::Spatial::Editor
{
namespace
{
using EKind = ENexusSpatialProgramStageKind;
const TCHAR* PhaseName(EProgramPhase Phase)
{
	switch (Phase)
	{
	case EProgramPhase::Generate: return TEXT("GENERATE");
	case EProgramPhase::Transform: return TEXT("TRANSFORM");
	case EProgramPhase::Measure: return TEXT("MEASURE");
	case EProgramPhase::Filter: return TEXT("FILTER");
	default: return TEXT("SCORE");
	}
}

TArray<EKind> KindsForPhase(EProgramPhase Phase)
{
	switch (Phase)
	{
	case EProgramPhase::Generate: return {EKind::GeneratePoint, EKind::GeneratePointSet, EKind::GenerateRing, EKind::GenerateGrid};
	case EProgramPhase::Transform: return {EKind::Offset, EKind::Deduplicate, EKind::Project};
	case EProgramPhase::Measure: return {EKind::MeasureDistance, EKind::MeasureHeight, EKind::MeasurePathDistance, EKind::MeasureVisibility, EKind::MeasureCustom};
	case EProgramPhase::Filter: return {EKind::BeginAll, EKind::BeginAny, EKind::BeginNot, EKind::FilterRange};
	default: return {EKind::Score};
	}
}

const EProgramPhase Phases[] = {EProgramPhase::Generate, EProgramPhase::Transform, EProgramPhase::Measure, EProgramPhase::Filter, EProgramPhase::Score};
}

void SSpatialProgramEditor::Construct(const FArguments& Arguments)
{
	Asset = Arguments._Asset;
	OnSave = Arguments._OnSave;
	if (Branch() && !Branch()->Stages.IsEmpty())
	{
		Selection = ESelection::Stage;
		SelectedId = Branch()->Stages[0].Id;
	}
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
				+ SSplitter::Slot().Value(0.15F).MinSize(170)[Dock(Text(TEXT("Query structure")), MakeStructure())]
				+ SSplitter::Slot().Value(0.63F).MinSize(300)[MakeGraphWorkspace()]
				+ SSplitter::Slot().Value(0.22F).MinSize(255)[Dock(Text(TEXT("Details")), MakeDetails())]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(FMargin(12, 5))
				[SNew(STextBlock).Text(this, &SSpatialProgramEditor::StatusText).ColorAndOpacity(this, &SSpatialProgramEditor::StatusColor)]
			]
		]
	];
	UpdateValidation(true);
	RebuildStructure();
	RebuildPalette();
	RebuildGraph();
	RebuildInspector();
	RebuildTests();
	RebuildValidation();
	RegisterActiveTimer(0.05F, FWidgetActiveTimerDelegate::CreateLambda([this, Attempts = 0](double, float) mutable
	{
		if (GraphViewport && GraphViewport->GetCachedGeometry().GetLocalSize().X > 0)
		{
			static_cast<void>(FitGraph());
			SetGraphZoom(FMath::Max(Zoom, 0.8F));
			return EActiveTimerReturnType::Stop;
		}
		return ++Attempts < 3 ? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
	}));
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeToolbar()
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(12, 7))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(Text(TEXT("Save")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::Save))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
		[Button(Text(TEXT("Undo")), FOnClicked::CreateLambda([] { if (GEditor) { GEditor->UndoTransaction(); } return FReply::Handled(); }))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
		[Button(Text(TEXT("Redo")), FOnClicked::CreateLambda([] { if (GEditor) { GEditor->RedoTransaction(); } return FReply::Handled(); }))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(Text(TEXT("Validate Query")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::Validate), true)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[Button(Text(TEXT("Run Tests")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::RunTests, false))]
		+ SHorizontalBox::Slot().AutoWidth()
		[Button(Text(TEXT("Query Settings")), FOnClicked::CreateLambda([this] { Select(ESelection::Settings, 0); return FReply::Handled(); }))]
		+ SHorizontalBox::Slot().FillWidth(1)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(STextBlock).Text(this, &SSpatialProgramEditor::StatusText).ColorAndOpacity(this, &SSpatialProgramEditor::StatusColor)]
	];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeAssetHeader()
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(16, 11))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
		[SNew(SBox).WidthOverride(40).HeightOverride(40)[SNew(SImage).Image(FStyle::Get().GetBrush(TEXT("ClassThumbnail.NexusSpatialQueryProgram")))]]
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(Asset->GetName()) : FText::GetEmpty(); }).Font(FStyle::Font(TEXT("AssetTitle")))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
			[SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(Asset->GetPathName()) : FText::GetEmpty(); }).ColorAndOpacity(FStyle::Color(TEXT("Muted")))]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Hint(Text(TEXT("Definition")))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
			[SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("ID %lld · Revision %lld"), Asset->QueryId, Asset->Revision)) : FText::GetEmpty(); })]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("%d branches · %d inputs"), Asset->Branches.Num(), Asset->Inputs.Num())) : FText::GetEmpty(); }).ColorAndOpacity(FStyle::Color(TEXT("Muted")))]
	];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeAddMenu(FText Caption, FOnGetContent Content, float WrapWidth)
{
	static const FButtonStyle CompactStyle = []
	{
		FButtonStyle Style = *FStyle::Button();
		Style.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
		return Style;
	}();
	return SNew(SComboButton).ButtonStyle(&CompactStyle).HasDownArrow(false).ContentPadding(FMargin(6, 6))
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnGetMenuContent(MoveTemp(Content))
		.ButtonContent()
		[
			SNew(STextBlock).Text(MoveTemp(Caption)).WrapTextAt(WrapWidth).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
				.Justification(ETextJustify::Center).Font_Lambda([this, WrapWidth]
				{
					return WrapWidth > 0 ? GraphFont(false) : FAppStyle::GetFontStyle(TEXT("NormalFont"));
				}).ColorAndOpacity(FStyle::Color(TEXT("Text")))
		];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeStructure()
{
	const TSharedRef<SWidget> InputAdd = MakeAddMenu(Text(TEXT("+")), FOnGetContent::CreateLambda([this]
	{
		return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(5)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2)[Button(Text(TEXT("Point")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddContextInput, EInput::Point))]
			+ SVerticalBox::Slot().AutoHeight().Padding(2)[Button(Text(TEXT("Point Set")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddContextInput, EInput::PointSet))]
			+ SVerticalBox::Slot().AutoHeight().Padding(2)[Button(Text(TEXT("Scalar")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddContextInput, EInput::Scalar))]
		];
	}));
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(0.56F).Padding(8, 8, 8, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[Header(Text(TEXT("Branches")), Button(Text(TEXT("+")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddBranch)))]
			+ SVerticalBox::Slot().FillHeight(0.46F)
			[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(BranchList, SVerticalBox)]]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 9, 0, 0)[Header(Text(TEXT("Context inputs")), InputAdd)]
			+ SVerticalBox::Slot().FillHeight(0.54F)
			[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(InputList, SVerticalBox)]]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[Header(Text(TEXT("Stage palette")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 5)
		[
			SNew(SSearchBox).Style(FStyle::Search()).HintText(Text(TEXT("Find a stage...")))
			.DelayChangeNotificationsWhileTyping(false)
			.OnTextChanged_Lambda([this](const FText& Search)
			{
				const FString Filter = Search.ToString().TrimStartAndEnd();
				if (PaletteFilter != Filter)
				{
					PaletteFilter = Filter;
					RebuildPalette();
				}
			})
		]
		+ SVerticalBox::Slot().FillHeight(0.44F).Padding(8, 0, 8, 8)
		[
			SNew(SInvalidationPanel)
			[
				SAssignNew(PaletteList, SListView<FPaletteItem>)
					.ListItemsSource(&VisiblePaletteItems).SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SSpatialProgramEditor::MakePaletteRow)
					.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
			]
		];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeRow(FText Caption, FText Detail, TAttribute<bool> Selected, FOnClicked Action)
{
	return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).Padding(1)
		.BorderBackgroundColor_Lambda([Selected] { return FStyle::Color(Selected.Get(false) ? TEXT("Accent") : TEXT("Outline")); })
		[
			SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Fill).ContentPadding(FMargin(8, 6))
			.ButtonColorAndOpacity_Lambda([Selected] { return Selected.Get(false) ? FStyle::Color(TEXT("Selection")) : FLinearColor::White; })
			.OnClicked(MoveTemp(Action))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(MoveTemp(Caption)).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)[Hint(MoveTemp(Detail))]
			]
		];
}

void SSpatialProgramEditor::RebuildStructure()
{
	BranchList->ClearChildren();
	InputList->ClearChildren();
	if (!Asset.IsValid())
	{
		return;
	}
	for (int32 Index = 0; Index < Asset->Branches.Num(); ++Index)
	{
		const FNexusSpatialProgramBranch& Entry = Asset->Branches[Index];
		BranchList->AddSlot().AutoHeight().Padding(0, 2)
		[
			MakeRow(Entry.Label.IsNone() ? Text(FString::Printf(TEXT("Branch %d"), Index + 1)) : FText::FromName(Entry.Label),
				Text(FString::Printf(TEXT("%s · %d stages"), Index == 0 ? TEXT("Primary") : TEXT("Fallback"), Entry.Stages.Num())),
				TAttribute<bool>::CreateLambda([this, Index] { return BranchIndex == Index; }),
				FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectBranch, Index))
		];
	}
	for (const FNexusSpatialProgramInput& Entry : Asset->Inputs)
	{
		const int64 Id = Entry.Id;
		InputList->AddSlot().AutoHeight().Padding(0, 2)
		[
			MakeRow(FText::FromName(Entry.Label), Text(FString::Printf(TEXT("%s · ID %lld"), *InputKindName(Entry.Kind).ToString(), Id)),
				TAttribute<bool>::CreateLambda([this, Id] { return Selection == ESelection::Input && SelectedId == Id; }),
				FOnClicked::CreateLambda([this, Id] { Select(ESelection::Input, Id); return FReply::Handled(); }))
		];
	}
	if (Asset->Branches.IsEmpty())
	{
		BranchList->AddSlot().AutoHeight().Padding(8)[Hint(Text(TEXT("Add a branch to start authoring.")))];
	}
	if (Asset->Inputs.IsEmpty())
	{
		InputList->AddSlot().AutoHeight().Padding(8)[Hint(Text(TEXT("Add typed context inputs.")))];
	}
}

void SSpatialProgramEditor::RebuildPalette()
{
	if (!PaletteList)
	{
		return;
	}
	if (PaletteItems.IsEmpty())
	{
		for (EProgramPhase Phase : Phases)
		{
			PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{Phase, Text(PhaseName(Phase)), {}, true}));
			for (EKind Kind : KindsForPhase(Phase))
			{
				PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{Phase, StageName(Kind), Kind}));
			}
			PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{Phase, Text(TEXT("No matching stages")), {}}));
		}
	}
	VisiblePaletteItems.Reset();
	bool bHasMatch = false;
	for (const FPaletteItem& Item : PaletteItems)
	{
		if (Item->bHeading)
		{
			VisiblePaletteItems.Add(Item);
			bHasMatch = false;
		}
		else if (Item->Kind.IsSet())
		{
			if (PaletteFilter.IsEmpty() || Item->Caption.ToString().Contains(PaletteFilter, ESearchCase::IgnoreCase))
			{
				VisiblePaletteItems.Add(Item);
				bHasMatch = true;
			}
		}
		else if (!bHasMatch)
		{
			VisiblePaletteItems.Add(Item);
		}
	}
	PaletteList->RequestListRefresh();
	PaletteList->ScrollToTop();
}

TSharedRef<SButton> SSpatialProgramEditor::MakePaletteButton(const FPaletteEntry& Entry)
{
	const EKind Kind = Entry.Kind.GetValue();
	return SNew(SButton).ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
		.HAlign(HAlign_Left).VAlign(VAlign_Center).ContentPadding(FMargin(8, 5))
		.OnClicked(FOnClicked::CreateSP(this, &SSpatialProgramEditor::ActivatePaletteStage, Kind))
		.ToolTipText(Entry.Caption)
		[
			SNew(STextBlock).Text(Entry.Caption).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.ColorAndOpacity(FStyle::Color(TEXT("Text")))
		];
}

TSharedRef<ITableRow> SSpatialProgramEditor::MakePaletteRow(FPaletteItem Item, const TSharedRef<STableViewBase>& Owner)
{
	const TSharedRef<SWidget> Content = Item->Kind.IsSet()
		? StaticCastSharedRef<SWidget>(MakePaletteButton(*Item))
		: StaticCastSharedRef<SWidget>(SNew(SBorder).BorderImage(FStyle::Brush(Item->bHeading ? TEXT("CategoryHeader") : TEXT("Chrome")))
			.Padding(FMargin(7, 5))[Hint(Item->Caption)]);
	return SNew(STableRow<FPaletteItem>, Owner).Style(FStyle::Row()).ShowSelection(false).Padding(0)
		[SNew(SBox).MinDesiredHeight(29)[Content]];
}

FReply SSpatialProgramEditor::ActivatePaletteStage(EKind Kind)
{
	const FNexusSpatialProgramStage* Selected = Selection == ESelection::Stage ? Stage(SelectedId) : nullptr;
	const int64 Group = Selected && IsGroup(Selected->Kind) && PhaseOf(Kind) == EProgramPhase::Filter ? Selected->Id : 0;
	return AddProgramStage(Kind, Group);
}

#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SButton> SSpatialProgramEditor::MakePaletteButtonForAutomation(EKind Kind)
{
	for (const FPaletteItem& Item : VisiblePaletteItems)
	{
		if (Item->Kind.IsSet() && Item->Kind.GetValue() == Kind)
		{
			return MakePaletteButton(*Item);
		}
	}
	return {};
}

void SSpatialProgramEditor::FlushRefreshForAutomation()
{
	if (bRefreshQueued)
	{
		static_cast<void>(RefreshDeferred(0, 0));
	}
}
#endif

TSharedRef<SWidget> SSpatialProgramEditor::MakeStageMenu(EProgramPhase Phase, int64 ParentGroup)
{
	const TSharedRef<SVerticalBox> Menu = SNew(SVerticalBox);
	for (EKind Kind : KindsForPhase(Phase))
	{
		Menu->AddSlot().AutoHeight().Padding(2)
		[
			Button(StageName(Kind), FOnClicked::CreateLambda([this, Kind, ParentGroup]
			{
				FSlateApplication::Get().DismissAllMenus();
				return AddProgramStage(Kind, ParentGroup);
			}))
		];
	}
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(5)[Menu];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeDetails()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SAssignNew(InspectorScroll, SScrollBox)
			+ SScrollBox::Slot().Padding(12)[SAssignNew(InspectorContent, SBox)]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(9)[SAssignNew(InspectorFooter, SBox)]]
		+ SVerticalBox::Slot().AutoHeight().MaxHeight(160)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Header(Text(TEXT("VALIDATION")))]
			+ SVerticalBox::Slot().AutoHeight().MaxHeight(118)
			[SNew(SScrollBox)+SScrollBox::Slot().Padding(10, 5)[SAssignNew(ValidationContent, SVerticalBox)]]
		];
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeTests()
{
	const TSharedRef<SWidget> Actions = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0)[Button(Text(TEXT("+ Add Test")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddTest))]
		+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Run Tests")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::RunTests, false))];
	return Dock(Text(TEXT("Saved test cases")),
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.39F)[Hint(Text(TEXT("Test case")))]
			+ SHorizontalBox::Slot().FillWidth(0.2F)[Hint(Text(TEXT("Expected")))]
			+ SHorizontalBox::Slot().FillWidth(0.24F)[Hint(Text(TEXT("Expected winner (m)")))]
			+ SHorizontalBox::Slot().FillWidth(0.17F)[Hint(Text(TEXT("Status")))]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[SNew(SScrollBox)+SScrollBox::Slot().Padding(8, 0)[SAssignNew(TestsContent, SVerticalBox)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 4)[Hint(Text(TEXT("Saved cases execute the cooked program using deterministic typed inputs.")))],
		Actions);
}

void SSpatialProgramEditor::RebuildTests()
{
	TestsContent->ClearChildren();
	if (!Asset.IsValid())
	{
		return;
	}
	for (int32 Index = 0; Index < Asset->TestCases.Num(); ++Index)
	{
		const FNexusSpatialProgramTestCase& Entry = Asset->TestCases[Index];
		const FTestReport* Report = TestReports.Find(Index);
		TestsContent->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Fill).ContentPadding(FMargin(6, 4))
			.ButtonColorAndOpacity_Lambda([this, Index] { return Selection == ESelection::Test && SelectedId == Index ? FStyle::Color(TEXT("Selection")) : FLinearColor::White; })
			.OnClicked_Lambda([this, Index] { Select(ESelection::Test, Index); return FReply::Handled(); })
			.ToolTipText(Report ? Text(Report->Detail) : Text(TEXT("Select to configure this test.")))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.39F)[SNew(STextBlock).Text(FText::FromName(Entry.Label)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
				+ SHorizontalBox::Slot().FillWidth(0.2F)[Hint(Text(Entry.ExpectedStatus == ENexusSpatialProgramExpectedStatus::Ready ? TEXT("Ready") : TEXT("Empty")))]
				+ SHorizontalBox::Slot().FillWidth(0.24F)[Hint(Entry.bCheckWinner ? Text(FString::Printf(TEXT("%.2f, %.2f, %.2f"), Entry.ExpectedWinner.X, Entry.ExpectedWinner.Y, Entry.ExpectedWinner.Z)) : Text(TEXT("—")))]
				+ SHorizontalBox::Slot().FillWidth(0.17F)
				[Label(Text(Report ? (Report->bPassed ? TEXT("Pass") : TEXT("Fail")) : TEXT("Not run")), false,
					Report ? (Report->bPassed ? TEXT("Success") : TEXT("Error")) : TEXT("Muted"))]
			]
		];
	}
	if (Asset->TestCases.IsEmpty())
	{
		TestsContent->AddSlot().AutoHeight().Padding(8)[Hint(Text(TEXT("Add a test case to check expected query results.")))];
	}
}

const FNexusSpatialProgramBranch* SSpatialProgramEditor::Branch() const
{
	return Asset.IsValid() && Asset->Branches.IsValidIndex(BranchIndex) ? &Asset->Branches[BranchIndex] : nullptr;
}

const FNexusSpatialProgramStage* SSpatialProgramEditor::Stage(int64 Id) const
{
	const auto* Current = Branch();
	return Current ? Current->Stages.FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; }) : nullptr;
}

const FNexusSpatialProgramInput* SSpatialProgramEditor::Input(int64 Id) const
{
	return Asset.IsValid() ? Asset->Inputs.FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; }) : nullptr;
}

void SSpatialProgramEditor::Select(ESelection Kind, int64 Id)
{
	if (Selection == Kind && SelectedId == Id)
	{
		return;
	}
	const int64 PreviousStage = Selection == ESelection::Stage ? SelectedId : 0;
	Selection = Kind;
	SelectedId = Id;
	for (const int64 StageId : {PreviousStage, Kind == ESelection::Stage ? Id : int64(0)})
	{
		if (const auto* Node = GraphNodes.Find(StageId))
		{
			if (const TSharedPtr<SWidget> Widget = Node->Pin())
			{
				Widget->Invalidate(EInvalidateWidgetReason::Paint);
			}
		}
	}
	ActionNotice = FText::GetEmpty();
	FocusField = NAME_None;
	RequestRefresh(false);
}

FReply SSpatialProgramEditor::SelectBranch(int32 Index)
{
	if (Asset.IsValid() && Asset->Branches.IsValidIndex(Index))
	{
		BranchIndex = Index;
		Selection = Branch()->Stages.IsEmpty() ? ESelection::Settings : ESelection::Stage;
		SelectedId = Branch()->Stages.IsEmpty() ? 0 : Branch()->Stages[0].Id;
		bRevealGraphSelection = true;
		RequestRefresh();
	}
	return FReply::Handled();
}

void SSpatialProgramEditor::Edit(FText TransactionLabel, FName Property, TFunction<bool(UNexusSpatialQueryProgram&)> Change)
{
	if (UNexusSpatialQueryProgram* Query = Asset.Get())
	{
		FScopedTransaction Transaction(MoveTemp(TransactionLabel));
		FProperty* Changed = FindFProperty<FProperty>(UNexusSpatialQueryProgram::StaticClass(), Property);
		Query->Modify(false);
		Query->PreEditChange(Changed);
		ActionNotice = FText::GetEmpty();
		if (!Change(*Query))
		{
			Transaction.Cancel();
			if (ActionNotice.IsEmpty())
			{
				ActionNotice = Text(TEXT("This operation is unavailable for the current selection."));
			}
			return;
		}
		FPropertyChangedEvent Event(Changed, EPropertyChangeType::ValueSet);
		Query->PostEditChangeProperty(Event);
		Query->MarkPackageDirty();
		TestReports.Reset();
		UpdateValidation(false);
		RequestRefresh();
	}
}

void SSpatialProgramEditor::EditStage(FName, int64 StageId, TFunction<void(FNexusSpatialProgramStage&)> Change)
{
	Edit(Text(TEXT("Edit query stage")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches),
		[this, StageId, Change = MoveTemp(Change)](UNexusSpatialQueryProgram& Query)
		{
			if (Query.Branches.IsValidIndex(BranchIndex))
			{
				if (auto* Entry = Query.Branches[BranchIndex].Stages.FindByPredicate([StageId](const auto& Candidate) { return Candidate.Id == StageId; }))
				{
					Change(*Entry);
					return true;
				}
			}
			return false;
		});
}

void SSpatialProgramEditor::EditTest(int32 Index, TFunction<void(FNexusSpatialProgramTestCase&)> Change)
{
	Edit(Text(TEXT("Edit query test case")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, TestCases),
		[Index, Change = MoveTemp(Change)](UNexusSpatialQueryProgram& Query)
		{
			if (!Query.TestCases.IsValidIndex(Index))
			{
				return false;
			}
			Change(Query.TestCases[Index]);
			return true;
		});
}

FReply SSpatialProgramEditor::AddBranch()
{
	Edit(Text(TEXT("Add query branch")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [this](UNexusSpatialQueryProgram& Query)
	{
		if (Query.Branches.Num() >= static_cast<int32>(FSpatialProgramLimits::MaxBranches))
		{
			ActionNotice = Text(TEXT("The query has reached the branch limit."));
			return false;
		}
		BranchIndex = Query.Branches.AddDefaulted();
		Query.Branches.Last().Label = FName(*FString::Printf(TEXT("Branch %d"), BranchIndex + 1));
		Selection = ESelection::Settings;
		SelectedId = 0;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::AddContextInput(EInput Kind)
{
	FSlateApplication::Get().DismissAllMenus();
	Edit(Text(TEXT("Add context input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs), [this, Kind](UNexusSpatialQueryProgram& Query)
	{
		const int64 Id = AddInput(Query, Kind);
		if (Id == 0)
		{
			ActionNotice = Text(TEXT("The query has reached the context input limit."));
			return false;
		}
		Selection = ESelection::Input;
		SelectedId = Id;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::AddProgramStage(EKind Kind, int64 ParentGroup)
{
	Edit(Text(TEXT("Add query stage")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [this, Kind, ParentGroup](UNexusSpatialQueryProgram& Query)
	{
		const int64 Id = AddStage(Query, BranchIndex, Kind, ParentGroup);
		if (Id == 0)
		{
			ActionNotice = !Query.Branches.IsValidIndex(BranchIndex) ? Text(TEXT("Add a branch before adding stages."))
				: Text(TEXT("Cannot add this stage: stage or filter group capacity has been reached."));
			return false;
		}
		Selection = ESelection::Stage;
		SelectedId = Id;
		bRevealGraphSelection = true;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::DeleteSelected()
{
	switch (Selection)
	{
	case ESelection::Stage:
		Edit(Text(TEXT("Delete query stage")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [this](UNexusSpatialQueryProgram& Query)
		{
			const bool bRemoved = RemoveStage(Query, BranchIndex, SelectedId);
			if (bRemoved)
			{
				SelectedId = 0;
				Selection = ESelection::Settings;
			}
			return bRemoved;
		});
		break;
	case ESelection::Input:
		Edit(Text(TEXT("Delete context input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs), [this](UNexusSpatialQueryProgram& Query)
		{
			const int32 Removed = Query.Inputs.RemoveAll([this](const auto& Entry) { return Entry.Id == SelectedId; });
			Selection = ESelection::Settings;
			SelectedId = 0;
			return Removed > 0;
		});
		break;
	case ESelection::Test:
		Edit(Text(TEXT("Delete test case")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, TestCases), [this](UNexusSpatialQueryProgram& Query)
		{
			if (!Query.TestCases.IsValidIndex(static_cast<int32>(SelectedId)))
			{
				return false;
			}
			Query.TestCases.RemoveAt(static_cast<int32>(SelectedId));
			Selection = ESelection::Settings;
			SelectedId = 0;
			return true;
		});
		break;
	case ESelection::Settings:
		Edit(Text(TEXT("Delete query branch")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [this](UNexusSpatialQueryProgram& Query)
		{
			if (!Query.Branches.IsValidIndex(BranchIndex))
			{
				return false;
			}
			Query.Branches.RemoveAt(BranchIndex);
			BranchIndex = FMath::Max(0, BranchIndex - 1);
			return true;
		});
		break;
	}
	return FReply::Handled();
}

FReply SSpatialProgramEditor::MoveSelected(int32 Direction)
{
	Edit(Text(TEXT("Reorder query stage")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches),
		[this, Direction](UNexusSpatialQueryProgram& Query)
		{
			if (!MoveStage(Query, BranchIndex, SelectedId, Direction))
			{
				ActionNotice = Text(TEXT("Stages can only move within the same phase and filter group."));
				return false;
			}
			return true;
		});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::MoveBranch(int32 Direction)
{
	Edit(Text(TEXT("Reorder query branch")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), [this, Direction](UNexusSpatialQueryProgram& Query)
	{
		if (!Query.Branches.IsValidIndex(BranchIndex) || !Query.Branches.IsValidIndex(BranchIndex + Direction))
		{
			return false;
		}
		Query.Branches.Swap(BranchIndex, BranchIndex + Direction);
		BranchIndex += Direction;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::AddTest()
{
	Edit(Text(TEXT("Add query test case")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, TestCases), [this](UNexusSpatialQueryProgram& Query)
	{
		constexpr int32 MaxSavedCases = 16;
		if (Query.TestCases.Num() >= MaxSavedCases)
		{
			ActionNotice = Text(TEXT("The query has reached the saved test case limit."));
			return false;
		}
		SelectedId = Query.TestCases.AddDefaulted();
		auto& Entry = Query.TestCases.Last();
		Entry.Label = FName(*FString::Printf(TEXT("Test %d"), Query.TestCases.Num()));
		SyncTestBindings(Query, Entry);
		Selection = ESelection::Test;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::RunTests(bool bSelectedOnly)
{
	if (Asset.IsValid())
	{
		UpdateValidation(true);
		for (int32 Index = 0; Index < Asset->TestCases.Num(); ++Index)
		{
			if (!bSelectedOnly || (Selection == ESelection::Test && SelectedId == Index))
			{
				FTestReport Report;
				Report.bPassed = Asset->RunTestCase(Index, Report.Detail);
				TestReports.Add(Index, MoveTemp(Report));
			}
		}
		RequestRefresh();
	}
	return FReply::Handled();
}

FReply SSpatialProgramEditor::Validate()
{
	UpdateValidation(true);
	RequestRefresh();
	return FReply::Handled();
}

FReply SSpatialProgramEditor::Save()
{
	UpdateValidation(true);
	RequestRefresh();
	if (Issues.IsEmpty())
	{
		OnSave.ExecuteIfBound();
	}
	return FReply::Handled();
}

void SSpatialProgramEditor::NormalizeSelection()
{
	if (!Asset.IsValid())
	{
		return;
	}
	BranchIndex = FMath::Clamp(BranchIndex, 0, FMath::Max(0, Asset->Branches.Num() - 1));
	if ((Selection == ESelection::Stage && !Stage(SelectedId)) ||
		(Selection == ESelection::Input && !Input(SelectedId)) ||
		(Selection == ESelection::Test && !Asset->TestCases.IsValidIndex(static_cast<int32>(SelectedId))))
	{
		Selection = ESelection::Settings;
		SelectedId = 0;
	}
}

void SSpatialProgramEditor::Refresh()
{
	TestReports.Reset();
	UpdateValidation(true);
	RequestRefresh();
}

void SSpatialProgramEditor::RequestRefresh(bool bAll)
{
	bRebuildAll |= bAll;
	if (!bRefreshQueued)
	{
		bRefreshQueued = true;
		RegisterActiveTimer(0, FWidgetActiveTimerDelegate::CreateSP(this, &SSpatialProgramEditor::RefreshDeferred));
	}
}

EActiveTimerReturnType SSpatialProgramEditor::RefreshDeferred(double, float)
{
	bRefreshQueued = false;
	NormalizeSelection();
	if (bRebuildAll)
	{
		RebuildStructure();
		RebuildGraph();
		RebuildTests();
		RebuildValidation();
	}
	bRebuildAll = false;
	if (bRevealGraphSelection && Selection == ESelection::Stage)
	{
		if (const auto* Node = GraphNodes.Find(SelectedId))
		{
			if (const auto Widget = Node->Pin())
			{
				GraphHorizontal->ScrollDescendantIntoView(Widget, true);
				GraphVertical->ScrollDescendantIntoView(Widget, true);
			}
		}
	}
	bRevealGraphSelection = false;
	RebuildInspector();
	if (!FocusField.IsNone())
	{
		if (const auto* Field = InspectorFields.Find(FocusField))
		{
			if (const auto Widget = Field->Pin())
			{
				InspectorScroll->ScrollDescendantIntoView(Widget, true, EDescendantScrollDestination::Center);
				FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::SetDirectly);
			}
		}
		FocusField = NAME_None;
	}
	return EActiveTimerReturnType::Stop;
}

void SSpatialProgramEditor::UpdateValidation(bool bExplicit)
{
	Issues = Asset.IsValid() ? ValidateProgram(*Asset) : TArray<FProgramIssue>{};
	InvalidStagesByBranch.Reset();
	for (const FProgramIssue& Issue : Issues)
	{
		if (Issue.StageId != 0 && Issue.Branch != INDEX_NONE)
		{
			InvalidStagesByBranch.FindOrAdd(Issue.Branch).Add(Issue.StageId);
		}
	}
	ActionNotice = FText::GetEmpty();
	bValidated = bExplicit;
}

void SSpatialProgramEditor::RebuildValidation()
{
	ValidationContent->ClearChildren();
	if (Issues.IsEmpty())
	{
		ValidationContent->AddSlot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FStyle::Brush(bValidated ? TEXT("SuccessPanel") : TEXT("ImportWarningPanel"))).Padding(8)
			[SNew(STextBlock).Text(StatusText()).ColorAndOpacity(StatusColor()).AutoWrapText(true)]
		];
	}
	for (const FProgramIssue& Issue : Issues)
	{
		ValidationContent->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SButton).ButtonStyle(FStyle::DangerButton()).HAlign(HAlign_Left)
			.OnClicked_Lambda([this, Issue] { return RevealIssue(Issue); })
			[SNew(STextBlock).Text(Issue.Message).ColorAndOpacity(FStyle::Color(TEXT("Error"))).AutoWrapText(true)]
		];
	}
}

FReply SSpatialProgramEditor::RevealIssue(const FProgramIssue& Issue)
{
	if (Issue.Branch != INDEX_NONE && Asset.IsValid() && Asset->Branches.IsValidIndex(Issue.Branch))
	{
		BranchIndex = Issue.Branch;
		Selection = Issue.StageId != 0 ? ESelection::Stage : ESelection::Settings;
		SelectedId = Issue.StageId;
		bRevealGraphSelection = true;
	}
	else
	{
		Selection = ESelection::Settings;
		SelectedId = 0;
	}
	FocusField = Issue.Field;
	RequestRefresh();
	return FReply::Handled();
}

FText SSpatialProgramEditor::StatusText() const
{
	if (!ActionNotice.IsEmpty())
	{
		return ActionNotice;
	}
	return Issues.IsEmpty() ? Text(bValidated ? TEXT("Valid graph") : TEXT("Changes pending validation"))
		: Text(FString::Printf(TEXT("%d validation issue%s"), Issues.Num(), Issues.Num() == 1 ? TEXT("") : TEXT("s")));
}

FSlateColor SSpatialProgramEditor::StatusColor() const
{
	return FStyle::Color(!ActionNotice.IsEmpty() ? TEXT("Warning") : !Issues.IsEmpty() ? TEXT("Error") : bValidated ? TEXT("Success") : TEXT("Warning"));
}

FReply SSpatialProgramEditor::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Delete && Selection != ESelection::Settings)
	{
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
		if (!Focused || (!Focused->GetTypeAsString().Contains(TEXT("EditableText")) && !Focused->GetTypeAsString().Contains(TEXT("NumericEntry"))))
		{
			return DeleteSelected();
		}
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}
}
