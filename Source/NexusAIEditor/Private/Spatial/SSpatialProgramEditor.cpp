#include "SSpatialProgramEditor.h"
#include "SSpatialNativeGraph.h"
#include "Spatial/SpatialGraphNodeRegistry.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/MessageDialog.h"
#include "Algo/Count.h"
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
	FText MigrationError;
	if (!Asset.IsValid() || !Asset->EnsureAuthoringGraph(MigrationError))
	{
		// Failed migration preserves the original definition. Allow repairing it with asset details.
		FDetailsViewArgs DetailArgs;
		DetailArgs.bAllowSearch = true;
		const TSharedRef<IDetailsView> Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(DetailArgs);
		Details->SetObject(Asset.Get());
		if (MigrationError.IsEmpty())
		{
			MigrationError = Text(TEXT("The query asset is unavailable."));
		}
		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(8)
			[SNew(STextBlock).Text(MigrationError).ColorAndOpacity(FStyle::Color(TEXT("Error"))).AutoWrapText(true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(8)
			[Hint(Text(Asset.IsValid() && Asset->AuthoringGraph.Version != 0
				? TEXT("Open the asset with a compatible version of Nexus AI.")
				: TEXT("Repair the legacy authoring data, save it and reopen the editor to migrate the query.")))]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(8)
			[
				SNew(SHorizontalBox).IsEnabled(Asset.IsValid())
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
				[Button(Text(TEXT("Save")), FOnClicked::CreateLambda([this] { OnSave.ExecuteIfBound(); return FReply::Handled(); }))]
				+ SHorizontalBox::Slot().AutoWidth()
				[Button(Text(TEXT("Import JSON")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ImportJson))]
			]
			+ SVerticalBox::Slot().FillHeight(1)[Details]
		];
		return;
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
				+ SSplitter::Slot().Value(0.20F).MinSize(220)[Dock(Text(TEXT("Query workspace")), MakeStructure())]
				+ SSplitter::Slot().Value(0.56F).MinSize(300)[MakeGraphWorkspace()]
				+ SSplitter::Slot().Value(0.24F).MinSize(285)[Dock(Text(TEXT("Details")), MakeDetails())]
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
	NativeGraph->SetIssues(Issues);
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeToolbar()
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(12, 7))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(Text(TEXT("Save")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::Save))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Button(Text(TEXT("Import JSON")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ImportJson))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[Button(Text(TEXT("Export JSON")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ExportJson))]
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
		[SNew(STextBlock).Text_Lambda([this] { return Asset.IsValid() ? Text(FString::Printf(TEXT("%d branches · %d inputs"), Algo::CountIf(Asset->AuthoringGraph.Nodes, [](const FNexusSpatialGraphNode& Node) { return Node.Kind == ENexusSpatialGraphNodeKind::Branch; }), Asset->Inputs.Num())) : FText::GetEmpty(); }).ColorAndOpacity(FStyle::Color(TEXT("Muted")))]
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
				.Justification(ETextJustify::Center).Font(FAppStyle::GetFontStyle(TEXT("NormalFont"))).ColorAndOpacity(FStyle::Color(TEXT("Text")))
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
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 5)
		[
			SNew(SSearchBox).Tag(TEXT("SpatialBindingSearch")).Style(FStyle::Search()).HintText(Text(TEXT("Find input or variable...")))
			.DelayChangeNotificationsWhileTyping(false)
			.OnTextChanged_Lambda([this](const FText& Search)
			{
				BindingFilter = Search.ToString().TrimStartAndEnd();
				RebuildStructure();
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0)[Header(Text(TEXT("Query inputs")), InputAdd)]
		+ SVerticalBox::Slot().FillHeight(0.29F).Padding(8, 0)
		[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(InputList, SVerticalBox)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 0)[Header(Text(TEXT("Intermediate variables")))]
		+ SVerticalBox::Slot().FillHeight(0.28F).Padding(8, 0)
		[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(VariableList, SVerticalBox)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 0)
		[Header(Text(TEXT("Branches")), Button(Text(TEXT("+")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::AddBranch)))]
		+ SVerticalBox::Slot().FillHeight(0.15F).Padding(8, 0)
		[SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(BranchList, SVerticalBox)]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[Header(Text(TEXT("Stage palette")))]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 5)
		[
			SNew(SSearchBox).Tag(TEXT("SpatialStagePaletteSearch")).Style(FStyle::Search()).HintText(Text(TEXT("Find a stage...")))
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
		+ SVerticalBox::Slot().FillHeight(0.28F).Padding(8, 0, 8, 8)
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
	VariableList->ClearChildren();
	if (!Asset.IsValid())
	{
		return;
	}
	const TArray<FGuid> Branches = OrderedBranches();
	for (int32 Index = 0; Index < Branches.Num(); ++Index)
	{
		const FGuid Id = Branches[Index];
		const FNexusSpatialGraphNode* Entry = GraphNode(Id);
		BranchList->AddSlot().AutoHeight().Padding(0, 2)
		[
			MakeRow(Entry->Label.IsNone() ? Text(FString::Printf(TEXT("Branch %d"), Index + 1)) : FText::FromName(Entry->Label),
				Text(Index == 0 ? TEXT("Primary") : TEXT("Fallback")),
				TAttribute<bool>::CreateLambda([this, Id] { return SelectedGraphId == Id; }),
				FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectGraphNode, Id))
		];
	}
	for (const FNexusSpatialGraphNode& Entry : Asset->AuthoringGraph.Nodes)
	{
		if (Entry.Kind != ENexusSpatialGraphNodeKind::Branch || Branches.Contains(Entry.Id))
		{
			continue;
		}
		const FGuid Id = Entry.Id;
		BranchList->AddSlot().AutoHeight().Padding(0, 2)
		[
			MakeRow(Entry.Label.IsNone() ? Text(TEXT("Branch")) : FText::FromName(Entry.Label), Text(TEXT("Unconnected branch")),
				TAttribute<bool>::CreateLambda([this, Id] { return SelectedGraphId == Id; }),
				FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectGraphNode, Id))
		];
	}
	for (const EInput Kind : {EInput::Point, EInput::PointSet, EInput::Scalar})
	{
		const FText KindName = InputKindName(Kind);
		InputList->AddSlot().AutoHeight().Padding(0, 4)[Hint(KindName)];
		bool bMatched = false;
		for (const FNexusSpatialProgramInput& Entry : Asset->Inputs)
		{
			if (Entry.Kind != Kind || (!BindingFilter.IsEmpty() && !Entry.Label.ToString().Contains(BindingFilter) && !KindName.ToString().Contains(BindingFilter)))
			{
				continue;
			}
			bMatched = true;
			const int64 Id = Entry.Id;
			const TArray<FGuid> Consumers = GetInputConsumers(*Asset.Get(), Id);
			InputList->AddSlot().AutoHeight().Padding(0, 2)
			[
				MakeRow(FText::FromName(Entry.Label), Text(FString::Printf(TEXT("%d uses"), Consumers.Num())),
					TAttribute<bool>::CreateLambda([this, Id, Consumers] { return (Selection == ESelection::Input && SelectedId == Id) || Consumers.Contains(SelectedGraphId); }),
					FOnClicked::CreateLambda([this, Id] { Select(ESelection::Input, Id); return FReply::Handled(); }))
			];
		}
		if (!bMatched)
		{
			InputList->AddSlot().AutoHeight().Padding(4, 2)[Hint(Text(TEXT("No inputs")))];
		}
	}

	const TArray<FMeasurementVariable> Variables = GetMeasurementVariables(*Asset.Get());
	TArray<FGuid> VariableBranches = Branches;
	for (const FMeasurementVariable& Variable : Variables)
	{
		VariableBranches.AddUnique(Variable.BranchId);
	}
	for (const FGuid BranchId : VariableBranches)
	{
		VariableList->AddSlot().AutoHeight().Padding(0, 4)[Hint(BranchLabel(BranchId))];
		bool bMatched = false;
		for (const FMeasurementVariable& Variable : Variables)
		{
			if (Variable.BranchId != BranchId || (!BindingFilter.IsEmpty() && !Variable.OutputName.ToString().Contains(BindingFilter) && !BranchLabel(BranchId).ToString().Contains(BindingFilter)))
			{
				continue;
			}
			bMatched = true;
			const FGuid ProducerId = Variable.NodeId;
			VariableList->AddSlot().AutoHeight().Padding(0, 2)
			[
				MakeRow(FText::FromName(Variable.OutputName), Text(FString::Printf(TEXT("Scalar · %d uses"), Variable.Consumers.Num())),
					TAttribute<bool>::CreateLambda([this, ProducerId, Consumers = Variable.Consumers] { return SelectedGraphId == ProducerId || Consumers.Contains(SelectedGraphId); }),
					FOnClicked::CreateSP(this, &SSpatialProgramEditor::SelectGraphNode, ProducerId))
			];
		}
		if (!bMatched)
		{
			VariableList->AddSlot().AutoHeight().Padding(4, 2)[Hint(Text(TEXT("No variables")))];
		}
	}
	if (VariableBranches.IsEmpty())
	{
		VariableList->AddSlot().AutoHeight().Padding(4, 2)[Hint(Text(TEXT("Add a measurement stage to define a variable.")))];
	}
	if (Branches.IsEmpty())
	{
		BranchList->AddSlot().AutoHeight().Padding(8)[Hint(Text(TEXT("Connect the root fallback output to a branch.")))];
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
		TArray<FSpatialGraphNodeDescriptor> Extensions = FSpatialGraphNodeRegistry::GetRegistered();
		Extensions.StableSort([](const FSpatialGraphNodeDescriptor& Left, const FSpatialGraphNodeDescriptor& Right)
		{
			return Left.Category.ToString() < Right.Category.ToString();
		});
		FText PreviousCategory;
		for (const FSpatialGraphNodeDescriptor& Entry : Extensions)
		{
			const FText Category = Entry.Category.IsEmpty() ? Text(TEXT("C++ Extensions")) : Entry.Category;
			if (!Category.EqualTo(PreviousCategory))
			{
				if (!PreviousCategory.IsEmpty())
				{
					PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{EProgramPhase::Measure, Text(TEXT("No matching extensions")), {}}));
				}
				PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{EProgramPhase::Measure, Category, {}, true}));
				PreviousCategory = Category;
			}
			FPaletteEntry Item{PhaseOf(Entry.Defaults.Kind), Entry.Label, Entry.Defaults.Kind};
			Item.Defaults = Entry.Defaults;
			Item.ToolTip = Entry.ToolTip;
			PaletteItems.Add(MakeShared<FPaletteEntry>(MoveTemp(Item)));
		}
		if (!Extensions.IsEmpty())
		{
			PaletteItems.Add(MakeShared<FPaletteEntry>(FPaletteEntry{EProgramPhase::Measure, Text(TEXT("No matching extensions")), {}}));
		}
	}
	VisiblePaletteItems.Reset();
	bool bHasMatch = false;
	bool bCategoryMatches = false;
	for (const FPaletteItem& Item : PaletteItems)
	{
		if (Item->bHeading)
		{
			VisiblePaletteItems.Add(Item);
			bHasMatch = false;
			bCategoryMatches = Item->Caption.ToString().Contains(PaletteFilter, ESearchCase::IgnoreCase);
		}
		else if (Item->Kind.IsSet())
		{
			if (PaletteFilter.IsEmpty() || bCategoryMatches || Item->Caption.ToString().Contains(PaletteFilter, ESearchCase::IgnoreCase) || Item->ToolTip.ToString().Contains(PaletteFilter, ESearchCase::IgnoreCase))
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
	FNexusSpatialProgramStage Defaults;
	Defaults.Kind = Entry.Kind.GetValue();
	Defaults.Label = FName(*StageName(Defaults.Kind).ToString());
	Defaults.MetricSlot = -1;
	if (Entry.Defaults.IsSet())
	{
		Defaults = Entry.Defaults.GetValue();
	}
	return SNew(SButton).ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("NoBorder")))
		.HAlign(HAlign_Left).VAlign(VAlign_Center).ContentPadding(FMargin(8, 5))
		.OnClicked_Lambda([this, Defaults] { return NativeGraph->AddStage(Defaults); })
		.ToolTipText(Entry.ToolTip.IsEmpty() ? Entry.Caption : Entry.ToolTip)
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

