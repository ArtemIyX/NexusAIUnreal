#include "Spatial/NexusSpatialEdGraph.h"

#include "ConnectionDrawingPolicy.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "SGraphNodeDefault.h"
#include "SGraphPanel.h"
#include "SGraphPin.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "SGraphNodeComment.h"
#include "ScopedTransaction.h"
#include "Spatial/SpatialGraphNodeRegistry.h"
#include "Spatial/SpatialProgramEditorModel.h"

#define LOCTEXT_NAMESPACE "NexusSpatialEdGraph"

using namespace Nexus::Spatial;
using namespace Nexus::Spatial::Editor;

namespace
{
// Only a model-to-graph projection replacement invalidates every visual node.
bool bReplacingProjection = false;

// Display colors are specified in sRGB and converted to Slate's linear color space.
FLinearColor GraphColor(uint8 Red, uint8 Green, uint8 Blue)
{
	return FLinearColor::FromSRGBColor(FColor(Red, Green, Blue));
}

const FLinearColor GraphBodyColor = GraphColor(28, 30, 36);
const FLinearColor GraphTextColor = GraphColor(248, 249, 252);
const FLinearColor GraphSecondaryTextColor = GraphColor(213, 219, 231);
const FLinearColor GraphAccentColor = GraphColor(185, 166, 255);
const FLinearColor GraphOutlineColor = GraphColor(70, 75, 87);
const FLinearColor GraphErrorColor = GraphColor(255, 146, 137);

FName PinName(ENexusSpatialGraphPin Pin)
{
	static const FName Names[] = {
		TEXT("FallbackIn"), TEXT("FallbackOut"), TEXT("FlowIn"), TEXT("FlowOut"), TEXT("ContextOut"), TEXT("ContextIn"),
		TEXT("MetricOut"), TEXT("MetricIn"), TEXT("ScalarIn"), TEXT("PredicateOut"), TEXT("PredicateIn")
	};
	const int32 Index = static_cast<int32>(Pin);
	return Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(Names)) ? Names[Index] : NAME_None;
}

FName PinCategory(ESpatialGraphPinType Type)
{
	switch (Type)
	{
	case ESpatialGraphPinType::Fallback: return TEXT("Fallback");
	case ESpatialGraphPinType::Candidates: return TEXT("Candidates");
	case ESpatialGraphPinType::Point: return TEXT("Point");
	case ESpatialGraphPinType::PointSet: return TEXT("PointSet");
	case ESpatialGraphPinType::Scalar: return TEXT("Scalar");
	case ESpatialGraphPinType::Metric: return TEXT("Metric");
	case ESpatialGraphPinType::Predicate: return TEXT("Predicate");
	case ESpatialGraphPinType::PointOrSet: return TEXT("PointOrSet");
	}
	return NAME_None;
}

UNexusSpatialEdGraph* NativeGraph(const UEdGraphNode* Node)
{
	return Node ? Cast<UNexusSpatialEdGraph>(Node->GetGraph()) : nullptr;
}

bool MakeLink(const UEdGraphPin* A, const UEdGraphPin* B, FNexusSpatialGraphLink& Link)
{
	if (!A || !B || A->Direction == B->Direction || !A->GetOwningNode() || !B->GetOwningNode())
	{
		return false;
	}
	const UEdGraphPin* Output = A->Direction == EGPD_Output ? A : B;
	const UEdGraphPin* Input = Output == A ? B : A;
	const UEnum* Enum = StaticEnum<ENexusSpatialGraphPin>();
	const int64 From = Enum->GetValueByNameString(Output->PinName.ToString());
	const int64 To = Enum->GetValueByNameString(Input->PinName.ToString());
	if (From == INDEX_NONE || To == INDEX_NONE)
	{
		return false;
	}
	Link.From = Output->GetOwningNode()->NodeGuid;
	Link.To = Input->GetOwningNode()->NodeGuid;
	Link.FromPin = static_cast<ENexusSpatialGraphPin>(From);
	Link.ToPin = static_cast<ENexusSpatialGraphPin>(To);
	return true;
}

void AssignLinkOrder(const FNexusSpatialQueryGraph& Graph, FNexusSpatialGraphLink& Link)
{
	if (Link.ToPin != ENexusSpatialGraphPin::PredicateIn)
	{
		return;
	}
	TSet<int32> Used;
	for (const FNexusSpatialGraphLink& Existing : Graph.Links)
	{
		if (Existing.To == Link.To && Existing.ToPin == Link.ToPin)
		{
			Used.Add(Existing.Order);
			if (Existing.Order < MAX_int32)
			{
				Link.Order = FMath::Max(Link.Order, Existing.Order + 1);
			}
		}
	}
	if (Used.Contains(Link.Order))
	{
		Link.Order = 0;
		while (Used.Contains(Link.Order))
		{
			++Link.Order;
		}
	}
}

bool SameLink(const FNexusSpatialGraphLink& Left, const FNexusSpatialGraphLink& Right)
{
	return Left.From == Right.From && Left.To == Right.To
		&& Left.FromPin == Right.FromPin && Left.ToPin == Right.ToPin;
}

enum class ESpatialPinSide : uint8
{
	Top,
	Bottom,
	Left,
	Right
};

ESpatialPinSide PinSide(const UEdGraphPin* Pin)
{
	if (!Pin)
	{
		return ESpatialPinSide::Right;
	}
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::FlowIn) || Pin->PinName == PinName(ENexusSpatialGraphPin::FallbackIn))
	{
		return ESpatialPinSide::Top;
	}
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::FlowOut))
	{
		return ESpatialPinSide::Bottom;
	}
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::FallbackOut))
	{
		const UEdGraphNode* Node = Pin->GetOwningNode();
		return Node && !Node->FindPin(PinName(ENexusSpatialGraphPin::FallbackIn), EGPD_Input)
			? ESpatialPinSide::Bottom : ESpatialPinSide::Right;
	}
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::PredicateIn))
	{
		return ESpatialPinSide::Right;
	}
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::PredicateOut))
	{
		return ESpatialPinSide::Left;
	}
	return Pin->Direction == EGPD_Input ? ESpatialPinSide::Left : ESpatialPinSide::Right;
}

