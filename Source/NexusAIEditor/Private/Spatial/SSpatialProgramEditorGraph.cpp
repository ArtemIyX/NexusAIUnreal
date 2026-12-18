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
			[Hint(Text(TEXT("Wire candidate stages and typed inputs. Fallback links run when the preceding branch is empty.")))]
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
	bProjectGraph = false;
}

FText SSpatialProgramEditor::ConnectedSourceLabel(ENexusSpatialGraphPin Pin) const
{
	if (Asset.IsValid())
	{
		const auto* Link = Asset->AuthoringGraph.Links.FindByPredicate([this, Pin](const FNexusSpatialGraphLink& Candidate)
		{
			return Candidate.To == SelectedGraphId && Candidate.ToPin == Pin;
		});
		if (const auto* Node = Link ? GraphNode(Link->From) : nullptr)
		{
			if (Node->Kind == ENexusSpatialGraphNodeKind::Context)
			{
				if (const auto* Definition = Input(Node->InputId))
				{
					return FText::FromName(Definition->Label);
				}
			}
			if (Node->Kind == ENexusSpatialGraphNodeKind::Stage)
			{
				return Node->Stage.Label.IsNone() ? StageName(Node->Stage.Kind) : FText::FromName(Node->Stage.Label);
			}
			return FText::FromName(Node->Label);
		}
	}
	return Text(TEXT("Not connected"));
}

#if WITH_DEV_AUTOMATION_TESTS
UEdGraph* SSpatialProgramEditor::GetEdGraphForAutomation() const
{
	return NativeGraph ? NativeGraph->GetEdGraph() : nullptr;
}
#endif
}
