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
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Views/STableViewBase.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Text/STextBlock.h"
#include "Layout/Children.h"
#include "Layout/ArrangedChildren.h"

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

bool TextFitsLayout(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry)
{
	if (Widget->GetType() == FName(TEXT("STextBlock")))
	{
		const FVector2D Desired = Widget->GetDesiredSize();
		const FVector2D Actual = Geometry.GetLocalSize();
		if (Desired.Y > Actual.Y + 1.0F || Desired.X > Actual.X + 1.0F)
		{
			UE_LOG(LogTemp, Display, TEXT("Graph label '%s' desired %s, allotted %s"), *StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString(), *Desired.ToString(), *Actual.ToString());
			return false;
		}
	}
	FArrangedChildren Children(EVisibility::All);
	Widget->ArrangeChildren(Geometry, Children);
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const FArrangedWidget& Child = Children[Index];
		if (!TextFitsLayout(Child.Widget, Child.Geometry))
		{
			return false;
		}
	}
	return true;
}

bool CanvasFitsChildren(const TSharedRef<SWidget>& Root, float LayoutScale = 1.0F)
{
	const TSharedPtr<SWidget> Canvas = FindWidget(Root, TEXT("SConstraintCanvas"));
	if (!Canvas)
	{
		return false;
	}
	Canvas->SlatePrepass(LayoutScale);
	FArrangedChildren Arranged(EVisibility::All);
	Canvas->ArrangeChildren(FGeometry::MakeRoot(Canvas->GetDesiredSize(), FSlateLayoutTransform(LayoutScale)), Arranged);
	for (int32 Index = 0; Index < Arranged.Num(); ++Index)
	{
		const FArrangedWidget& Child = Arranged[Index];
		if (Child.Geometry.GetLocalSize().Y + 1.0F < Child.Widget->GetDesiredSize().Y || !TextFitsLayout(Child.Widget, Child.Geometry))
		{
			return false;
		}
	}
	return Arranged.Num() > 0;
}

bool GraphFontsReadable(const TSharedRef<SWidget>& Root, float Zoom)
{
	if (Root->GetType() == FName(TEXT("STextBlock")))
	{
		return StaticCastSharedRef<STextBlock>(Root)->GetFont().Size * Zoom >= 9.9F;
	}
	FChildren* Children = Root->GetAllChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (!GraphFontsReadable(Children->GetChildAt(Index), Zoom))
		{
			return false;
		}
	}
	return true;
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
	TestTrue(TEXT("Canvas slots fit long node captions, nested groups and native add controls"), CanvasFitsChildren(Graph.ToSharedRef()));
	TestTrue(TEXT("Graph labels fit at reduced zoom"), CanvasFitsChildren(Graph.ToSharedRef(), 0.8F));
	TestTrue(TEXT("Graph labels fit at elevated DPI"), CanvasFitsChildren(Graph.ToSharedRef(), 1.25F));
	TestTrue(TEXT("Stage palette is virtualized"), FindWidget(Graph.ToSharedRef(), TEXT("SListView")).IsValid());
	const TSharedPtr<SButton> ZoomOut = FindButton(Graph.ToSharedRef(), TEXT("−"));
	const TSharedPtr<SWidget> ZoomBar = ZoomOut ? ZoomOut->GetParentWidget() : nullptr;
	const TSharedPtr<SButton> ZoomIn = ZoomBar ? FindButton(ZoomBar.ToSharedRef(), TEXT("+")) : nullptr;
	if (TestTrue(TEXT("Graph provides zoom controls"), ZoomOut.IsValid() && ZoomIn.IsValid()))
	{
		for (int32 Step = 0; Step < 5; ++Step)
		{
			ZoomOut->SimulateClick();
		}
		Graph->SlatePrepass(1.0F);
		TestTrue(TEXT("All text fits at the 50 percent zoom limit"), CanvasFitsChildren(Graph.ToSharedRef(), 0.5F));
		if (const auto Canvas = FindWidget(Graph.ToSharedRef(), TEXT("SConstraintCanvas")))
		{
			TestTrue(TEXT("Graph text remains at least ten logical font units at minimum zoom"), GraphFontsReadable(Canvas.ToSharedRef(), 0.5F));
		}
		TestTrue(TEXT("Minimum zoom fits at 125 percent DPI"), CanvasFitsChildren(Graph.ToSharedRef(), 0.625F));
		for (int32 Step = 1; Step <= 9; ++Step)
		{
			ZoomIn->SimulateClick();
			const float Zoom = FMath::Min(0.5F + 0.1F * Step, 1.35F);
			Graph->SlatePrepass(1.0F);
			TestTrue(FString::Printf(TEXT("All text fits at %.0f percent zoom"), Zoom * 100), CanvasFitsChildren(Graph.ToSharedRef(), Zoom));
			if (const auto Canvas = FindWidget(Graph.ToSharedRef(), TEXT("SConstraintCanvas")))
			{
				TestTrue(FString::Printf(TEXT("Readable text size at %.0f percent zoom"), Zoom * 100), GraphFontsReadable(Canvas.ToSharedRef(), Zoom));
			}
		}
		TestTrue(TEXT("Maximum zoom fits at 125 percent DPI"), CanvasFitsChildren(Graph.ToSharedRef(), 1.35F * 1.25F));
	}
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
	const TSharedPtr<SWidget> Canvas = FindWidget(Graph.ToSharedRef(), TEXT("SConstraintCanvas"));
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
	TestTrue(TEXT("Scrolling and filtering never reconstruct the large graph canvas"), FindWidget(Graph.ToSharedRef(), TEXT("SConstraintCanvas")) == Canvas);
	const int32 OriginalStageCount = Program->Branches[0].Stages.Num();
	AddInfo(FString::Printf(TEXT("Headless Slate palette, %d-stage graph, 180 x 160 viewport: %d scroll updates, mean %.3f ms, worst %.3f ms, search %.3f ms."),
		OriginalStageCount, ScrollUpdates, TotalMilliseconds / ScrollUpdates, WorstMilliseconds, FilterMilliseconds));
	if (const auto Add = MakeSpatialPaletteButtonForAutomation(Graph.ToSharedRef(), EKind::Deduplicate))
	{
		const double AddStart = FPlatformTime::Seconds();
		Add->SimulateClick();
		FlushSpatialWorkspaceForAutomation(Graph.ToSharedRef());
		Graph->SlatePrepass(1);
		const double AddMilliseconds = (FPlatformTime::Seconds() - AddStart) * 1000;
		TestEqual(TEXT("Palette click adds one stage to the large graph"), Program->Branches[0].Stages.Num(), OriginalStageCount + 1);
		TestTrue(TEXT("Adding a stage preserves the virtualized palette instance"), FindWidget(Graph.ToSharedRef(), TEXT("SListView")) == ListWidget);
		TestTrue(TEXT("Large graph remains valid after an interactive stage addition"), ValidateProgram(*Program).IsEmpty());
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