FText PinCaption(FName Name)
{
	if (Name == PinName(ENexusSpatialGraphPin::ContextIn) || Name == PinName(ENexusSpatialGraphPin::ContextOut))
	{
		return LOCTEXT("ContextPin", "Context");
	}
	if (Name == PinName(ENexusSpatialGraphPin::MetricIn) || Name == PinName(ENexusSpatialGraphPin::MetricOut))
	{
		return LOCTEXT("MetricPin", "Metric");
	}
	if (Name == PinName(ENexusSpatialGraphPin::ScalarIn))
	{
		return LOCTEXT("ScalarPin", "Parameter");
	}
	if (Name == PinName(ENexusSpatialGraphPin::FallbackIn) || Name == PinName(ENexusSpatialGraphPin::FallbackOut))
	{
		return LOCTEXT("FallbackPin", "Fallback");
	}
	if (Name == PinName(ENexusSpatialGraphPin::PredicateIn))
	{
		return LOCTEXT("PredicatesPin", "Children");
	}
	if (Name == PinName(ENexusSpatialGraphPin::PredicateOut))
	{
		return LOCTEXT("PredicatePin", "Predicate");
	}
	return LOCTEXT("CandidatesPin", "Candidates");
}

FText ConnectedPinCaption(const UEdGraphPin* Pin)
{
	if (!Pin)
	{
		return FText::GetEmpty();
	}
	const FText Caption = PinCaption(Pin->PinName);
	if (Pin->PinName == PinName(ENexusSpatialGraphPin::PredicateIn))
	{
		return FText::Format(LOCTEXT("ChildCount", "{0} ({1})"), Caption, FText::AsNumber(Pin->LinkedTo.Num()));
	}
	if (Pin->Direction == EGPD_Input && !Pin->LinkedTo.IsEmpty())
	{
		const UEdGraphPin* Source = Pin->LinkedTo[0];
		const UEdGraphNode* SourceNode = Source ? Source->GetOwningNode() : nullptr;
		if (SourceNode)
		{
			return FText::Format(LOCTEXT("ConnectedSource", "{0}: {1}"), Caption,
				SourceNode->GetNodeTitle(ENodeTitleType::ListView));
		}
	}
	return Caption;
}

// Slate evaluates text attributes while painting. Recompute descriptions only after an authoring edit.
struct FPinCaptionCache
{
	explicit FPinCaptionCache(const TSharedRef<SGraphPin>& InPin) : Pin(InPin) {}

	FText Get()
	{
		const TSharedPtr<SGraphPin> Widget = Pin.Pin();
		const UEdGraphPin* PinObject = Widget ? Widget->GetPinObj() : nullptr;
		const UNexusSpatialEdGraph* Graph = PinObject ? NativeGraph(PinObject->GetOwningNode()) : nullptr;
		if (!Graph)
		{
			return FText::GetEmpty();
		}
		if (Revision != Graph->CaptionRevision)
		{
			CachedCaption = ConnectedPinCaption(PinObject);
			Revision = Graph->CaptionRevision;
		}
		return CachedCaption;
	}

	TWeakPtr<SGraphPin> Pin;
	uint64 Revision = MAX_uint64;
	FText CachedCaption;
};

FText PhaseName(EProgramPhase Phase);

FText NodeCategory(const UEdGraphNode* Node)
{
	const UNexusSpatialEdGraph* Graph = NativeGraph(Node);
	const FNexusSpatialGraphNode* Record = Graph && Node ? Graph->FindRecord(Node->NodeGuid) : nullptr;
	if (!Record)
	{
		return FText::GetEmpty();
	}
	switch (Record->Kind)
	{
	case ENexusSpatialGraphNodeKind::Root:
		return LOCTEXT("RootCategory", "Spatial query");
	case ENexusSpatialGraphNodeKind::Branch:
		return LOCTEXT("BranchCategory", "Ordered alternative");
	case ENexusSpatialGraphNodeKind::Result:
		return LOCTEXT("ResultCategory", "Result");
	case ENexusSpatialGraphNodeKind::Context:
		return LOCTEXT("ContextCategory", "Query input");
	case ENexusSpatialGraphNodeKind::Stage:
		return PhaseName(PhaseOf(Record->Stage.Kind));
	default:
		return FText::GetEmpty();
	}
}

FVector2f OutwardDirection(ESpatialPinSide Side)
{
	switch (Side)
	{
	case ESpatialPinSide::Top:
		return FVector2f(0.0f, -1.0f);
	case ESpatialPinSide::Bottom:
		return FVector2f(0.0f, 1.0f);
	case ESpatialPinSide::Left:
		return FVector2f(-1.0f, 0.0f);
	default:
		return FVector2f(1.0f, 0.0f);
	}
}

FVector2f PinAnchor(const FGeometry& Geometry, ESpatialPinSide Side)
{
	const FVector2f Size(Geometry.GetLocalSize());
	const FVector2f Direction = OutwardDirection(Side);
	return FVector2f(Geometry.LocalToAbsolute(Size * (FVector2f(0.5f, 0.5f) + Direction * 0.5f)));
}

bool IsReferencePin(const UEdGraphPin* Pin)
{
	return Pin && Pin->PinType.PinCategory != PinCategory(ESpatialGraphPinType::Candidates)
		&& Pin->PinType.PinCategory != PinCategory(ESpatialGraphPinType::Fallback)
		&& Pin->PinType.PinCategory != PinCategory(ESpatialGraphPinType::Predicate);
}