const FNexusSpatialGraphNode* SSpatialProgramEditor::GraphNode(FGuid Id) const
{
	return Asset.IsValid() ? Asset->AuthoringGraph.Nodes.FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; }) : nullptr;
}

const FNexusSpatialGraphNode* SSpatialProgramEditor::StageNode(int64 Id) const
{
	return Asset.IsValid() ? Asset->AuthoringGraph.Nodes.FindByPredicate([Id](const auto& Entry)
	{
		return Entry.Kind == ENexusSpatialGraphNodeKind::Stage && Entry.Stage.Id == Id;
	}) : nullptr;
}

const FNexusSpatialProgramStage* SSpatialProgramEditor::Stage(int64 Id) const
{
	const auto* Selected = GraphNode(SelectedGraphId);
	if (Selected && Selected->Kind == ENexusSpatialGraphNodeKind::Stage && Selected->Stage.Id == Id)
	{
		return &Selected->Stage;
	}
	const auto* Node = StageNode(Id);
	return Node ? &Node->Stage : nullptr;
}

const FNexusSpatialProgramInput* SSpatialProgramEditor::Input(int64 Id) const
{
	return Asset.IsValid() ? Asset->Inputs.FindByPredicate([Id](const auto& Entry) { return Entry.Id == Id; }) : nullptr;
}

