#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AssetDefinitionRegistry.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/InputChord.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/Events.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Spatial/SpatialProgramEditorModel.h"
#include "Spatial/SpatialEditorTestSupport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Views/STableViewBase.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Text/STextBlock.h"
#include "Layout/Children.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"

namespace Nexus::Spatial::Tests
{
namespace
{
using namespace Nexus::Spatial::Editor;
using EKind = ENexusSpatialProgramStageKind;
using EInput = ENexusSpatialProgramInputKind;

bool HasText(const TSharedRef<SWidget>& Root, const FString& Caption)
{
	if (Root->GetType() == FName(TEXT("STextBlock")) && StaticCastSharedRef<STextBlock>(Root)->GetText().ToString() == Caption)
	{
		return true;
	}
	FChildren* Children = Root->GetChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (HasText(Children->GetChildAt(Index), Caption))
		{
			return true;
		}
	}
	return false;
}

TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Root, FName Type)
{
	if (Root->GetTypeAsString().StartsWith(Type.ToString()))
	{
		return Root;
	}
	FChildren* Children = Root->GetAllChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (const auto Found = FindWidget(Children->GetChildAt(Index), Type))
		{
			return Found;
		}
	}
	return {};
}

int32 CountWidgets(const TSharedRef<SWidget>& Root, const FString& TypePrefix)
{
	int32 Count = Root->GetTypeAsString().StartsWith(TypePrefix) ? 1 : 0;
	FChildren* Children = Root->GetAllChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		Count += CountWidgets(Children->GetChildAt(Index), TypePrefix);
	}
	return Count;
}

UEdGraphPin* FindNativePin(UEdGraph& Graph, FGuid NodeId, FName PinName)
{
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (Node && Node->NodeGuid == NodeId)
		{
			return Node->FindPin(PinName);
		}
	}
	return nullptr;
}

FGuid FindStageNode(const UNexusSpatialQueryProgram& Program, EKind Kind)
{
	const FNexusSpatialGraphNode* Node = Program.AuthoringGraph.Nodes.FindByPredicate([Kind](const auto& Entry)
	{
		return Entry.Kind == ENexusSpatialGraphNodeKind::Stage && Entry.Stage.Kind == Kind;
	});
	return Node ? Node->Id : FGuid{};
}