class FSpatialConnectionDrawingPolicy final : public FConnectionDrawingPolicy
{
public:
	FSpatialConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer, float Zoom, const FSlateRect& ClippingRect,
		FSlateWindowElementList& DrawElements, bool bInShowAllReferenceWires)
		: FConnectionDrawingPolicy(BackLayer, FrontLayer, Zoom, ClippingRect, DrawElements)
		, bShowAllReferenceWires(bInShowAllReferenceWires)
	{
		ArrowImage = nullptr;
		ArrowRadius = FVector2f::ZeroVector;
	}

	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params) override
	{
		FConnectionDrawingPolicy::DetermineWiringStyle(OutputPin, InputPin, Params);
		if (!OutputPin)
		{
			return;
		}
		const bool bReference = IsReferencePin(OutputPin);
		const bool bFocused = !InputPin || IsFocused(OutputPin) || IsFocused(InputPin);
		const UEdGraphSchema* Schema = OutputPin->GetSchema();
		Params.WireColor = Schema ? Schema->GetPinTypeColor(OutputPin->PinType) : FLinearColor::White;
		Params.WireThickness = bReference ? 1.5f : 2.25f;
		Params.bUserFlag1 = bReference && !bShowAllReferenceWires && !bFocused;
		if (bReference && !bFocused)
		{
			Params.WireColor.A *= 0.65f;
		}
		if (!HoveredPins.IsEmpty() && InputPin)
		{
			ApplyHoverDeemphasis(OutputPin, InputPin, Params.WireThickness, Params.WireColor);
		}
	}

	virtual void DrawSplineWithArrow(const FGeometry& StartGeometry, const FGeometry& EndGeometry, const FConnectionParams& Params) override
	{
		if (Params.bUserFlag1)
		{
			return;
		}
		const ESpatialPinSide StartSide = PinSide(Params.AssociatedPin1);
		const ESpatialPinSide EndSide = PinSide(Params.AssociatedPin2);
		DrawDirectionalConnection(PinAnchor(StartGeometry, StartSide), PinAnchor(EndGeometry, EndSide),
			OutwardDirection(StartSide), -OutwardDirection(EndSide), Params);
	}

	virtual void DrawPreviewConnector(const FGeometry& PinGeometry, const FVector2f& StartPoint, const FVector2f& EndPoint, UEdGraphPin* Pin) override
	{
		if (!Pin)
		{
			return;
		}
		FConnectionParams Params;
		DetermineWiringStyle(Pin, nullptr, Params);
		const ESpatialPinSide Side = PinSide(Pin);
		const FVector2f Direction = OutwardDirection(Side);
		const FVector2f Anchor = PinAnchor(PinGeometry, Side);
		if (Pin->Direction == EGPD_Output)
		{
			DrawDirectionalConnection(Anchor, EndPoint, Direction, Direction, Params);
		}
		else
		{
			DrawDirectionalConnection(StartPoint, Anchor, -Direction, -Direction, Params);
		}
	}

private:
	bool IsFocused(const UEdGraphPin* Pin) const
	{
		return Pin && (HoveredPins.Contains(Pin) || SelectedGraphNodes.Contains(Pin->GetOwningNode()));
	}

	void DrawDirectionalConnection(const FVector2f& Start, const FVector2f& End, const FVector2f& StartDirection,
		const FVector2f& EndDirection, const FConnectionParams& Params)
	{
		FConnectionParams Directional = Params;
		const float Length = FMath::Clamp(FVector2f::Distance(Start, End) * 0.65f, 20.0f, 180.0f);
		Directional.StartTangent = StartDirection * Length;
		Directional.EndTangent = EndDirection * Length;
		DrawConnection(WireLayerID, Start, End, Directional);
	}

	bool bShowAllReferenceWires;
};

class SSpatialGraphNode : public SGraphNodeDefault
{
public:
	void Construct(const FArguments&, UNexusSpatialEdGraphNode* Node)
	{
		SGraphNodeDefault::Construct(SGraphNodeDefault::FArguments().GraphNodeObj(Node));
	}

	virtual void UpdateGraphNode() override
	{
		InputPins.Reset();
		OutputPins.Reset();
		TopPins.Reset();
		BottomPins.Reset();
		LeftNodeBox.Reset();
		RightNodeBox.Reset();
		SetupErrorReporting();
		const TSharedRef<SNodeTitle> Title = SNew(SNodeTitle, GraphNode);

		ContentScale.Bind(this, &SGraphNode::GetContentScale);
		SetToolTipText(GraphNode->GetNodeTitle(ENodeTitleType::FullTitle));
		GetOrAddSlot(ENodeZone::Center)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(260.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
				.BorderBackgroundColor(this, &SSpatialGraphNode::FrameColor)
				.Padding(2.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
					.BorderBackgroundColor(GraphBodyColor)
					.Padding(0.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[
							SAssignNew(TopPins, SHorizontalBox)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(GraphNode->GetNodeTitleColor())
							.Padding(FMargin(9.0f, 5.0f))
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()
								[
									SNew(STextBlock)
									.Text(NodeCategory(GraphNode))
									.Font(FAppStyle::GetFontStyle("SmallFont"))
									.ColorAndOpacity(GraphSecondaryTextColor)
								]
								+ SVerticalBox::Slot().AutoHeight()
								[
									CreateTitleWidget(Title)
								]
								+ SVerticalBox::Slot().AutoHeight()
								[
									Title
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
							.BorderBackgroundColor(GraphBodyColor)
							.Padding(FMargin(3.0f, 4.0f))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().FillWidth(1.0f)
								[
									SAssignNew(LeftNodeBox, SVerticalBox)
								]
								+ SHorizontalBox::Slot().FillWidth(1.0f)
								[
									SAssignNew(RightNodeBox, SVerticalBox)
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							ErrorReporting->AsWidget()
						]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[
							SAssignNew(BottomPins, SHorizontalBox)
						]
					]
				]
			]
		];
		CreatePinWidgets();
	}

	virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override
	{
		SGraphNodeDefault::MoveTo(NewPosition, NodeFilter, bMarkDirty);
		if (bMarkDirty)
		{
			if (UNexusSpatialEdGraph* Graph = NativeGraph(GraphNode))
			{
				Graph->SyncLayout();
			}
		}
	}

protected:
	virtual FLinearColor GetNodeTitleTextColor() const override
	{
		return GraphTextColor;
	}

	virtual TOptional<ETextOverflowPolicy> GetNameOverflowPolicy() const override
	{
		return ETextOverflowPolicy::Ellipsis;
	}

	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override
	{
		return SNew(SGraphPin, Pin);
	}

	virtual void AddPin(const TSharedRef<SGraphPin>& Pin) override
	{
		Pin->SetOwner(SharedThis(this));
		Pin->SetShowLabel(false);
		if (Pin->GetDirection() == EGPD_Input)
		{
			InputPins.Add(Pin);
		}
		else
		{
			OutputPins.Add(Pin);
		}

		const ESpatialPinSide Side = PinSide(Pin->GetPinObj());
		if (Side == ESpatialPinSide::Top || Side == ESpatialPinSide::Bottom)
		{
			TSharedPtr<SHorizontalBox>& Pins = Side == ESpatialPinSide::Top ? TopPins : BottomPins;
			Pins->AddSlot().AutoWidth().VAlign(VAlign_Center)[Pin];
			return;
		}

		const TSharedRef<FPinCaptionCache> Cache = MakeShared<FPinCaptionCache>(Pin);
		const auto Caption = [Cache] { return Cache->Get(); };
		const TSharedRef<SWidget> Label = SNew(STextBlock)
			.Text_Lambda(Caption)
			.ToolTipText_Lambda(Caption)
			.ColorAndOpacity(GraphTextColor)
			.Font(FAppStyle::GetFontStyle("NormalFont"))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis);

		TSharedPtr<SVerticalBox>& Pins = Side == ESpatialPinSide::Left ? LeftNodeBox : RightNodeBox;
		const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		if (Side == ESpatialPinSide::Left)
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Pin];
			Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[Label];
		}
		else
		{
			Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[Label];
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Pin];
		}
		Pins->AddSlot().AutoHeight().Padding(2.0f)[Row];
	}