TArray<FGuid> SSpatialProgramEditor::OrderedBranches() const
{
	TArray<FGuid> Branches;
	const auto* Root = Asset.IsValid() ? Asset->AuthoringGraph.Nodes.FindByPredicate([](const auto& Entry)
	{
		return Entry.Kind == ENexusSpatialGraphNodeKind::Root;
	}) : nullptr;
	if (!Root)
	{
		return Branches;
	}
	FGuid Current = Root->Id;
	while (const auto* Link = Asset->AuthoringGraph.Links.FindByPredicate([Current](const auto& Entry)
	{
		return Entry.From == Current && Entry.FromPin == ENexusSpatialGraphPin::FallbackOut && Entry.ToPin == ENexusSpatialGraphPin::FallbackIn;
	}))
	{
		const auto* Node = GraphNode(Link->To);
		if (!Node || Node->Kind != ENexusSpatialGraphNodeKind::Branch || Branches.Contains(Node->Id))
		{
			break;
		}
		Current = Node->Id;
		Branches.Add(Current);
	}
	return Branches;
}

TArray<FNexusSpatialGraphLink> SSpatialProgramEditor::OrderedPredicates(FGuid GroupId) const
{
	TArray<FNexusSpatialGraphLink> Result;
	if (Asset.IsValid())
	{
		for (const auto& Link : Asset->AuthoringGraph.Links)
		{
			if (Link.To == GroupId && Link.ToPin == ENexusSpatialGraphPin::PredicateIn)
			{
				Result.Add(Link);
			}
		}
	}
	Result.StableSort([](const auto& Left, const auto& Right) { return Left.Order < Right.Order; });
	return Result;
}

