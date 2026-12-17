#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AssetDefinitionRegistry.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Spatial/SpatialProgramEditorModel.h"
#include "Spatial/SpatialEditorTestSupport.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Layout/Children.h"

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
	if (const TSharedPtr<SButton> Add = FindButton(Graph.ToSharedRef(), TEXT("Deduplicate")))
	{
		Add->SimulateClick();
		TestTrue(TEXT("Native graph palette adds the stage"),
			Program->Branches[0].Stages.ContainsByPredicate([](const auto& Entry) { return Entry.Kind == EKind::Deduplicate; }));
		TestTrue(TEXT("Edited graph remains cookable"), ValidateProgram(*Program).IsEmpty());
		TestTrue(TEXT("Graph stage addition is undoable"), GEditor && GEditor->UndoTransaction() &&
			!Program->Branches[0].Stages.ContainsByPredicate([](const auto& Entry) { return Entry.Kind == EKind::Deduplicate; }));
		TestTrue(TEXT("Graph stage addition is redoable"), GEditor && GEditor->RedoTransaction() &&
			Program->Branches[0].Stages.ContainsByPredicate([](const auto& Entry) { return Entry.Kind == EKind::Deduplicate; }));
	}
	else
	{
		AddError(TEXT("Deduplicate palette entry was missing."));
	}
	return true;
}
}
#endif