private:
	FSlateColor FrameColor() const
	{
		if (const TSharedPtr<SGraphPanel> Panel = GetOwnerPanel(); Panel && Panel->SelectionManager.SelectedNodes.Contains(GraphNode))
		{
			return GraphAccentColor;
		}
		if (GraphNode->bHasCompilerMessage)
		{
			return GraphErrorColor;
		}
		return IsHovered() ? GraphColor(116, 121, 142) : GraphOutlineColor;
	}

	TSharedPtr<SHorizontalBox> TopPins;
	TSharedPtr<SHorizontalBox> BottomPins;
};

class SSpatialGraphComment : public SGraphNodeComment
{
public:
	void Construct(const FArguments&, UNexusSpatialEdGraphComment* Node)
	{
		SGraphNodeComment::Construct(SGraphNodeComment::FArguments(), Node);
	}

	virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override
	{
		SGraphNodeComment::MoveTo(NewPosition, NodeFilter, bMarkDirty);
		if (bMarkDirty)
		{
			if (UNexusSpatialEdGraph* Graph = NativeGraph(GraphNode))
			{
				Graph->SyncLayout();
			}
		}
	}

	virtual void EndUserInteraction() const override
	{
		SGraphNodeComment::EndUserInteraction();
		if (UNexusSpatialEdGraph* Graph = NativeGraph(GraphNode))
		{
			Graph->SyncLayout();
		}
	}
};

UEdGraphNode* ProjectNode(UNexusSpatialEdGraph& Graph, const FNexusSpatialGraphNode& Record)
{
	UEdGraphNode* Node = nullptr;
	if (Record.Kind == ENexusSpatialGraphNodeKind::Comment)
	{
		auto* Comment = NewObject<UNexusSpatialEdGraphComment>(&Graph, NAME_None, RF_Transient);
		Comment->NodeComment = Record.Label.ToString();
		Comment->CommentColor = GraphColor(71, 61, 91);
		Comment->CommentColor.A = 0.5f;
		Node = Comment;
	}
	else
	{
		Node = NewObject<UNexusSpatialEdGraphNode>(&Graph, NAME_None, RF_Transient);
	}
	Node->NodeGuid = Record.Id;
	Node->NodePosX = Record.Position.X;
	Node->NodePosY = Record.Position.Y;
	Node->NodeWidth = Record.Size.X;
	Node->NodeHeight = Record.Size.Y;
	Graph.Nodes.Add(Node);
	Graph.ProjectedNodes.Add(Record.Id, Node);
	Node->AllocateDefaultPins();
	return Node;
}

bool IsConnectedTo(const FNexusSpatialGraphLink& Link, FGuid Id)
{
	return Link.From == Id || Link.To == Id;
}

struct FCreateNodeAction : FEdGraphSchemaAction
{
	FNexusSpatialGraphNode Definition;

	FCreateNodeAction(FText Category, FText Title, FText Tooltip, FNexusSpatialGraphNode InDefinition)
		: FEdGraphSchemaAction(Category, Title, Tooltip, 0), Definition(MoveTemp(InDefinition))
	{
	}

	virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin,
		const FVector2f& Location, bool bSelectNewNode = true) override
	{
		UNexusSpatialEdGraph* Graph = Cast<UNexusSpatialEdGraph>(ParentGraph);
		if (!Graph)
		{
			return nullptr;
		}
		const FScopedTransaction Transaction(LOCTEXT("CreateNode", "Add spatial graph node"));
		UEdGraphNode* Node = nullptr;
		{
			TGuardValue<bool> Batch(Graph->bBatchEditing, true);
			Node = Graph->AddDefinition(Definition, Location);
			if (Node && FromPin)
			{
				for (UEdGraphPin* Pin : Node->Pins)
				{
					if (Graph->GetSchema()->TryCreateConnection(FromPin, Pin))
					{
						break;
					}
				}
			}
		}
		if (Node)
		{
			Graph->Changed();
			if (bSelectNewNode)
			{
				Graph->SelectNodeSet(TSet<const UEdGraphNode*> { Node }, true);
			}
		}
		return Node;
	}
};

FText PhaseName(EProgramPhase Phase)
{
	switch (Phase)
	{
	case EProgramPhase::Generate: return LOCTEXT("Generate", "Generate");
	case EProgramPhase::Transform: return LOCTEXT("Transform", "Transform");
	case EProgramPhase::Measure: return LOCTEXT("Measure", "Measure");
	case EProgramPhase::Filter: return LOCTEXT("Filter", "Filter");
	case EProgramPhase::Score: return LOCTEXT("Score", "Score");
	}
	return FText::GetEmpty();
}
}