FReply SSpatialProgramEditor::ReorderPredicate(FGuid GroupId, FGuid ChildId, int32 Direction)
{
	TArray<FNexusSpatialGraphLink> Ordered = OrderedPredicates(GroupId);
	const int32 Current = Ordered.IndexOfByPredicate([ChildId](const auto& Entry) { return Entry.From == ChildId; });
	if (Ordered.IsValidIndex(Current) && Ordered.IsValidIndex(Current + Direction))
	{
		Ordered.Swap(Current, Current + Direction);
		Edit(Text(TEXT("Reorder filter predicates")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
			[GroupId, Ordered = MoveTemp(Ordered)](UNexusSpatialQueryProgram& Query)
			{
				for (auto& Link : Query.AuthoringGraph.Links)
				{
					if (Link.To == GroupId && Link.ToPin == ENexusSpatialGraphPin::PredicateIn)
					{
						const int32 Index = Ordered.IndexOfByPredicate([&Link](const auto& Entry) { return Entry.From == Link.From; });
						if (Index != INDEX_NONE)
						{
							Link.Order = Index;
						}
					}
				}
				return true;
			}, true);
	}
	return FReply::Handled();
}

void SSpatialProgramEditor::Select(ESelection Kind, int64 Id)
{
	if (Selection == Kind && SelectedId == Id && Kind != ESelection::Settings)
	{
		return;
	}
	Selection = Kind;
	SelectedId = Id;
	SelectedGraphId.Invalidate();
	if (Kind == ESelection::Test)
	{
		PreviewTestIndex = static_cast<int32>(Id);
	}
	{
		TGuardValue<bool> SelectionGuard(bRefreshingGraph, true);
		NativeGraph->SelectNode(SelectedGraphId);
	}
	ActionNotice = FText::GetEmpty();
	FocusField = NAME_None;
	RequestRefresh(false);
}

FReply SSpatialProgramEditor::SelectGraphNode(FGuid Id)
{
	NativeGraph->SelectNode(Id);
	OnNativeNodeSelected(Id);
	return FReply::Handled();
}

void SSpatialProgramEditor::OnNativeNodeSelected(FGuid Id)
{
	if (bRefreshingGraph || SelectedGraphId == Id)
	{
		return;
	}
	SelectedGraphId = Id;
	const FNexusSpatialGraphNode* Node = GraphNode(Id);
	Selection = ESelection::Settings;
	SelectedId = 0;
	if (Node)
	{
		if (Node->Kind == ENexusSpatialGraphNodeKind::Stage)
		{
			Selection = ESelection::Stage;
			SelectedId = Node->Stage.Id;
		}
		else if (Node->Kind == ENexusSpatialGraphNodeKind::Context && Input(Node->InputId))
		{
			Selection = ESelection::Input;
			SelectedId = Node->InputId;
		}
		else if (Node->Kind != ENexusSpatialGraphNodeKind::Root)
		{
			Selection = ESelection::GraphNode;
		}
	}
	FocusField = NAME_None;
	ActionNotice = FText::GetEmpty();
	RequestRefresh(false);
}

void SSpatialProgramEditor::OnNativeGraphChanged()
{
	TestReports.Reset();
	bValidationPending = true;
	RequestRefresh();
}

void SSpatialProgramEditor::Edit(FText TransactionLabel, FName Property, TFunction<bool(UNexusSpatialQueryProgram&)> Change, bool bProject)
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
			RequestRefresh(false);
			return;
		}
		FPropertyChangedEvent Event(Changed, EPropertyChangeType::ValueSet);
		Query->PostEditChangeProperty(Event);
		Query->MarkPackageDirty();
		bProjectGraph |= bProject;
		TestReports.Reset();
		UpdateValidation(false);
		RequestRefresh();
	}
}

