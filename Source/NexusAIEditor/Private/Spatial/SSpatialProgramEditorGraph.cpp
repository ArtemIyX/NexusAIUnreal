#include "SSpatialProgramEditor.h"
#include "SSpatialNativeGraph.h"
#include "Widgets/Layout/SSplitter.h"

namespace Nexus::Spatial::Editor
{
TSharedRef<SWidget> SSpatialProgramEditor::MakeGraphWorkspace()
{
	const TSharedRef<SWidget> GraphPanel =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(9, 6))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[SNew(STextBlock).Text(Text(TEXT("Query graph"))).ColorAndOpacity(FStyle::Color(TEXT("Accent"))).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
				[Button(Text(TEXT("+ Result")), FOnClicked::CreateLambda([this] { return NativeGraph->AddResult(); }))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
				[Button(Text(TEXT("+ Comment")), FOnClicked::CreateLambda([this] { return NativeGraph->AddComment(); }))]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)
				[Button(Text(TEXT("Auto layout")), FOnClicked::CreateLambda([this] { return NativeGraph->AutoLayout(); }))]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SAssignNew(NativeGraph, SSpatialNativeGraph)
				.Asset(Asset.Get())
				.OnGraphChanged(FSimpleDelegate::CreateSP(this, &SSpatialProgramEditor::OnNativeGraphChanged))
				.OnNodeSelected(FOnSpatialGraphNodeSelected::CreateSP(this, &SSpatialProgramEditor::OnNativeNodeSelected))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(FMargin(10, 7))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[Hint(Text(TEXT("Stages run top to bottom. Fallback runs left to right when empty. Bind named values on each stage.")))]

			]
		];
	return SNew(SSplitter).Orientation(Orient_Vertical).PhysicalSplitterHandleSize(4)
		+ SSplitter::Slot().Value(0.76F).MinSize(260)[GraphPanel]
		+ SSplitter::Slot().Value(0.24F).MinSize(125)[MakeTests()];
}

void SSpatialProgramEditor::RebuildGraph()
{
	if (NativeGraph && bProjectGraph)
	{
		TGuardValue<bool> RefreshGuard(bRefreshingGraph, true);
		NativeGraph->RefreshFromAsset();
	}
	else if (NativeGraph)
	{
		NativeGraph->RefreshBindings();
	}
	bProjectGraph = false;
}

FText SSpatialProgramEditor::NodeLabel(FGuid Id) const
{
	if (const FNexusSpatialGraphNode* Node = GraphNode(Id))
	{
		if (Node->Kind == ENexusSpatialGraphNodeKind::Stage)
		{
			return Node->Stage.Label.IsNone() ? StageName(Node->Stage.Kind) : FText::FromName(Node->Stage.Label);
		}
		return FText::FromName(Node->Label);
	}
	return Text(TEXT("Missing stage"));
}

FText SSpatialProgramEditor::BranchLabel(FGuid Id) const
{
	const TArray<FGuid> Branches = OrderedBranches();
	const int32 Index = Branches.IndexOfByKey(Id);
	const FNexusSpatialGraphNode* Branch = GraphNode(Id);
	if (!Branch || Branch->Kind != ENexusSpatialGraphNodeKind::Branch)
	{
		return Text(TEXT("Unassigned branch"));
	}
	const FText Role = Text(Index == 0 ? TEXT("Primary") : Index != INDEX_NONE ? TEXT("Fallback") : TEXT("Unconnected"));
	return Branch->Label.IsNone() ? Role : Text(FString::Printf(TEXT("%s · %s"), *Role.ToString(), *Branch->Label.ToString()));
}

#if WITH_DEV_AUTOMATION_TESTS
UEdGraph* SSpatialProgramEditor::GetEdGraphForAutomation() const
{
	return NativeGraph ? NativeGraph->GetEdGraph() : nullptr;
}

FNexusSpatialQueryGraph SSpatialProgramEditor::CopySelectedGraphForAutomation() const
{
	return NativeGraph ? NativeGraph->CopySelectedForAutomation() : FNexusSpatialQueryGraph();
}

void SSpatialProgramEditor::PasteGraphForAutomation(const FNexusSpatialQueryGraph& Clipboard, bool bSameAsset)
{
	if (NativeGraph)
	{
		NativeGraph->PasteGraphForAutomation(Clipboard, bSameAsset);
	}
}

bool SSpatialProgramEditor::SelectNodesForAutomation(TConstArrayView<FGuid> NodeIds)
{
	return NativeGraph && NativeGraph->SelectNodesForAutomation(NodeIds);
}

bool SSpatialProgramEditor::ProcessShortcutForAutomation(const FKeyEvent& Event)
{
	return NativeGraph && NativeGraph->ProcessShortcutForAutomation(Event);
}

bool SSpatialProgramEditor::SpawnShortcutForAutomation(const FInputChord& Chord, const FVector2f& Location)
{
	return NativeGraph && NativeGraph->SpawnShortcutForAutomation(Chord, Location);
}
#endif
}