UEdGraphNode* UNexusSpatialEdGraph::FindNode(FGuid Id) const
{
	return ProjectedNodes.FindRef(Id);
}

const FNexusSpatialGraphNode* UNexusSpatialEdGraph::FindRecord(FGuid Id) const
{
	const UNexusSpatialQueryProgram* Program = Asset.Get();
	return Program ? Program->AuthoringGraph.Nodes.FindByPredicate([Id](const FNexusSpatialGraphNode& Record)
	{
		return Record.Id == Id;
	}) : nullptr;
}

void UNexusSpatialEdGraph::RebuildProjection()
{
	TGuardValue<bool> Rebuilding(bRebuildingProjection, true);
	TGuardValue<bool> Purge(bReplacingProjection, true);
	++CaptionRevision;
	for (UEdGraphNode* Node : Nodes)
	{
		if (Node)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				Pin->BreakAllPinLinks(false, false);
			}
		}
	}
	Nodes.Reset();
	ProjectedNodes.Reset();
	if (const UNexusSpatialQueryProgram* Program = Asset.Get())
	{
		for (const FNexusSpatialGraphNode& Record : Program->AuthoringGraph.Nodes)
		{
			ProjectNode(*this, Record);
		}
		for (const FNexusSpatialGraphLink& Link : Program->AuthoringGraph.Links)
		{
			UEdGraphNode* From = FindNode(Link.From);
			UEdGraphNode* To = FindNode(Link.To);
			UEdGraphPin* Output = From ? From->FindPin(PinName(Link.FromPin), EGPD_Output) : nullptr;
			UEdGraphPin* Input = To ? To->FindPin(PinName(Link.ToPin), EGPD_Input) : nullptr;
			if (Output && Input && !Output->LinkedTo.Contains(Input))
			{
				Output->MakeLinkTo(Input, false);
			}
		}
	}
	NotifyGraphChanged();
}

int64 UNexusSpatialEdGraph::NextStageId() const
{
	TSet<int64> UsedIds;
	if (const UNexusSpatialQueryProgram* Program = Asset.Get())
	{
		for (const FNexusSpatialGraphNode& Record : Program->AuthoringGraph.Nodes)
		{
			if (Record.Kind == ENexusSpatialGraphNodeKind::Stage)
			{
				UsedIds.Add(Record.Stage.Id);
				UsedIds.Add(Record.GroupEndId);
			}
		}
	}
	int64 Id = 1;
	while (UsedIds.Contains(Id))
	{
		++Id;
	}
	return Id;
}

UEdGraphNode* UNexusSpatialEdGraph::AddDefinition(FNexusSpatialGraphNode Definition, const FVector2f& Location)
{
	UNexusSpatialQueryProgram* Program = Asset.Get();
	if (!Program || Definition.Kind == ENexusSpatialGraphNodeKind::Root
		|| !StaticEnum<ENexusSpatialGraphNodeKind>()->IsValidEnumValue(static_cast<int64>(Definition.Kind))
		|| (Definition.Kind == ENexusSpatialGraphNodeKind::Stage && !StaticEnum<ENexusSpatialProgramStageKind>()->IsValidEnumValue(static_cast<int64>(Definition.Stage.Kind))))
	{
		return nullptr;
	}
	if (Definition.Kind == ENexusSpatialGraphNodeKind::Context)
	{
		const FNexusSpatialGraphNode* Existing = Program->AuthoringGraph.Nodes.FindByPredicate([&Definition](const FNexusSpatialGraphNode& Record)
		{
			return Record.Kind == Definition.Kind && Record.InputId == Definition.InputId;
		});
		if (Existing)
		{
			return FindNode(Existing->Id);
		}
		if (!Program->Inputs.ContainsByPredicate([&Definition](const FNexusSpatialProgramInput& Input)
		{
			return Input.Id == Definition.InputId;
		}))
		{
			return nullptr;
		}
	}
	if (Definition.Kind == ENexusSpatialGraphNodeKind::Stage && Definition.Stage.Kind == ENexusSpatialProgramStageKind::EndGroup)
	{
		return nullptr;
	}
	const FScopedTransaction Transaction(LOCTEXT("AddNode", "Add spatial graph node"));
	Program->Modify();
	Definition.Id = FGuid::NewGuid();
	constexpr float LayoutLimit = 1000000.0f;
	Definition.Position = FIntPoint(FMath::RoundToInt(FMath::Clamp(Location.X, -LayoutLimit, LayoutLimit)),
		FMath::RoundToInt(FMath::Clamp(Location.Y, -LayoutLimit, LayoutLimit)));
	Definition.Size.X = FMath::Clamp(Definition.Size.X, 160, 100000);
	Definition.Size.Y = FMath::Clamp(Definition.Size.Y, 80, 100000);
	Definition.GroupEndId = 0;
	if (Definition.Kind == ENexusSpatialGraphNodeKind::Stage)
	{
		Definition.Stage.Id = NextStageId();
		Definition.Stage.InputId = 0;
		Definition.Stage.ParameterInputId = 0;
		if (PhaseOf(Definition.Stage.Kind) == EProgramPhase::Measure)
		{
			Definition.Stage.MetricSlot = INDEX_NONE;
		}
	}
	Program->AuthoringGraph.Nodes.Add(Definition);
	FNexusSpatialGraphNode& NewRecord = Program->AuthoringGraph.Nodes.Last();
	if (NewRecord.Kind == ENexusSpatialGraphNodeKind::Stage && IsGroup(NewRecord.Stage.Kind))
	{
		NewRecord.GroupEndId = NextStageId();
	}
	UEdGraphNode* Node = ProjectNode(*this, NewRecord);
	Changed();
	return Node;
}