void SSpatialProgramEditor::EditStage(FName Property, int64 StageId, TFunction<void(FNexusSpatialProgramStage&)> Change)
{
	Edit(Text(TEXT("Edit query stage")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph),
		[this, StageId, NodeId = SelectedGraphId, Change = MoveTemp(Change)](UNexusSpatialQueryProgram& Query)
		{
			if (auto* Entry = Query.AuthoringGraph.Nodes.FindByPredicate([StageId, NodeId](const auto& Candidate)
			{
				return Candidate.Id == NodeId && Candidate.Kind == ENexusSpatialGraphNodeKind::Stage && Candidate.Stage.Id == StageId;
			}))
			{
				FNexusSpatialProgramStage Candidate = Entry->Stage;
				Change(Candidate);
				if (Candidate.Kind == EKind::BeginNot && Candidate.Kind != Entry->Stage.Kind &&
					Algo::CountIf(Query.AuthoringGraph.Links, [NodeId](const auto& Link)
					{
						return Link.To == NodeId && Link.ToPin == ENexusSpatialGraphPin::PredicateIn;
					}) > 1)
				{
					ActionNotice = Text(TEXT("Disconnect extra predicates before changing this group to NOT."));
					return false;
				}
				if (Candidate.Kind != Entry->Stage.Kind && Candidate.Label == FName(*StageName(Entry->Stage.Kind).ToString()))
				{
					Candidate.Label = FName(*StageName(Candidate.Kind).ToString());
				}
				Entry->Stage = MoveTemp(Candidate);
				Entry->Label = Entry->Stage.Label;
				return true;
			}
			return false;
		}, Property == TEXT("Kind"));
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
	return NativeGraph->AddBranch();
}