TSharedPtr<SButton> FindButton(const TSharedRef<SWidget>& Root, const FString& Caption)
{
	if (Root->GetType() == FName(TEXT("SButton")) && HasText(Root, Caption))
	{
		return StaticCastSharedRef<SButton>(Root);
	}
	FChildren* Children = Root->GetChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (const auto Found = FindButton(Children->GetChildAt(Index), Caption))
		{
			return Found;
		}
	}
	return {};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialAuthoringModelTest, "NexusAI.Spatial.Editor.AuthoringModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialAuthoringModelTest::RunTest(const FString&)
{
	using namespace Editor;
	UNexusSpatialQueryProgram* Asset = NewObject<UNexusSpatialQueryProgram>();
	Asset->Branches.AddDefaulted();
	const int64 Candidates = AddInput(*Asset, EInput::PointSet);
	const int64 Reference = AddInput(*Asset, EInput::Point);
	TestTrue(TEXT("Input allocation creates stable unique IDs"), Candidates > 0 && Reference > 0 && Candidates != Reference);
	const int64 Score = AddStage(*Asset, 0, EKind::Score);
	const int64 Generator = AddStage(*Asset, 0, EKind::GeneratePointSet);
	const int64 Height = AddStage(*Asset, 0, EKind::MeasureHeight);
	const int64 Group = AddStage(*Asset, 0, EKind::BeginAll);
	const int64 Nested = AddStage(*Asset, 0, EKind::BeginAny, Group);
	const auto& Stages = Asset->Branches[0].Stages;
	const int32 GroupIndex = Stages.IndexOfByPredicate([Group](const auto& Entry) { return Entry.Id == Group; });
	TestTrue(TEXT("Stage palette inserts nodes in cookable phase order"),
		Stages.Num() == 9 && Stages[0].Id == Generator && Stages[1].Id == Height && Stages.Last().Id == Score);
	TestEqual(TEXT("Nested group boundaries are balanced"), FindGroupEnd(Stages, GroupIndex), 7);
	TestTrue(TEXT("Nested groups can be moved without splitting boundaries"), MoveStage(*Asset, 0, Nested, -1));
	TestFalse(TEXT("Moving a generator across phases is rejected"), MoveStage(*Asset, 0, Generator, 1));
	TestTrue(TEXT("Authoring model preserves a valid compiled program"), ValidateProgram(*Asset).IsEmpty());

	const int64 Removed = Nested;
	TestTrue(TEXT("Deleting a group removes its entire subtree"), RemoveStage(*Asset, 0, Removed));
	TestEqual(TEXT("Deleting a nested group preserves surrounding rules"), Stages.Num(), 6);
	TestTrue(TEXT("Remaining outer group still cooks"), ValidateProgram(*Asset).IsEmpty());

	FNexusSpatialProgramStage* Scoring = Asset->Branches[0].Stages.FindByPredicate([Score](const auto& Entry) { return Entry.Id == Score; });
	if (!TestNotNull(TEXT("Score remains addressable by stable ID"), Scoring))
	{
		return false;
	}
	Scoring->Maximum = Scoring->Minimum;
	const TArray<FProgramIssue> Errors = ValidateProgram(*Asset);
	TestTrue(TEXT("Validation identifies the property and stage for an invalid normalization range"),
		Errors.ContainsByPredicate([Score](const FProgramIssue& Issue) { return Issue.StageId == Score && Issue.Field == FName(TEXT("Maximum")); }));
	Scoring->Maximum = 1;

	FNexusSpatialProgramTestCase Fixture;
	SyncTestBindings(*Asset, Fixture);
	TestEqual(TEXT("Test receives every typed input"), Fixture.Inputs.Num(), 2);
	Fixture.Inputs[0].Points.Add(FVector(1, 2, 3));
	AddInput(*Asset, EInput::Scalar);
	SyncTestBindings(*Asset, Fixture);
	TestEqual(TEXT("Synchronization adds a binding"), Fixture.Inputs.Num(), 3);
	TestEqual(TEXT("Synchronization preserves existing fixture points"), Fixture.Inputs[0].Points.Num(), 1);
	TestEqual(TEXT("Point fixture values remain unchanged"), Fixture.Inputs[0].Points[0], FVector(1, 2, 3));
	Asset->Inputs.RemoveAll([Candidates](const auto& Input) { return Input.Id == Candidates; });
	const int64 Replacement = AddInput(*Asset, EInput::PointSet);
	TestTrue(TEXT("A new input never reuses a dangling stage reference"), Replacement != Candidates);
	TestTrue(TEXT("Deleting referenced input leaves a targeted issue"), ValidateProgram(*Asset).ContainsByPredicate([Generator](const FProgramIssue& Issue)
	{
		return Issue.StageId == Generator && Issue.Field == FName(TEXT("InputId"));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorWidgetTest, "NexusAI.Spatial.Editor.Workspaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialEditorWidgetTest::RunTest(const FString&)
{
	using namespace Editor;
	UNexusSpatialQuery* Query = NewObject<UNexusSpatialQuery>(GetTransientPackage(), NAME_None, RF_Transactional);
	UNexusSpatialQueryProgram* Program = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Program->Branches.AddDefaulted();
	AddInput(*Program, EInput::Point);
	AddStage(*Program, 0, EKind::GeneratePoint);
	AddStage(*Program, 0, EKind::MeasureDistance);
	AddStage(*Program, 0, EKind::Score);
	Program->Branches[0].Stages[0].Label = TEXT("GeneratePointsAroundAnExtendedTacticalReferencePosition");
	const int64 Group = AddStage(*Program, 0, EKind::BeginAll);
	AddStage(*Program, 0, EKind::BeginAny, Group);
	const UAssetDefinitionRegistry* Registry = UAssetDefinitionRegistry::Get();
	const UAssetDefinition* QueryDefinition = Registry ? Registry->GetAssetDefinitionForClass(Query->GetClass()) : nullptr;
	const UAssetDefinition* ProgramDefinition = Registry ? Registry->GetAssetDefinitionForClass(Program->GetClass()) : nullptr;
	TestTrue(TEXT("Both class-specific editor asset definitions are registered"),
		QueryDefinition && ProgramDefinition && QueryDefinition->GetClass()->GetFName() == FName(TEXT("NexusSpatialQueryAssetDefinition")) &&
		ProgramDefinition->GetClass()->GetFName() == FName(TEXT("NexusSpatialQueryProgramAssetDefinition")) &&
		QueryDefinition->GetAssetDisplayName().ToString() == TEXT("Spatial Query") &&
		ProgramDefinition->GetAssetDisplayName().ToString() == TEXT("Custom Spatial Query"));
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is unavailable in this automation host."));
		return true;
	}

	const TSharedPtr<SWidget> Standard = MakeSpatialWorkspaceForAutomation(*Query);
	const TSharedPtr<SWidget> Graph = MakeSpatialWorkspaceForAutomation(*Program);
	if (!TestTrue(TEXT("Both production Slate workspaces construct"), Standard.IsValid() && Graph.IsValid()))
	{
		return false;
	}
	Standard->SlatePrepass(1);
	Graph->SlatePrepass(1);
	TestTrue(TEXT("The workspaces have a measured layout"), Standard->GetDesiredSize().X > 0 && Graph->GetDesiredSize().X > 0);
	TestTrue(TEXT("Standard editor includes its settings and verification panels"),
		HasText(Standard.ToSharedRef(), TEXT("Scoring weights")) && HasText(Standard.ToSharedRef(), TEXT("Execution budgets")));
	TestTrue(TEXT("Custom editor includes graph palette and saved test panel"),
		HasText(Graph.ToSharedRef(), TEXT("Stage palette")) && HasText(Graph.ToSharedRef(), TEXT("Saved test cases")));
	TestTrue(TEXT("Custom workspace uses native GraphEditor"), FindWidget(Graph.ToSharedRef(), TEXT("SGraphEditor")).IsValid());
	TestTrue(TEXT("Stage palette is virtualized"), FindWidget(Graph.ToSharedRef(), TEXT("SListView")).IsValid());
	TestTrue(TEXT("Opening the workspace migrates the persisted graph"), Program->AuthoringGraph.Version == FNexusSpatialQueryGraph::CurrentVersion);
	UEdGraph* Native = GetSpatialEdGraphForAutomation(Graph.ToSharedRef());
	if (!TestTrue(TEXT("Native graph projects the authored nodes"), Native && Native->Nodes.Num() == Program->AuthoringGraph.Nodes.Num()))
	{
		return false;
	}
	TestTrue(TEXT("Migrated program is valid"), ValidateProgram(*Program).IsEmpty());
	if (const TSharedPtr<SButton> Firing = FindButton(Standard.ToSharedRef(), TEXT("Find Firing Position")))
	{
		Firing->SimulateClick();
		TestTrue(TEXT("Native query type card edits the asset"), Query->Kind == ENexusSpatialQueryKind::FindFiringPosition);
		TestTrue(TEXT("Standard editor edit is undoable"), GEditor && GEditor->UndoTransaction() && Query->Kind == ENexusSpatialQueryKind::FindCover);
		TestTrue(TEXT("Standard editor edit is redoable"), GEditor && GEditor->RedoTransaction() && Query->Kind == ENexusSpatialQueryKind::FindFiringPosition);
	}
	else
	{
		AddError(TEXT("Find Firing Position card was missing."));
	}
	if (const TSharedPtr<SButton> Add = MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::Deduplicate))
	{
		Add->SimulateClick();
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		const FGuid Added = FindStageNode(*Program, EKind::Deduplicate);
		if (!TestTrue(TEXT("Native graph palette adds a persisted node"), Added.IsValid()))
		{
			return false;
		}
		TestFalse(TEXT("An unconnected stage is diagnosed"), ValidateProgram(*Program).IsEmpty());
		TestTrue(TEXT("Graph stage addition is undoable"), GEditor && GEditor->UndoTransaction() &&
			!FindStageNode(*Program, EKind::Deduplicate).IsValid());
		TestTrue(TEXT("Graph stage addition is redoable"), GEditor && GEditor->RedoTransaction() &&
			FindStageNode(*Program, EKind::Deduplicate) == Added);
		RefreshSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		Native = GetSpatialEdGraphForAutomation(Graph.ToSharedRef());
		if (!TestNotNull(TEXT("Native graph after undo and redo"), Native))
		{
			return false;
		}
		const FGuid Generator = FindStageNode(*Program, EKind::GeneratePoint);
		const FGuid Measurement = FindStageNode(*Program, EKind::MeasureDistance);
		const UEdGraphSchema* Schema = Native->GetSchema();
		UEdGraphPin* Out = FindNativePin(*Native, Generator, TEXT("FlowOut"));
		UEdGraphPin* In = FindNativePin(*Native, Measurement, TEXT("FlowIn"));
		if (!TestTrue(TEXT("Native nodes expose the authored flow pins"), Schema && Out && In && Out->LinkedTo.Contains(In)))
		{
			return false;
		}
		Schema->BreakSinglePinLink(Out, In);
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		const auto Connect = [&](const FGuid From, const FGuid To)
		{
			UEdGraph* Current = GetSpatialEdGraphForAutomation(Graph.ToSharedRef());
			UEdGraphPin* Source = Current ? FindNativePin(*Current, From, TEXT("FlowOut")) : nullptr;
			UEdGraphPin* Target = Current ? FindNativePin(*Current, To, TEXT("FlowIn")) : nullptr;
			return Source && Target && Current->GetSchema()->TryCreateConnection(Source, Target);
		};
		TestTrue(TEXT("Schema connects the new stage after the generator"), Connect(Generator, Added));
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		TestTrue(TEXT("Schema reconnects the measurement"), Connect(Added, Measurement));
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		TestTrue(TEXT("Schema connections repair the authored query"), ValidateProgram(*Program).IsEmpty());
	}
	else
	{
		AddError(TEXT("Deduplicate palette entry was missing."));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorShortcutsTest, "NexusAI.Spatial.Editor.GraphShortcuts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialEditorShortcutsTest::RunTest(const FString&)
{
	using namespace Editor;
	using ENode = ENexusSpatialGraphNodeKind;
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is unavailable in this automation host."));
		return true;
	}
	UNexusSpatialQueryProgram* Program = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Program->Branches.AddDefaulted();
	AddInput(*Program, EInput::Point);
	AddStage(*Program, 0, EKind::GeneratePoint);
	AddStage(*Program, 0, EKind::MeasureDistance);
	AddStage(*Program, 0, EKind::Score);
	FText MigrationError;
	if (!TestTrue(TEXT("Legacy authoring migrates"), Program->EnsureAuthoringGraph(MigrationError)))
	{
		return false;
	}
	const FGuid Generator = FindStageNode(*Program, EKind::GeneratePoint);
	const auto FindNode = [Program](FGuid Id)
	{
		return Program->AuthoringGraph.Nodes.FindByPredicate([Id](const auto& Node) { return Node.Id == Id; });
	};
	const FIntPoint HorizontalPosition(12345, -900);
	Program->AuthoringGraph.LayoutVersion = 0;
	for (FNexusSpatialGraphNode& Node : Program->AuthoringGraph.Nodes)
	{
		if (Node.Id == Generator)
		{
			Node.Position = HorizontalPosition;
		}
	}
	TSharedPtr<SWidget> Workspace = MakeSpatialWorkspaceForAutomation(*Program);
	if (!TestTrue(TEXT("Spatial workspace constructs"), Workspace.IsValid()))
	{
		return false;
	}
	const auto* GeneratorNode = FindNode(Generator);
	TestTrue(TEXT("Opening a previously authored horizontal graph upgrades its layout"), GeneratorNode &&
		GeneratorNode->Position != HorizontalPosition && Program->AuthoringGraph.LayoutVersion == FNexusSpatialQueryGraph::CurrentLayoutVersion);

	Workspace.Reset();
	const FIntPoint ManualPosition(850, 1500);
	for (FNexusSpatialGraphNode& Node : Program->AuthoringGraph.Nodes)
	{
		if (Node.Id == Generator)
		{
			Node.Position = ManualPosition;
		}
	}
	Workspace = MakeSpatialWorkspaceForAutomation(*Program);
	if (!TestTrue(TEXT("Current layout workspace reopens"), Workspace.IsValid()))
	{
		return false;
	}
	GeneratorNode = FindNode(Generator);
	TestTrue(TEXT("Reopening an upgraded graph preserves manual node placement"), GeneratorNode && GeneratorNode->Position == ManualPosition);
	Workspace->SlatePrepass(1.0F);
	const FInputChord CommentChord(EKeys::C);
	const FIntPoint FirstPosition(-640, 320);
	const FIntPoint SecondPosition(-640, 640);
	const auto CreateComment = [&](const FIntPoint& Position)
	{
		const int32 BeforeCount = Program->AuthoringGraph.Nodes.Num();
		TestTrue(TEXT("C + left mouse invokes the graph's comment shortcut"), SpawnSpatialGraphShortcutForAutomation(
			Workspace.ToSharedRef(), CommentChord, FVector2f(Position.X, Position.Y)));
		FlushSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
		TestEqual(TEXT("Comment shortcut authors exactly one node"), Program->AuthoringGraph.Nodes.Num(), BeforeCount + 1);
		const auto* Comment = Program->AuthoringGraph.Nodes.FindByPredicate([Position](const auto& Node)
		{
			return Node.Kind == ENode::Comment && Node.Position == Position;
		});
		TestTrue(TEXT("Comment is placed at the graph click position"), Comment != nullptr);
		return Comment ? Comment->Id : FGuid{};
	};
	const FGuid FirstComment = CreateComment(FirstPosition);
	const FGuid SecondComment = CreateComment(SecondPosition);
	if (!FirstComment.IsValid() || !SecondComment.IsValid())
	{
		return false;
	}
	const FKeyEvent DeleteKey(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0);
	const TArray<FGuid> BothComments{FirstComment, SecondComment};
	TestTrue(TEXT("Native graph accepts multi-node selection"), SelectSpatialGraphNodesForAutomation(Workspace.ToSharedRef(), BothComments));
	TestTrue(TEXT("Delete shortcut is handled"), ProcessSpatialGraphShortcutForAutomation(Workspace.ToSharedRef(), DeleteKey));
	FlushSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
	TestTrue(TEXT("Delete removes all selected comments"), !FindNode(FirstComment) && !FindNode(SecondComment));
	if (!TestTrue(TEXT("Delete can be undone as one transaction"), GEditor && GEditor->UndoTransaction() &&
		FindNode(FirstComment) && FindNode(SecondComment)))
	{
		return false;
	}
	RefreshSpatialWorkspaceForAutomation(Workspace.ToSharedRef());

	const TArray<FGuid> CutSelection{FirstComment};
	TestTrue(TEXT("Cut has a selected graph node"), SelectSpatialGraphNodesForAutomation(Workspace.ToSharedRef(), CutSelection));
	const FModifierKeysState ControlDown(false, false, true, false, false, false, false, false, false);
	const FKeyEvent CutKey(EKeys::X, ControlDown, 0, false, 0, 0);
	FString PreviousClipboard;
	FPlatformApplicationMisc::ClipboardPaste(PreviousClipboard);
	const bool bCutHandled = ProcessSpatialGraphShortcutForAutomation(Workspace.ToSharedRef(), CutKey);
	FPlatformApplicationMisc::ClipboardCopy(*PreviousClipboard);
	TestTrue(TEXT("Ctrl + X shortcut is handled"), bCutHandled);
	FlushSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
	TestTrue(TEXT("Cut removes only the selected comment"), !FindNode(FirstComment) && FindNode(SecondComment));
	TestTrue(TEXT("Cut can be undone"), GEditor && GEditor->UndoTransaction() && FindNode(FirstComment));
	TestTrue(TEXT("Comment commands preserve query validation"), ValidateProgram(*Program).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorPaletteTest, "NexusAI.Spatial.Editor.Palette",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialEditorPaletteTest::RunTest(const FString&)
{
	using namespace Editor;
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is unavailable in this automation host."));
		return true;
	}
	UNexusSpatialQueryProgram* Program = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Program->Branches.AddDefaulted();
	AddInput(*Program, EInput::Point);
	AddStage(*Program, 0, EKind::GeneratePoint);
	AddStage(*Program, 0, EKind::MeasureDistance);
	AddStage(*Program, 0, EKind::Score);
	for (int32 Index = 0; Index < 75; ++Index)
	{
		AddStage(*Program, 0, EKind::Offset);
	}
	const TSharedPtr<SWidget> Graph = MakeSpatialWorkspaceForAutomation(*Program);
	if (!TestTrue(TEXT("Large graph constructs"), Graph.IsValid()))
	{
		return false;
	}
	Graph->SlatePrepass(1);
	const TSharedPtr<SWidget> Canvas = FindWidget(Graph.ToSharedRef(), TEXT("SGraphEditor"));
	const TSharedPtr<SWidget> ListWidget = FindWidget(Graph.ToSharedRef(), TEXT("SListView"));
	const TSharedPtr<SWidget> SearchWidget = FindWidget(Graph.ToSharedRef(), TEXT("SSearchBox"));
	if (!TestTrue(TEXT("Large graph has a canvas, virtualized list and search"), Canvas.IsValid() && ListWidget.IsValid() && SearchWidget.IsValid()))
	{
		return false;
	}

	const TSharedRef<STableViewBase> Palette = StaticCastSharedRef<STableViewBase>(ListWidget.ToSharedRef());
	const TSharedRef<SSearchBox> Search = StaticCastSharedRef<SSearchBox>(SearchWidget.ToSharedRef());
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(180, 160), FSlateLayoutTransform());
	const auto TickPalette = [&]()
	{
		Palette->SlatePrepass(1.0F);
		Palette->Tick(Geometry, FPlatformTime::Seconds(), 1.0F / 60.0F);
	};
	TickPalette();
	const int32 LiveRows = CountWidgets(Palette, TEXT("STableRow"));
	TestTrue(TEXT("Only visible palette rows are materialized"), LiveRows > 0 && LiveRows < 22);
	double TotalMilliseconds = 0;
	double WorstMilliseconds = 0;
	constexpr int32 ScrollUpdates = 20;
	for (int32 Index = 0; Index < ScrollUpdates; ++Index)
	{
		const double Start = FPlatformTime::Seconds();
		Palette->SetScrollOffset(static_cast<float>(Index % 15));
		TickPalette();
		const double Milliseconds = (FPlatformTime::Seconds() - Start) * 1000;
		TotalMilliseconds += Milliseconds;
		WorstMilliseconds = FMath::Max(WorstMilliseconds, Milliseconds);
	}

	const double FilterStart = FPlatformTime::Seconds();
	Search->SetText(FText::FromString(TEXT("Deduplicate")));
	TickPalette();
	const double FilterMilliseconds = (FPlatformTime::Seconds() - FilterStart) * 1000;
	TestTrue(TEXT("Search immediately exposes the matching stage"), MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::Deduplicate).IsValid());
	TestFalse(TEXT("Search removes nonmatching stages"), MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::GenerateRing).IsValid());
	Search->SetText(FText::GetEmpty());
	TickPalette();
	TestTrue(TEXT("Clearing search restores the entries"), MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::GenerateRing).IsValid());
	TestTrue(TEXT("Scrolling and filtering never reconstruct the large graph canvas"), FindWidget(Graph.ToSharedRef(), TEXT("SGraphEditor")) == Canvas);
	const int32 OriginalNodeCount = Program->AuthoringGraph.Nodes.Num();
	AddInfo(FString::Printf(TEXT("Headless Slate palette, %d-node graph, 180 x 160 viewport: %d scroll updates, mean %.3f ms, worst %.3f ms, search %.3f ms."),
		OriginalNodeCount, ScrollUpdates, TotalMilliseconds / ScrollUpdates, WorstMilliseconds, FilterMilliseconds));
	if (const auto Add = MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::Deduplicate))
	{
		const double AddStart = FPlatformTime::Seconds();
		Add->SimulateClick();
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		Graph->SlatePrepass(1);
		const double AddMilliseconds = (FPlatformTime::Seconds() - AddStart) * 1000;
		TestEqual(TEXT("Palette click adds one stage to the large graph"), Program->AuthoringGraph.Nodes.Num(), OriginalNodeCount + 1);
		TestTrue(TEXT("Adding a stage preserves the virtualized palette instance"), FindWidget(Graph.ToSharedRef(), TEXT("SListView")) == ListWidget);
		TestFalse(TEXT("New stage needs a candidate connection"), ValidateProgram(*Program).IsEmpty());
		AddInfo(FString::Printf(TEXT("Palette click, model update, deferred Slate refresh and layout: %.3f ms."), AddMilliseconds));
	}
	else
	{
		AddError(TEXT("Large graph palette action was not available."));
	}
	return true;
}
}
#endif