void UNexusSpatialEdGraph::DeleteNodes(const TSet<FGuid>& Ids)
{
	UNexusSpatialQueryProgram* Program = Asset.Get();
	if (!Program)
	{
		return;
	}
	TSet<FGuid> Removable;
	for (FGuid Id : Ids)
	{
		const FNexusSpatialGraphNode* Record = FindRecord(Id);
		if (Record && Record->Kind != ENexusSpatialGraphNodeKind::Root)
		{
			Removable.Add(Id);
		}
	}
	if (Removable.IsEmpty())
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("DeleteNodes", "Delete spatial graph nodes"));
	Program->Modify();
	Program->AuthoringGraph.Links.RemoveAll([&Removable](const FNexusSpatialGraphLink& Link)
	{
		return Removable.Contains(Link.From) || Removable.Contains(Link.To);
	});
	Program->AuthoringGraph.Nodes.RemoveAll([&Removable](const FNexusSpatialGraphNode& Record)
	{
		return Removable.Contains(Record.Id);
	});
	for (FGuid Id : Removable)
	{
		if (UEdGraphNode* Node = FindNode(Id))
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				Pin->BreakAllPinLinks(false, false);
			}
			Nodes.Remove(Node);
			ProjectedNodes.Remove(Id);
		}
	}
	Changed();
}

void UNexusSpatialEdGraph::SyncLayout()
{
	UNexusSpatialQueryProgram* Program = Asset.Get();
	if (!Program)
	{
		return;
	}
	bool bChanged = false;
	for (FNexusSpatialGraphNode& Record : Program->AuthoringGraph.Nodes)
	{
		if (const UEdGraphNode* Node = FindNode(Record.Id))
		{
			const FIntPoint Position(Node->NodePosX, Node->NodePosY);
			if (Record.Position != Position)
			{
				Record.Position = Position;
				bChanged = true;
			}
			if (Record.Kind == ENexusSpatialGraphNodeKind::Comment)
			{
				const FIntPoint Size(Node->NodeWidth, Node->NodeHeight);
				const FName Label(*Node->NodeComment.Left(NAME_SIZE - 1));
				if (Record.Size != Size || Record.Label != Label)
				{
					Record.Size = Size;
					Record.Label = Label;
					bChanged = true;
				}
			}
		}
	}
	if (bChanged)
	{
		Program->MarkPackageDirty();
	}
}

void UNexusSpatialEdGraph::CopyLayoutFromAsset()
{
	if (const UNexusSpatialQueryProgram* Program = Asset.Get())
	{
		for (const FNexusSpatialGraphNode& Record : Program->AuthoringGraph.Nodes)
		{
			if (UEdGraphNode* Node = FindNode(Record.Id))
			{
				Node->NodePosX = Record.Position.X;
				Node->NodePosY = Record.Position.Y;
			}
		}
	}
	NotifyGraphChanged();
}

void UNexusSpatialEdGraph::Changed()
{
	if (bBatchEditing)
	{
		return;
	}
	++CaptionRevision;
	if (UNexusSpatialQueryProgram* Program = Asset.Get())
	{
		Program->MarkPackageDirty();
	}
	NotifyGraphChanged();
	OnAuthoringChanged.ExecuteIfBound();
}

void UNexusSpatialEdGraphNode::AllocateDefaultPins()
{
	if (UNexusSpatialEdGraph* Graph = NativeGraph(this))
	{
		if (const FNexusSpatialGraphNode* Record = Graph->FindRecord(NodeGuid))
		{
			if (const UNexusSpatialQueryProgram* Program = Graph->Asset.Get())
			{
				for (const FSpatialGraphPinDefinition& Pin : GetSpatialGraphPins(*Program, *Record))
				{
					UEdGraphPin* GraphPin = CreatePin(Pin.bOutput ? EGPD_Output : EGPD_Input, PinCategory(Pin.Type), PinName(Pin.Pin));
					GraphPin->PinFriendlyName = PinCaption(GraphPin->PinName);
				}
			}
		}
	}
}

FText UNexusSpatialEdGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const UNexusSpatialEdGraph* Graph = NativeGraph(this);
	const FNexusSpatialGraphNode* Record = Graph ? Graph->FindRecord(NodeGuid) : nullptr;
	if (!Record)
	{
		return FText::GetEmpty();
	}
	switch (Record->Kind)
	{
	case ENexusSpatialGraphNodeKind::Root: return LOCTEXT("Root", "Query");
	case ENexusSpatialGraphNodeKind::Branch:
		return Record->Label.IsNone() ? LOCTEXT("Branch", "Branch") : FText::FromName(Record->Label);
	case ENexusSpatialGraphNodeKind::Result: return LOCTEXT("Result", "Return candidates");
	case ENexusSpatialGraphNodeKind::Context:
		if (const UNexusSpatialQueryProgram* Program = Graph->Asset.Get())
		{
			const FNexusSpatialProgramInput* Input = Program->Inputs.FindByPredicate([Record](const FNexusSpatialProgramInput& Item)
			{
				return Item.Id == Record->InputId;
			});
			if (Input)
			{
				return Input->Label.IsNone() ? InputKindName(Input->Kind) : FText::FromName(Input->Label);
			}
		}
		return LOCTEXT("MissingContext", "Missing context");
	case ENexusSpatialGraphNodeKind::Stage:
		return Record->Stage.Label.IsNone() ? StageName(Record->Stage.Kind) : FText::FromName(Record->Stage.Label);
	default: return FText::FromName(Record->Label);
	}
}

FLinearColor UNexusSpatialEdGraphNode::GetNodeTitleColor() const
{
	const UNexusSpatialEdGraph* Graph = NativeGraph(this);
	const FNexusSpatialGraphNode* Record = Graph ? Graph->FindRecord(NodeGuid) : nullptr;
	if (Record && Record->Kind == ENexusSpatialGraphNodeKind::Stage)
	{
		switch (PhaseOf(Record->Stage.Kind))
		{
		case EProgramPhase::Generate: return GraphColor(27, 54, 57);
		case EProgramPhase::Transform: return GraphColor(34, 47, 65);
		case EProgramPhase::Measure: return GraphColor(48, 39, 64);
		case EProgramPhase::Filter: return GraphColor(61, 46, 31);
		case EProgramPhase::Score: return GraphColor(29, 55, 45);
		}
	}
	return GraphColor(45, 37, 61);
}

FText UNexusSpatialEdGraphNode::GetTooltipText() const
{
	return GetNodeTitle(ENodeTitleType::FullTitle);
}