FReply SSpatialProgramEditor::AddContextInput(EInput Kind)
{
	FSlateApplication::Get().DismissAllMenus();
	int64 NewId = 0;
	Edit(Text(TEXT("Add query input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs), [&NewId, Kind](UNexusSpatialQueryProgram& Query)
	{
		NewId = AddInput(Query, Kind);
		if (NewId == 0)
		{
			return false;
		}
		for (auto& Test : Query.TestCases)
		{
			SyncTestBindings(Query, Test);
		}
		return true;
	});
	if (NewId != 0)
	{
		Select(ESelection::Input, NewId);
		return FReply::Handled();
	}
	ActionNotice = Text(TEXT("The query has reached the input limit."));
	return FReply::Handled();
}

FReply SSpatialProgramEditor::DeleteInputDefinition()
{
	if (Asset.IsValid())
	{
		const int32 Uses = GetInputConsumers(*Asset.Get(), SelectedId).Num();
		if (Uses > 0 && FMessageDialog::Open(EAppMsgType::YesNo, Text(FString::Printf(TEXT("Delete this input? It is used by %d stages. Those bindings will need a replacement."), Uses))) != EAppReturnType::Yes)
		{
			return FReply::Handled();
		}
	}
	Edit(Text(TEXT("Delete query input")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs), [this](UNexusSpatialQueryProgram& Query)
	{
		if (!TryRemoveNamedInput(Query, SelectedId, ActionNotice))
		{
			return false;
		}
		for (auto& Test : Query.TestCases)
		{
			SyncTestBindings(Query, Test);
		}
		SelectedGraphId.Invalidate();
		Selection = ESelection::Settings;
		SelectedId = 0;
		return true;
	});
	return FReply::Handled();
}

FReply SSpatialProgramEditor::DeleteSelected()
{
	switch (Selection)
	{
	case ESelection::Stage:
	case ESelection::GraphNode:
		return NativeGraph->DeleteSelected();
	case ESelection::Input:
		return DeleteInputDefinition();
	case ESelection::Test:
		Edit(Text(TEXT("Delete test case")), GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, TestCases), [this](UNexusSpatialQueryProgram& Query)
		{
			if (!Query.TestCases.IsValidIndex(static_cast<int32>(SelectedId)))
			{
				return false;
			}
			if (PreviewTestIndex == SelectedId)
		{
			PreviewTestIndex = INDEX_NONE;
		}
		else if (PreviewTestIndex > SelectedId)
		{
			--PreviewTestIndex;
		}
		Query.TestCases.RemoveAt(static_cast<int32>(SelectedId));
			Selection = ESelection::Settings;
			SelectedId = 0;
			return true;
		});
		break;
	case ESelection::Settings:
		break;
	}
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
		PreviewTestIndex = static_cast<int32>(SelectedId);
		auto& Entry = Query.TestCases.Last();
		Entry.Label = FName(*FString::Printf(TEXT("Test %d"), Query.TestCases.Num()));
		SyncTestBindings(Query, Entry);
		Selection = ESelection::Test;
		SelectedGraphId.Invalidate();
		return true;
	});
	if (Selection == ESelection::Test)
	{
		TGuardValue<bool> SelectionGuard(bRefreshingGraph, true);
		NativeGraph->SelectNode(FGuid());
	}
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
	if (!Asset->TestCases.IsValidIndex(PreviewTestIndex))
	{
		PreviewTestIndex = INDEX_NONE;
	}
	if ((Selection == ESelection::Stage && !GraphNode(SelectedGraphId)) ||
		(Selection == ESelection::Input && !Input(SelectedId)) ||
		(Selection == ESelection::GraphNode && !GraphNode(SelectedGraphId)) ||
		(Selection == ESelection::Test && !Asset->TestCases.IsValidIndex(static_cast<int32>(SelectedId))))
	{
		Selection = ESelection::Settings;
		SelectedId = 0;
		SelectedGraphId.Invalidate();
	}
	if (SelectedGraphId.IsValid() && !GraphNode(SelectedGraphId))
	{
		SelectedGraphId.Invalidate();
	}
}

