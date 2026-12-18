#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AssetDefinitionRegistry.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/InputChord.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/Events.h"
#include "ScopedTransaction.h"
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

TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Root, FName Type, FName Tag = NAME_None)
{
	if (Root->GetTypeAsString().StartsWith(Type.ToString()) && (Tag.IsNone() || Root->GetTag() == Tag))
	{
		return Root;
	}
	FChildren* Children = Root->GetAllChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (const auto Found = FindWidget(Children->GetChildAt(Index), Type, Tag))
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNamedBindingsModelTest, "NexusAI.Spatial.Editor.NamedBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNamedBindingsModelTest::RunTest(const FString&)
{
	using EPin = ENexusSpatialGraphPin;
	using EMode = ENexusSpatialScalarBindingMode;
	UNexusSpatialQueryProgram* Asset = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Asset->Inputs = {
		{91, TEXT("Origin"), EInput::Point},
		{92, TEXT("Objective"), EInput::Point},
		{93, TEXT("Threshold"), EInput::Scalar},
		{94, TEXT("Candidates"), EInput::PointSet}
	};
	const auto AddLegacy = [](FNexusSpatialProgramBranch& Branch, int64 Id, EKind Kind, int64 InputId, int32 MetricSlot)
	{
		auto& Stage = Branch.Stages.AddDefaulted_GetRef();
		Stage.Id = Id;
		Stage.Kind = Kind;
		Stage.InputId = InputId;
		Stage.MetricSlot = MetricSlot;
	};
	auto& Main = Asset->Branches.AddDefaulted_GetRef();
	Main.Label = TEXT("Primary");
	AddLegacy(Main, 11, EKind::GeneratePoint, 91, 0);
	AddLegacy(Main, 12, EKind::MeasureDistance, 92, 0);
	AddLegacy(Main, 13, EKind::MeasureHeight, 92, 1);
	AddLegacy(Main, 14, EKind::FilterRange, 0, 0);
	AddLegacy(Main, 15, EKind::Score, 0, 0);
	auto& Fallback = Asset->Branches.AddDefaulted_GetRef();
	Fallback.Label = TEXT("Fallback");
	AddLegacy(Fallback, 21, EKind::GeneratePoint, 91, 0);
	AddLegacy(Fallback, 22, EKind::MeasureHeight, 92, 0);
	AddLegacy(Fallback, 23, EKind::Score, 0, 0);
	FText Error;
	if (!TestTrue(TEXT("Named binding test graph migrates and cooks"), Asset->EnsureAuthoringGraph(Error) &&
		Asset->RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		return false;
	}
	const auto FindId = [Asset](int64 StageId)
	{
		const auto* Node = Asset->AuthoringGraph.Nodes.FindByPredicate([StageId](const auto& Entry)
		{
			return Entry.Kind == ENexusSpatialGraphNodeKind::Stage && Entry.Stage.Id == StageId;
		});
		return Node ? Node->Id : FGuid{};
	};
	const FGuid Generator = FindId(11);
	const FGuid Distance = FindId(12);
	const FGuid Height = FindId(13);
	const FGuid Filter = FindId(14);
	const FGuid Score = FindId(15);
	const FGuid OtherHeight = FindId(22);
	if (!TestTrue(TEXT("All binding test nodes are present"), Generator.IsValid() && Distance.IsValid() &&
		Height.IsValid() && Filter.IsValid() && Score.IsValid() && OtherHeight.IsValid()))
	{
		return false;
	}
	const TArray<int64> PointChoices = GetCompatibleInputIds(*Asset, Generator, EPin::ContextIn);
	TestTrue(TEXT("Point generator offers point inputs only"), PointChoices.Num() == 2 &&
		PointChoices.Contains(91) && PointChoices.Contains(92));
	const TArray<FGuid> MetricChoices = GetCompatibleMeasurementIds(*Asset, Filter);
	TestTrue(TEXT("Filter offers earlier same-branch measurements only"), MetricChoices.Num() == 2 &&
		MetricChoices.Contains(Distance) && MetricChoices.Contains(Height));
	TestTrue(TEXT("Initial input bindings retain stable IDs"), GetInputBinding(*Asset, Generator, EPin::ContextIn) == 91);
	TestFalse(TEXT("Wrong-type scalar input cannot replace point binding"), TrySetInputBinding(*Asset, Generator, EPin::ContextIn, 93, Error));
	TestTrue(TEXT("Rejected input edit leaves original binding intact"), GetInputBinding(*Asset, Generator, EPin::ContextIn) == 91);
	TestTrue(TEXT("Compatible point can directly replace existing binding"), TrySetInputBinding(*Asset, Generator, EPin::ContextIn, 92, Error) &&
		GetInputBinding(*Asset, Generator, EPin::ContextIn) == 92);
	TestFalse(TEXT("Wrong-branch measurement cannot replace a binding"), TrySetMeasurementBinding(*Asset, Filter, OtherHeight, Error));
	TestFalse(TEXT("Non-measurement cannot replace a binding"), TrySetMeasurementBinding(*Asset, Filter, Generator, Error));
	TestTrue(TEXT("Rejected metric edits leave original binding intact"), GetMeasurementBinding(*Asset, Filter) == Distance);
	TestTrue(TEXT("Compatible measurement can directly replace existing binding"), TrySetMeasurementBinding(*Asset, Filter, Height, Error) &&
		GetMeasurementBinding(*Asset, Filter) == Height);
	TestTrue(TEXT("Score still consumes the original measurement"), GetMeasurementBinding(*Asset, Score) == Distance);

	const TArray<FMeasurementVariable> Variables = GetMeasurementVariables(*Asset);
	const auto* HeightVariable = Variables.FindByPredicate([Height](const auto& Variable) { return Variable.NodeId == Height; });
	const auto* DistanceVariable = Variables.FindByPredicate([Distance](const auto& Variable) { return Variable.NodeId == Distance; });
	if (!TestTrue(TEXT("Variables expose stable producers and consumer IDs"), HeightVariable && DistanceVariable &&
		HeightVariable->Consumers.Contains(Filter) && DistanceVariable->Consumers.Contains(Score)))
	{
		return false;
	}
	const FName OldName = HeightVariable->OutputName;
	TestFalse(TEXT("Renaming to another output in the branch is rejected"), TryRenameMeasurementOutput(*Asset, Height, DistanceVariable->OutputName, Error));
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Rename measurement output")));
		Asset->Modify();
		TestTrue(TEXT("Measurement output can be renamed"), TryRenameMeasurementOutput(*Asset, Height, TEXT("HeightAboveGround"), Error));
	}
	const auto GetHeightName = [Asset, Height]()
	{
		const auto* Node = Asset->AuthoringGraph.Nodes.FindByPredicate([Height](const auto& Entry) { return Entry.Id == Height; });
		return Node ? Node->OutputName : NAME_None;
	};
	TestTrue(TEXT("Renaming preserves consumer identity"), GetHeightName() == TEXT("HeightAboveGround") &&
		GetMeasurementBinding(*Asset, Filter) == Height);
	if (!TestTrue(TEXT("Named output edit participates in undo"), GEditor && GEditor->UndoTransaction() &&
		GetHeightName() == OldName && GetMeasurementBinding(*Asset, Filter) == Height))
	{
		return false;
	}
	TestTrue(TEXT("Named output edit participates in redo"), GEditor->RedoTransaction() &&
		GetHeightName() == TEXT("HeightAboveGround") && GetMeasurementBinding(*Asset, Filter) == Height);

	TestTrue(TEXT("Select input-only scalar mode"), TrySetScalarBindingMode(*Asset, Filter, EMode::Input, Error) &&
		GetScalarBindingMode(*Asset, Filter) == EMode::Input);
	TestTrue(TEXT("Bind a scalar input directly"), TrySetInputBinding(*Asset, Filter, EPin::ScalarIn, 93, Error) &&
		GetInputBinding(*Asset, Filter, EPin::ScalarIn) == 93);
	TestTrue(TEXT("Input consumers include bound filter"), GetInputConsumers(*Asset, 93).Contains(Filter));
	TestFalse(TEXT("Scalar parameter rejects point input"), TrySetInputBinding(*Asset, Filter, EPin::ScalarIn, 91, Error));
	TestTrue(TEXT("Switching to constant plus input preserves scalar binding"), TrySetScalarBindingMode(*Asset, Filter, EMode::ConstantPlusInput, Error) &&
		GetInputBinding(*Asset, Filter, EPin::ScalarIn) == 93);
	TestTrue(TEXT("Switching to constant clears scalar binding"), TrySetScalarBindingMode(*Asset, Filter, EMode::Constant, Error) &&
		GetInputBinding(*Asset, Filter, EPin::ScalarIn) == 0 && !GetInputConsumers(*Asset, 93).Contains(Filter));
	TestTrue(TEXT("Replacement bindings leave graph cookable"), ValidateProgram(*Asset).IsEmpty());

	const FNexusSpatialQueryGraph ValidBindings = Asset->AuthoringGraph;
	TestTrue(TEXT("Choose an earlier value before testing an invalid draft"), TrySetMeasurementBinding(*Asset, Filter, Distance, Error));
	// Emulate a malformed draft in which a producer follows its potential consumer.
	for (FNexusSpatialGraphLink& Link : Asset->AuthoringGraph.Links)
	{
		if (Link.FromPin != EPin::FlowOut)
		{
			continue;
		}
		if (Link.From == Distance && Link.To == Height)
		{
			Link.To = Filter;
		}
		else if (Link.From == Height && Link.To == Filter)
		{
			Link.From = Filter;
			Link.To = Height;
		}
		else if (Link.From == Filter && Link.To == Score)
		{
			Link.From = Height;
		}
	}
	TestFalse(TEXT("Later producer is excluded from choices"), GetCompatibleMeasurementIds(*Asset, Filter).Contains(Height));
	TestFalse(TEXT("Later producer cannot replace an earlier binding"), TrySetMeasurementBinding(*Asset, Filter, Height, Error));
	TestTrue(TEXT("Rejected forward binding retains previous value"), GetMeasurementBinding(*Asset, Filter) == Distance);
	Asset->AuthoringGraph = ValidBindings;
	TestTrue(TEXT("Clearing a required measurement creates a draft"), TrySetMeasurementBinding(*Asset, Filter, FGuid{}, Error) &&
		!GetMeasurementBinding(*Asset, Filter).IsValid());
	TestTrue(TEXT("Unbound measurement diagnostic identifies the consumer"),
		ValidateProgram(*Asset).ContainsByPredicate([Filter](const FProgramIssue& Issue) { return Issue.GraphNodeId == Filter; }));
	TestTrue(TEXT("Restore measurement binding"), TrySetMeasurementBinding(*Asset, Filter, Height, Error));
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Remove named input")));
		Asset->Modify();
		TestTrue(TEXT("Delete a referenced input"), TryRemoveNamedInput(*Asset, 92, Error));
	}
	TestTrue(TEXT("Deleting input removes its bindings without changing other inputs"),
		GetInputBinding(*Asset, Generator, EPin::ContextIn) == 0 &&
		GetInputBinding(*Asset, Distance, EPin::ContextIn) == 0 && GetInputBinding(*Asset, FindId(21), EPin::ContextIn) == 91);
	TestTrue(TEXT("Deleting a referenced input leaves a targeted consumer diagnostic"),
		ValidateProgram(*Asset).ContainsByPredicate([Generator](const FProgramIssue& Issue) { return Issue.GraphNodeId == Generator; }));
	TestTrue(TEXT("Undo restores deleted named input and its links"), GEditor && GEditor->UndoTransaction() &&
		GetInputBinding(*Asset, Generator, EPin::ContextIn) == 92 && GetInputConsumers(*Asset, 92).Contains(Distance));
	TestTrue(TEXT("Redo removes deleted input and consumer links again"), GEditor && GEditor->RedoTransaction() &&
		GetInputBinding(*Asset, Generator, EPin::ContextIn) == 0 && GetInputConsumers(*Asset, 92).IsEmpty());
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
	TestTrue(TEXT("Custom editor exposes query inputs and branch-scoped variables"),
		HasText(Graph.ToSharedRef(), TEXT("Query inputs")) && HasText(Graph.ToSharedRef(), TEXT("Intermediate variables")));
	TestTrue(TEXT("Custom workspace uses native GraphEditor"), FindWidget(Graph.ToSharedRef(), TEXT("SGraphEditor")).IsValid());
	TestTrue(TEXT("Stage palette is virtualized"), FindWidget(Graph.ToSharedRef(), TEXT("SListView")).IsValid());
	TestTrue(TEXT("Opening the workspace migrates the persisted graph"), Program->AuthoringGraph.Version == FNexusSpatialQueryGraph::CurrentVersion);
	UEdGraph* Native = GetSpatialEdGraphForAutomation(Graph.ToSharedRef());
	const int32 ContextCount = Program->AuthoringGraph.Nodes.FilterByPredicate([](const auto& Node)
	{
		return Node.Kind == ENexusSpatialGraphNodeKind::Context;
	}).Num();
	if (!TestTrue(TEXT("Native graph projects only visible structural nodes"), Native && ContextCount > 0 &&
		Native->Nodes.Num() == Program->AuthoringGraph.Nodes.Num() - ContextCount))
	{
		return false;
	}
	for (const UEdGraphNode* Node : Native->Nodes)
	{
		if (!TestNotNull(TEXT("Native graph contains valid visible nodes"), Node))
		{
			return false;
		}
		TestFalse(TEXT("Query input context is not a canvas node"), Program->AuthoringGraph.Nodes.ContainsByPredicate([Node](const auto& Entry)
		{
			return Entry.Id == Node->NodeGuid && Entry.Kind == ENexusSpatialGraphNodeKind::Context;
		}));
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			TestTrue(TEXT("Native canvas exposes only structural pins"), Pin &&
				(Pin->PinName == TEXT("FallbackIn") || Pin->PinName == TEXT("FallbackOut") ||
				Pin->PinName == TEXT("FlowIn") || Pin->PinName == TEXT("FlowOut") ||
				Pin->PinName == TEXT("PredicateIn") || Pin->PinName == TEXT("PredicateOut")));
		}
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialEditorNamedClipboardTest, "NexusAI.Spatial.Editor.NamedClipboard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialEditorNamedClipboardTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is unavailable in this automation host."));
		return true;
	}
	UNexusSpatialQueryProgram* Source = NewObject<UNexusSpatialQueryProgram>(GetTransientPackage(), NAME_None, RF_Transactional);
	Source->Branches.AddDefaulted();
	const int64 PointId = AddInput(*Source, EInput::Point);
	AddStage(*Source, 0, EKind::GeneratePoint);
	AddStage(*Source, 0, EKind::MeasureDistance);
	AddStage(*Source, 0, EKind::Score);
	const TSharedPtr<SWidget> Workspace = MakeSpatialWorkspaceForAutomation(*Source);
	if (!TestTrue(TEXT("Clipboard test workspace is valid"), Workspace.IsValid() && ValidateProgram(*Source).IsEmpty()))
	{
		return false;
	}
	using EPin = ENexusSpatialGraphPin;
	const FGuid Measurement = FindStageNode(*Source, EKind::MeasureDistance);
	const FGuid Score = FindStageNode(*Source, EKind::Score);
	const TArray<FGuid> Selection{Measurement, Score};
	if (!TestTrue(TEXT("Select measurement and its score"), SelectSpatialGraphNodesForAutomation(Workspace.ToSharedRef(), Selection)))
	{
		return false;
	}
	const FNexusSpatialQueryGraph Clipboard = CopySelectedSpatialGraphForAutomation(Workspace.ToSharedRef());
	TestEqual(TEXT("Copy contains only the two selected visible stages"), Clipboard.Nodes.FilterByPredicate([](const auto& Node)
	{
		return Node.Kind != ENexusSpatialGraphNodeKind::Context;
	}).Num(), 2);
	TestTrue(TEXT("Clipboard retains input identity for same-asset paste"), Clipboard.Nodes.ContainsByPredicate([PointId](const auto& Node)
	{
		return Node.Kind == ENexusSpatialGraphNodeKind::Context && Node.InputId == PointId;
	}));
	TestTrue(TEXT("Clipboard preserves the internal variable binding"), Clipboard.Links.ContainsByPredicate([Measurement, Score](const auto& Link)
	{
		return Link.From == Measurement && Link.To == Score && Link.ToPin == EPin::MetricIn;
	}));
	TestTrue(TEXT("Clipboard records the measurement's external input binding"), Clipboard.Links.ContainsByPredicate([Measurement](const auto& Link)
	{
		return Link.To == Measurement && Link.ToPin == EPin::ContextIn;
	}));

	// Use a second asset with coincident input IDs and node GUIDs to test source-asset scoping.
	UNexusSpatialQueryProgram* Destination = DuplicateObject(Source, GetTransientPackage());
	const TSharedPtr<SWidget> OtherWorkspace = MakeSpatialWorkspaceForAutomation(*Destination);
	if (!TestTrue(TEXT("Second workspace is valid"), OtherWorkspace.IsValid()))
	{
		return false;
	}
	const auto FindPasted = [](const UNexusSpatialQueryProgram& Program, EKind Kind, FGuid Original)
	{
		const auto* Node = Program.AuthoringGraph.Nodes.FindByPredicate([Kind, Original](const auto& Entry)
		{
			return Entry.Kind == ENexusSpatialGraphNodeKind::Stage && Entry.Stage.Kind == Kind && Entry.Id != Original;
		});
		return Node ? Node->Id : FGuid{};
	};
	PasteSpatialGraphForAutomation(OtherWorkspace.ToSharedRef(), Clipboard, false);
	FlushSpatialWorkspaceForAutomation(OtherWorkspace.ToSharedRef());
	const FGuid ForeignMeasurement = FindPasted(*Destination, EKind::MeasureDistance, Measurement);
	const FGuid ForeignScore = FindPasted(*Destination, EKind::Score, Score);
	if (!TestTrue(TEXT("Cross-asset paste creates new stage identities"), ForeignMeasurement.IsValid() && ForeignScore.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("Cross-asset paste remaps internal metric binding"), GetMeasurementBinding(*Destination, ForeignScore) == ForeignMeasurement);
	TestTrue(TEXT("Cross-asset paste does not bind to a coincident external input ID"),
		GetInputBinding(*Destination, ForeignMeasurement, EPin::ContextIn) == 0);

	PasteSpatialGraphForAutomation(Workspace.ToSharedRef(), Clipboard, true);
	FlushSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
	const FGuid PastedMeasurement = FindPasted(*Source, EKind::MeasureDistance, Measurement);
	const FGuid PastedScore = FindPasted(*Source, EKind::Score, Score);
	if (!TestTrue(TEXT("Same-asset paste creates new stage identities"), PastedMeasurement.IsValid() && PastedScore.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("Same-asset paste retains valid external input binding"), GetInputBinding(*Source, PastedMeasurement, EPin::ContextIn) == PointId);
	TestTrue(TEXT("Same-asset paste remaps score to the copied producer"), GetMeasurementBinding(*Source, PastedScore) == PastedMeasurement);
	TestTrue(TEXT("Source measurement and score are unchanged"), GetMeasurementBinding(*Source, Score) == Measurement);
	if (!TestTrue(TEXT("Paste can be undone as one transaction"), GEditor && GEditor->UndoTransaction() &&
		!FindPasted(*Source, EKind::MeasureDistance, Measurement).IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("Redo restores remapped IDs and links"), GEditor->RedoTransaction() &&
		FindPasted(*Source, EKind::MeasureDistance, Measurement) == PastedMeasurement &&
		GetMeasurementBinding(*Source, PastedScore) == PastedMeasurement);
	RefreshSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
	const TArray<FGuid> DeleteSelection{PastedMeasurement};
	const FKeyEvent DeleteKey(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0);
	TestTrue(TEXT("Select pasted measurement for deletion"), SelectSpatialGraphNodesForAutomation(Workspace.ToSharedRef(), DeleteSelection));
	TestTrue(TEXT("Delete shortcut removes pasted measurement"), ProcessSpatialGraphShortcutForAutomation(Workspace.ToSharedRef(), DeleteKey));
	FlushSpatialWorkspaceForAutomation(Workspace.ToSharedRef());
	TestTrue(TEXT("Deleting producer clears its consumer binding only"),
		!FindPasted(*Source, EKind::MeasureDistance, Measurement).IsValid() &&
		!GetMeasurementBinding(*Source, PastedScore).IsValid() && GetMeasurementBinding(*Source, Score) == Measurement);
	TestTrue(TEXT("Undo restores deleted producer and consumer link"), GEditor->UndoTransaction() &&
		GetMeasurementBinding(*Source, PastedScore) == PastedMeasurement);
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
	const TSharedPtr<SWidget> SearchWidget = FindWidget(Graph.ToSharedRef(), TEXT("SSearchBox"), TEXT("SpatialStagePaletteSearch"));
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