bool UNexusSpatialEdGraphNode::CanUserDeleteNode() const
{
	const UNexusSpatialEdGraph* Graph = NativeGraph(this);
	const FNexusSpatialGraphNode* Record = Graph ? Graph->FindRecord(NodeGuid) : nullptr;
	return Record && Record->Kind != ENexusSpatialGraphNodeKind::Root;
}

bool UNexusSpatialEdGraphNode::CanDuplicateNode() const
{
	return CanUserDeleteNode();
}

TSharedPtr<SGraphNode> UNexusSpatialEdGraphNode::CreateVisualWidget()
{
	return SNew(SSpatialGraphNode, this);
}

bool UNexusSpatialEdGraphNode::Modify(bool bAlwaysMarkDirty)
{
	if (UNexusSpatialEdGraph* Graph = NativeGraph(this); bAlwaysMarkDirty && Graph && !Graph->bRebuildingProjection)
	{
		if (UNexusSpatialQueryProgram* Program = Graph->Asset.Get())
		{
			Program->Modify();
		}
	}
	return Super::Modify(bAlwaysMarkDirty);
}

TSharedPtr<SGraphNode> UNexusSpatialEdGraphComment::CreateVisualWidget()
{
	return SNew(SSpatialGraphComment, this);
}

bool UNexusSpatialEdGraphComment::Modify(bool bAlwaysMarkDirty)
{
	if (UNexusSpatialEdGraph* Graph = NativeGraph(this); bAlwaysMarkDirty && Graph && !Graph->bRebuildingProjection)
	{
		if (UNexusSpatialQueryProgram* Program = Graph->Asset.Get())
		{
			Program->Modify();
		}
	}
	return Super::Modify(bAlwaysMarkDirty);
}

void UNexusSpatialEdGraphComment::OnRenameNode(const FString& NewName)
{
	Modify();
	Super::OnRenameNode(NewName.Left(NAME_SIZE - 1));
	if (UNexusSpatialEdGraph* Graph = NativeGraph(this))
	{
		Graph->SyncLayout();
	}
}

void UNexusSpatialEdGraphComment::ResizeNode(const FVector2f& NewSize)
{
	const bool bTransactional = GEditor && GEditor->IsTransactionActive();
	if (bTransactional)
	{
		Modify();
	}
	Super::ResizeNode(NewSize);
	if (UNexusSpatialEdGraph* Graph = NativeGraph(this); bTransactional && Graph)
	{
		Graph->SyncLayout();
	}
}

const FPinConnectionResponse UNexusSpatialEdGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	FNexusSpatialGraphLink Link;
	const UNexusSpatialEdGraph* Graph = A ? NativeGraph(A->GetOwningNode()) : nullptr;
	const UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program || !B || NativeGraph(B->GetOwningNode()) != Graph || !MakeLink(A, B, Link))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("InvalidPins", "Choose compatible input and output pins."));
	}
	AssignLinkOrder(Program->AuthoringGraph, Link);
	FText Reason;
	const bool bAllowed = CanConnectSpatialGraphPins(*Program, Link, Reason);
	return FPinConnectionResponse(bAllowed ? CONNECT_RESPONSE_MAKE : CONNECT_RESPONSE_DISALLOW, Reason);
}

bool UNexusSpatialEdGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	if (CanCreateConnection(A, B).Response != CONNECT_RESPONSE_MAKE)
	{
		return false;
	}
	UNexusSpatialEdGraph* Graph = NativeGraph(A->GetOwningNode());
	UNexusSpatialQueryProgram* Program = Graph->Asset.Get();
	FNexusSpatialGraphLink Link;
	MakeLink(A, B, Link);
	AssignLinkOrder(Program->AuthoringGraph, Link);
	const FScopedTransaction Transaction(LOCTEXT("LinkPins", "Connect spatial graph pins"));
	Program->Modify();
	Program->AuthoringGraph.Links.Add(Link);
	A->MakeLinkTo(B);
	Graph->Changed();
	return true;
}

void UNexusSpatialEdGraphSchema::BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotification) const
{
	UNexusSpatialEdGraph* Graph = NativeGraph(TargetPin.GetOwningNode());
	UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program || TargetPin.LinkedTo.IsEmpty())
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("BreakPinLinks", "Disconnect spatial graph pin"));
	Program->Modify();
	const TArray<UEdGraphPin*> LinkedPins = TargetPin.LinkedTo;
	for (UEdGraphPin* Other : LinkedPins)
	{
		FNexusSpatialGraphLink Link;
		if (MakeLink(&TargetPin, Other, Link))
		{
			Program->AuthoringGraph.Links.RemoveAll([&Link](const FNexusSpatialGraphLink& Existing) { return SameLink(Existing, Link); });
		}
	}
	TargetPin.BreakAllPinLinks(false);
	Graph->Changed();
}

void UNexusSpatialEdGraphSchema::BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const
{
	FNexusSpatialGraphLink Link;
	UNexusSpatialEdGraph* Graph = SourcePin ? NativeGraph(SourcePin->GetOwningNode()) : nullptr;
	UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program || !MakeLink(SourcePin, TargetPin, Link) || !SourcePin->LinkedTo.Contains(TargetPin))
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("BreakLink", "Disconnect spatial graph pins"));
	Program->Modify();
	Program->AuthoringGraph.Links.RemoveAll([&Link](const FNexusSpatialGraphLink& Existing) { return SameLink(Existing, Link); });
	SourcePin->BreakLinkTo(TargetPin);
	Graph->Changed();
}

void UNexusSpatialEdGraphSchema::BreakNodeLinks(UEdGraphNode& TargetNode) const
{
	UNexusSpatialEdGraph* Graph = NativeGraph(&TargetNode);
	UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program)
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("BreakNodeLinks", "Disconnect spatial graph node"));
	Program->Modify();
	Program->AuthoringGraph.Links.RemoveAll([&TargetNode](const FNexusSpatialGraphLink& Link)
	{
		return IsConnectedTo(Link, TargetNode.NodeGuid);
	});
	for (UEdGraphPin* Pin : TargetNode.Pins)
	{
		Pin->BreakAllPinLinks(false);
	}
	Graph->Changed();
}