void SSpatialProgramEditor::Refresh()
{
	if (!NativeGraph)
	{
		return;
	}
	bProjectGraph = true;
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
	if (bValidationPending)
	{
		UpdateValidation(false);
	}
	if (bRebuildAll)
	{
		RebuildStructure();
		RebuildGraph();
		NativeGraph->SetIssues(Issues);
		RebuildTests();
		RebuildValidation();
	}
	bRebuildAll = false;
	TArray<FGuid> Highlighted;
	if (Asset.IsValid())
	{
		if (Selection == ESelection::Input)
		{
			Highlighted = GetInputConsumers(*Asset.Get(), SelectedId);
		}
		else if (Selection == ESelection::Stage)
		{
			const TArray<FMeasurementVariable> Variables = GetMeasurementVariables(*Asset.Get());
			for (const FMeasurementVariable& Variable : Variables)
			{
				if (Variable.NodeId == SelectedGraphId)
				{
					Highlighted.Append(Variable.Consumers);
				}
				else if (Variable.Consumers.Contains(SelectedGraphId))
				{
					Highlighted.AddUnique(Variable.NodeId);
				}
			}
		}
	}
	NativeGraph->SetBindingHighlights(Highlighted);
	RebuildInspector();
	if (!FocusField.IsNone())
	{
		if (const auto* Field = InspectorFields.Find(FocusField))
		{
			if (const auto Widget = Field->Pin())
			{
				InspectorScroll->ScrollDescendantIntoView(Widget, true, EDescendantScrollDestination::Center);
				if (Widget->SupportsKeyboardFocus())
				{
					FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::SetDirectly);
				}
			}
		}
		FocusField = NAME_None;
	}
	return EActiveTimerReturnType::Stop;
}

void SSpatialProgramEditor::UpdateValidation(bool bExplicit)
{
	bValidationPending = false;
	Issues.Reset();
	if (Asset.IsValid())
	{
		for (const FProgramIssue& Issue : ValidateProgram(*Asset))
		{
			Issues.Add({Issue.GraphNodeId, Issue.StageId, Issue.Field, Issue.Message});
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
	for (const FSpatialGraphIssue& Issue : Issues)
	{
		ValidationContent->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SButton).ButtonStyle(FStyle::DangerButton()).HAlign(HAlign_Left)
			.OnClicked_Lambda([this, Issue] { return RevealIssue(Issue); })
			[SNew(STextBlock).Text(Issue.Message).ColorAndOpacity(FStyle::Color(TEXT("Error"))).AutoWrapText(true)]
		];
	}
}

FReply SSpatialProgramEditor::RevealIssue(const FSpatialGraphIssue& Issue)
{
	if (const FNexusSpatialGraphNode* Node = GraphNode(Issue.NodeId))
	{
		if (Node->Kind == ENexusSpatialGraphNodeKind::Context && Input(Node->InputId))
		{
			Select(ESelection::Input, Node->InputId);
		}
		else
		{
			SelectGraphNode(Issue.NodeId);
		}
	}
	else
	{
		Select(ESelection::Settings, 0);
	}
	FocusField = Issue.Field;
	RequestRefresh(false);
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
	if (NativeGraph && Event.GetKey() == EKeys::Delete && Selection != ESelection::Settings)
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