bool UNexusSpatialEdGraphSchema::ShouldAlwaysPurgeOnModification() const
{
	return bReplacingProjection;
}

FConnectionDrawingPolicy* UNexusSpatialEdGraphSchema::CreateConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer, float ZoomFactor,
	const FSlateRect& ClippingRect, FSlateWindowElementList& DrawElements, UEdGraph* Graph) const
{
	const UNexusSpatialEdGraph* SpatialGraph = Cast<UNexusSpatialEdGraph>(Graph);
	return new FSpatialConnectionDrawingPolicy(BackLayer, FrontLayer, ZoomFactor, ClippingRect, DrawElements,
		SpatialGraph && SpatialGraph->bShowAllReferenceWires);
}

void UNexusSpatialEdGraphSchema::SetNodePosition(UEdGraphNode* Node, const FVector2f& Position) const
{
	if (Node)
	{
		Node->Modify();
		Super::SetNodePosition(Node, Position);
		if (UNexusSpatialEdGraph* Graph = NativeGraph(Node))
		{
			Graph->SyncLayout();
		}
	}
}

FLinearColor UNexusSpatialEdGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	const FName Category = PinType.PinCategory;
	if (Category == PinCategory(ESpatialGraphPinType::Fallback))
	{
		return GraphAccentColor;
	}
	if (Category == PinCategory(ESpatialGraphPinType::Candidates))
	{
		return GraphColor(227, 230, 238);
	}
	if (Category == PinCategory(ESpatialGraphPinType::Point))
	{
		return GraphColor(104, 206, 214);
	}
	if (Category == PinCategory(ESpatialGraphPinType::PointSet))
	{
		return GraphColor(125, 168, 240);
	}
	if (Category == PinCategory(ESpatialGraphPinType::Scalar))
	{
		return GraphColor(236, 190, 120);
	}
	if (Category == PinCategory(ESpatialGraphPinType::Metric))
	{
		return GraphColor(203, 155, 241);
	}
	if (Category == PinCategory(ESpatialGraphPinType::Predicate))
	{
		return GraphColor(132, 220, 170);
	}
	return GraphColor(113, 195, 230);
}

void UNexusSpatialEdGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	const UNexusSpatialEdGraph* Graph = Cast<UNexusSpatialEdGraph>(ContextMenuBuilder.CurrentGraph);
	const UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program)
	{
		return;
	}
	auto AddAction = [&ContextMenuBuilder, Program](FText Category, FText Label, FText Tooltip, FNexusSpatialGraphNode Definition)
	{
		if (const UEdGraphPin* From = ContextMenuBuilder.FromPin)
		{
			const TArray<FSpatialGraphPinDefinition> Pins = GetSpatialGraphPins(*Program, Definition);
			const bool bHasCompatiblePin = Pins.ContainsByPredicate([From](const FSpatialGraphPinDefinition& Pin)
			{
				if (Pin.bOutput == (From->Direction == EGPD_Output))
				{
					return false;
				}
				const FName Output = Pin.bOutput ? PinCategory(Pin.Type) : From->PinType.PinCategory;
				const FName Input = Pin.bOutput ? From->PinType.PinCategory : PinCategory(Pin.Type);
				return Output == Input || (Input == PinCategory(ESpatialGraphPinType::PointOrSet)
					&& (Output == PinCategory(ESpatialGraphPinType::Point) || Output == PinCategory(ESpatialGraphPinType::PointSet)));
			});
			if (!bHasCompatiblePin)
			{
				return;
			}
		}
		ContextMenuBuilder.AddAction(MakeShared<FCreateNodeAction>(Category, Label, Tooltip, MoveTemp(Definition)));
	};
	for (int32 Value = 0; Value <= static_cast<int32>(ENexusSpatialProgramStageKind::Score); ++Value)
	{
		const auto Kind = static_cast<ENexusSpatialProgramStageKind>(Value);
		if (Kind != ENexusSpatialProgramStageKind::EndGroup)
		{
			FNexusSpatialGraphNode Definition;
			Definition.Stage.Kind = Kind;
			AddAction(PhaseName(PhaseOf(Kind)), StageName(Kind), StageName(Kind), Definition);
		}
	}
	for (const FSpatialGraphNodeDescriptor& Descriptor : FSpatialGraphNodeRegistry::GetRegistered())
	{
		FNexusSpatialGraphNode Definition;
		Definition.Stage = Descriptor.Defaults;
		AddAction(Descriptor.Category, Descriptor.Label, Descriptor.ToolTip, Definition);
	}
	for (const FNexusSpatialProgramInput& Input : Program->Inputs)
	{
		FNexusSpatialGraphNode Definition;
		Definition.Kind = ENexusSpatialGraphNodeKind::Context;
		Definition.InputId = Input.Id;
		AddAction(LOCTEXT("ContextsMenu", "Context"), Input.Label.IsNone() ? InputKindName(Input.Kind) : FText::FromName(Input.Label),
			InputKindName(Input.Kind), Definition);
	}
	FNexusSpatialGraphNode Definition;
	Definition.Kind = ENexusSpatialGraphNodeKind::Branch;
	AddAction(LOCTEXT("FlowMenu", "Flow"), LOCTEXT("AddBranch", "Add branch"), LOCTEXT("BranchTip", "Start a candidate branch."), Definition);
	Definition.Kind = ENexusSpatialGraphNodeKind::Result;
	AddAction(LOCTEXT("FlowMenu", "Flow"), LOCTEXT("AddResult", "Return candidates"), LOCTEXT("ResultTip", "End a candidate branch."), Definition);
	Definition.Kind = ENexusSpatialGraphNodeKind::Comment;
	Definition.Label = TEXT("Comment");
	Definition.Size = FIntPoint(340, 220);
	AddAction(LOCTEXT("CommentsMenu", "Annotation"), LOCTEXT("AddComment", "Add comment"), LOCTEXT("CommentTip", "Label an area of the graph."), Definition);
}

#undef LOCTEXT_NAMESPACE
