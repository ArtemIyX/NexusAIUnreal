#include "Spatial/NexusSpatialEdGraph.h"

#include "ConnectionDrawingPolicy.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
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
#include "Spatial/SpatialEditorWidgets.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Notifications/SNotificationList.h"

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

bool IsStructuralPin(ENexusSpatialGraphPin Pin)
{
	return Pin == ENexusSpatialGraphPin::FlowIn || Pin == ENexusSpatialGraphPin::FlowOut
		|| Pin == ENexusSpatialGraphPin::FallbackIn || Pin == ENexusSpatialGraphPin::FallbackOut
		|| Pin == ENexusSpatialGraphPin::PredicateIn || Pin == ENexusSpatialGraphPin::PredicateOut;
}

class FSpatialConnectionDrawingPolicy final : public FConnectionDrawingPolicy
{
public:
	FSpatialConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer, float Zoom, const FSlateRect& ClippingRect,
		FSlateWindowElementList& DrawElements)
		: FConnectionDrawingPolicy(BackLayer, FrontLayer, Zoom, ClippingRect, DrawElements)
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
		const UEdGraphSchema* Schema = OutputPin->GetSchema();
		Params.WireColor = Schema ? Schema->GetPinTypeColor(OutputPin->PinType) : FLinearColor::White;
		Params.WireThickness = 2.25f;
		if (!HoveredPins.IsEmpty() && InputPin)
		{
			ApplyHoverDeemphasis(OutputPin, InputPin, Params.WireThickness, Params.WireColor);
		}
	}

	virtual void DrawSplineWithArrow(const FGeometry& StartGeometry, const FGeometry& EndGeometry, const FConnectionParams& Params) override
	{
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
	void DrawDirectionalConnection(const FVector2f& Start, const FVector2f& End, const FVector2f& StartDirection,
		const FVector2f& EndDirection, const FConnectionParams& Params)
	{
		FConnectionParams Directional = Params;
		const float Length = FMath::Clamp(FVector2f::Distance(Start, End) * 0.65f, 20.0f, 180.0f);
		Directional.StartTangent = StartDirection * Length;
		Directional.EndTangent = EndDirection * Length;
		DrawConnection(WireLayerID, Start, End, Directional);
	}

};

const FNexusSpatialProgramInput* FindNamedInput(const UNexusSpatialQueryProgram& Program, int64 InputId)
{
	return Program.Inputs.FindByPredicate([InputId](const FNexusSpatialProgramInput& Input)
	{
		return Input.Id == InputId;
	});
}

FText InputCaption(const FNexusSpatialProgramInput& Input)
{
	return Input.Label.IsNone()
		? FText::Format(LOCTEXT("UnnamedInput", "{0} #{1}"), InputKindName(Input.Kind), FText::AsNumber(Input.Id))
		: FText::FromName(Input.Label);
}

FText OutputCaption(const FNexusSpatialGraphNode& Record)
{
	return Record.OutputName.IsNone() ? LOCTEXT("UnnamedOutput", "Name output") : FText::FromName(Record.OutputName);
}

FText InputBindingCaption(const UNexusSpatialQueryProgram& Program, FGuid NodeId, ENexusSpatialGraphPin Pin)
{
	if (const FNexusSpatialProgramInput* Input = FindNamedInput(Program, GetInputBinding(Program, NodeId, Pin)))
	{
		return InputCaption(*Input);
	}
	return LOCTEXT("MissingInput", "Choose input");
}

FText MeasurementBindingCaption(const UNexusSpatialQueryProgram& Program, FGuid NodeId)
{
	const FGuid ProducerId = GetMeasurementBinding(Program, NodeId);
	if (const FNexusSpatialGraphNode* Producer = Program.AuthoringGraph.Nodes.FindByPredicate([ProducerId](const FNexusSpatialGraphNode& Record)
	{
		return Record.Id == ProducerId;
	}))
	{
		return OutputCaption(*Producer);
	}
	return LOCTEXT("MissingMeasurement", "Choose variable");
}

FText ScalarExpression(const UNexusSpatialQueryProgram& Program, const FNexusSpatialGraphNode& Record)
{
	const double Constant = Record.Stage.Kind == ENexusSpatialProgramStageKind::MeasureCustom
		? Record.Stage.ExtensionArgument : Record.Stage.Minimum;
	const ENexusSpatialScalarBindingMode Mode = GetScalarBindingMode(Program, Record.Id);
	const FText ConstantText = FText::AsNumber(Constant);
	if (Mode == ENexusSpatialScalarBindingMode::Constant)
	{
		return ConstantText;
	}
	const FText InputText = InputBindingCaption(Program, Record.Id, ENexusSpatialGraphPin::ScalarIn);
	if (Mode == ENexusSpatialScalarBindingMode::Input)
	{
		return InputText;
	}
	return FText::Format(LOCTEXT("SumExpression", "{0} + {1}"), ConstantText, InputText);
}

void NotifyEditFailure(const FText& Reason)
{
	if (!Reason.IsEmpty())
	{
		FNotificationInfo Info(Reason);
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		if (const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Notification->SetCompletionState(SNotificationItem::CS_Fail);
		}
	}
}

// Authoring edits can refresh the graph while a popup is closing. Hold a weak graph reference
// and capture stable IDs so no popup or text callback depends on a stale node or record.
using FInlineEdit = TFunctionRef<bool(UNexusSpatialQueryProgram&, FText&)>;
void ApplyInlineEdit(TWeakObjectPtr<UNexusSpatialEdGraph> WeakGraph, FText TransactionText, FInlineEdit Edit)
{
	UNexusSpatialEdGraph* Graph = WeakGraph.Get();
	UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	if (!Program)
	{
		return;
	}
	FScopedTransaction Transaction(TransactionText);
	Program->Modify();
	FText Reason;
	if (!Edit(*Program, Reason))
	{
		Transaction.Cancel();
		NotifyEditFailure(Reason);
		return;
	}
	Graph->Changed();
}

struct FInlineTextCache
{
	TWeakObjectPtr<UNexusSpatialEdGraph> Graph;
	FGuid NodeId;
	TFunction<FText(const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode&)> Format;
	uint64 Revision = MAX_uint64;
	FText Cached;

	FText Get()
	{
		const UNexusSpatialEdGraph* Native = Graph.Get();
		const UNexusSpatialQueryProgram* Program = Native ? Native->Asset.Get() : nullptr;
		if (!Program)
		{
			return FText::GetEmpty();
		}
		if (Revision != Native->CaptionRevision)
		{
			const FNexusSpatialGraphNode* Record = Native->FindRecord(NodeId);
			Cached = Record ? Format(*Program, *Record) : FText::GetEmpty();
			Revision = Native->CaptionRevision;
		}
		return Cached;
	}
};

TSharedRef<SWidget> MakeBindingMenu(TWeakObjectPtr<UNexusSpatialEdGraph> WeakGraph, FGuid NodeId, ENexusSpatialGraphPin Pin)
{
	const UNexusSpatialEdGraph* Graph = WeakGraph.Get();
	const UNexusSpatialQueryProgram* Program = Graph ? Graph->Asset.Get() : nullptr;
	FMenuBuilder Menu(true, nullptr);
	if (!Program)
	{
		return Menu.MakeWidget();
	}
	if (Pin == ENexusSpatialGraphPin::MetricIn)
	{
		Menu.BeginSection(NAME_None, LOCTEXT("EarlierVariables", "Earlier measurements in this branch"));
		const TArray<FGuid> Choices = GetCompatibleMeasurementIds(*Program, NodeId);
		if (Choices.IsEmpty())
		{
			Menu.AddWidget(SNew(STextBlock).Text(LOCTEXT("NoMeasurements", "Add or connect an earlier measurement first.")).AutoWrapText(true), FText::GetEmpty());
		}
		for (FGuid ProducerId : Choices)
		{
			if (const FNexusSpatialGraphNode* Producer = Graph->FindRecord(ProducerId))
			{
				Menu.AddMenuEntry(OutputCaption(*Producer), LOCTEXT("UseMeasurement", "Read this named measurement for each candidate."), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([WeakGraph, NodeId, ProducerId]
					{
						ApplyInlineEdit(WeakGraph, LOCTEXT("BindMeasurement", "Bind measurement variable"),
							[NodeId, ProducerId](UNexusSpatialQueryProgram& Asset, FText& Reason)
							{
								return TrySetMeasurementBinding(Asset, NodeId, ProducerId, Reason);
							});
					})));
			}
		}
		Menu.EndSection();
		Menu.AddMenuEntry(LOCTEXT("ClearMeasurement", "Clear binding"), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakGraph, NodeId]
			{
				ApplyInlineEdit(WeakGraph, LOCTEXT("UnbindMeasurement", "Clear measurement variable"),
					[NodeId](UNexusSpatialQueryProgram& Asset, FText& Reason)
					{
						return TrySetMeasurementBinding(Asset, NodeId, FGuid(), Reason);
					});
			})));
	}
	else
	{
		Menu.BeginSection(NAME_None, LOCTEXT("CompatibleInputs", "Compatible query inputs"));
		const TArray<int64> Choices = GetCompatibleInputIds(*Program, NodeId, Pin);
		if (Choices.IsEmpty())
		{
			Menu.AddWidget(SNew(STextBlock).Text(LOCTEXT("NoInputs", "Add a compatible input in Query Inputs first.")).AutoWrapText(true), FText::GetEmpty());
		}
		for (int64 InputId : Choices)
		{
			if (const FNexusSpatialProgramInput* Input = FindNamedInput(*Program, InputId))
			{
				Menu.AddMenuEntry(FText::Format(LOCTEXT("TypedInput", "{0}  ·  {1}"), InputCaption(*Input), InputKindName(Input->Kind)),
					LOCTEXT("UseInput", "Use this value supplied by the query caller."), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([WeakGraph, NodeId, Pin, InputId]
					{
						ApplyInlineEdit(WeakGraph, LOCTEXT("BindInput", "Bind query input"),
							[NodeId, Pin, InputId](UNexusSpatialQueryProgram& Asset, FText& Reason)
							{
								return TrySetInputBinding(Asset, NodeId, Pin, InputId, Reason);
							});
					})));
			}
		}
		Menu.EndSection();
		Menu.AddMenuEntry(LOCTEXT("ClearInput", "Clear binding"), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakGraph, NodeId, Pin]
			{
				ApplyInlineEdit(WeakGraph, LOCTEXT("UnbindInput", "Clear query input"),
					[NodeId, Pin](UNexusSpatialQueryProgram& Asset, FText& Reason)
					{
						return TrySetInputBinding(Asset, NodeId, Pin, 0, Reason);
					});
			})));
	}
	return Menu.MakeWidget();
}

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
			.WidthOverride(330.0f)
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
						+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(9.0f, 4.0f))
						[
							BuildInlineRows()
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
	TAttribute<FText> InlineText(TFunction<FText(const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode&)> Format) const
	{
		auto Cache = MakeShared<FInlineTextCache>();
		Cache->Graph = NativeGraph(GraphNode);
		Cache->NodeId = GraphNode->NodeGuid;
		Cache->Format = MoveTemp(Format);
		return TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateLambda([Cache] { return Cache->Get(); }));
	}

	TSharedRef<SWidget> InlineRow(FText Label, const TSharedRef<SWidget>& Value) const
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(SBox).WidthOverride(100.0f)
				[
					SNew(STextBlock).Text(MoveTemp(Label)).ColorAndOpacity(GraphSecondaryTextColor)
						.Font(FAppStyle::GetFontStyle("SmallFont")).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Value];
	}

	TSharedRef<SWidget> BindingPicker(const FSpatialGraphPinDefinition& Definition) const
	{
		const TWeakObjectPtr<UNexusSpatialEdGraph> WeakGraph = NativeGraph(GraphNode);
		const FGuid NodeId = GraphNode->NodeGuid;
		const ENexusSpatialGraphPin Pin = Definition.Pin;
		const bool bMetric = Pin == ENexusSpatialGraphPin::MetricIn;
		const TAttribute<FText> Caption = InlineText([Pin, bMetric](const UNexusSpatialQueryProgram& Program, const FNexusSpatialGraphNode& Record)
		{
			return bMetric ? MeasurementBindingCaption(Program, Record.Id) : InputBindingCaption(Program, Record.Id, Pin);
		});
		const FText MissingCaption = bMetric ? LOCTEXT("ChooseVariable", "Choose variable") : LOCTEXT("ChooseQueryInput", "Choose input");
		FEdGraphPinType PinType;
		PinType.PinCategory = PinCategory(Definition.Type);
		const FLinearColor TypeColor = GraphNode->GetSchema()->GetPinTypeColor(PinType);
		static const FButtonStyle CompactStyle = []
		{
			FButtonStyle Style = *FStyle::Button();
			Style.SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
			return Style;
		}();
		return SNew(SComboButton)
			.ButtonStyle(&CompactStyle)
			.ContentPadding(FMargin(5.0f, 2.0f))
			.HAlign(HAlign_Fill)
			.HasDownArrow(true)
			.OnGetMenuContent_Lambda([WeakGraph, NodeId, Pin] { return MakeBindingMenu(WeakGraph, NodeId, Pin); })
			.ButtonContent()
			[
				SNew(STextBlock)
					.Text(Caption)
					.ToolTipText(Caption)
					.ColorAndOpacity_Lambda([Caption, MissingCaption, TypeColor]
					{
						return FSlateColor(Caption.Get().EqualTo(MissingCaption) ? GraphErrorColor : TypeColor);
					})
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			];
	}

	TSharedRef<SWidget> OutputField() const
	{
		const TWeakObjectPtr<UNexusSpatialEdGraph> WeakGraph = NativeGraph(GraphNode);
		const FGuid NodeId = GraphNode->NodeGuid;
		return SNew(SEditableTextBox)
			.Style(FStyle::Field())
			.Font(FAppStyle::GetFontStyle("SmallFont"))
			.Text(InlineText([](const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode& Record)
			{
				return Record.OutputName.IsNone() ? FText::GetEmpty() : FText::FromName(Record.OutputName);
			}))
			.HintText(LOCTEXT("OutputNamePlaceholder", "Name output"))
			.ToolTipText(LOCTEXT("OutputNameTip", "Rename the variable without changing its stable identity."))
			.OnTextCommitted_Lambda([WeakGraph, NodeId](const FText& Value, ETextCommit::Type Commit)
			{
				if (Commit == ETextCommit::OnCleared)
				{
					return;
				}
				const FString Name = Value.ToString().TrimStartAndEnd();
				if (Name.Len() >= NAME_SIZE)
				{
					NotifyEditFailure(LOCTEXT("OutputNameTooLong", "The output name is too long."));
					return;
				}
				const FName OutputName(*Name);
				ApplyInlineEdit(WeakGraph, LOCTEXT("RenameVariable", "Rename measurement output"),
					[NodeId, OutputName](UNexusSpatialQueryProgram& Program, FText& Reason)
					{
						return TryRenameMeasurementOutput(Program, NodeId, OutputName, Reason);
					});
			});
	}

	TSharedRef<SWidget> SummaryValue(TFunction<FText(const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode&)> Format) const
	{
		const TAttribute<FText> Caption = InlineText(MoveTemp(Format));
		return SNew(STextBlock).Text(Caption).ToolTipText(Caption).ColorAndOpacity(GraphTextColor)
			.Font(FAppStyle::GetFontStyle("SmallFont")).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}

	TSharedRef<SWidget> BuildInlineRows() const
	{
		const UNexusSpatialEdGraph* Native = NativeGraph(GraphNode);
		const UNexusSpatialQueryProgram* Program = Native ? Native->Asset.Get() : nullptr;
		const FNexusSpatialGraphNode* Record = Native ? Native->FindRecord(GraphNode->NodeGuid) : nullptr;
		if (!Program || !Record || Record->Kind != ENexusSpatialGraphNodeKind::Stage)
		{
			return SNullWidget::NullWidget;
		}
		const TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
		const auto AddRow = [this, Rows](FText Label, const TSharedRef<SWidget>& Value)
		{
			Rows->AddSlot().AutoHeight().Padding(0.0f, 1.0f)[InlineRow(MoveTemp(Label), Value)];
		};
		using EPin = ENexusSpatialGraphPin;
		using EStage = ENexusSpatialProgramStageKind;
		const EStage Kind = Record->Stage.Kind;
		for (const FSpatialGraphPinDefinition& Definition : GetSpatialGraphPins(*Program, *Record))
		{
			switch (Definition.Pin)
			{
			case EPin::ContextIn:
				AddRow(PhaseOf(Kind) == EProgramPhase::Measure ? LOCTEXT("TargetInput", "Target input") : LOCTEXT("SourceInput", "Context input"),
					BindingPicker(Definition));
				break;
			case EPin::MetricIn:
				AddRow(LOCTEXT("MeasurementBinding", "Measurement"), BindingPicker(Definition));
				break;
			case EPin::MetricOut:
				AddRow(LOCTEXT("OutputVariable", "Output variable"), OutputField());
				break;
			case EPin::ScalarIn:
				AddRow(Kind == EStage::MeasureCustom ? LOCTEXT("Argument", "Argument") : LOCTEXT("Minimum", "Minimum"),
					SummaryValue(ScalarExpression));
				break;
			default:
				break;
			}
		}
		if (Kind == EStage::FilterRange || Kind == EStage::Score)
		{
			AddRow(LOCTEXT("Maximum", "Maximum"), SummaryValue([](const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode& Node)
			{
				return FText::AsNumber(Node.Stage.Maximum);
			}));
		}
		if (Kind == EStage::Score)
		{
			AddRow(LOCTEXT("Weight", "Weight"), SummaryValue([](const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode& Node)
			{
				return FText::Format(LOCTEXT("WeightDirection", "{0} · {1}"), FText::AsNumber(Node.Stage.Weight),
					Node.Stage.bPreferLowerValues ? LOCTEXT("PreferLower", "Prefer lower") : LOCTEXT("PreferHigher", "Prefer higher"));
			}));
		}
		if (Kind == EStage::GenerateRing || Kind == EStage::GenerateGrid)
		{
			AddRow(LOCTEXT("Samples", "Samples"), SummaryValue([](const UNexusSpatialQueryProgram&, const FNexusSpatialGraphNode& Node)
			{
				return FText::Format(LOCTEXT("SampleSummary", "{0} · {1} m"), FText::AsNumber(Node.Stage.Samples), FText::AsNumber(Node.Stage.Distance));
			}));
		}
		return Rows;
	}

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
		if (const UNexusSpatialEdGraph* Graph = NativeGraph(GraphNode); Graph && Graph->BindingHighlights.Contains(GraphNode->NodeGuid))
		{
			return GraphAccentColor;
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
			if (Record.Kind != ENexusSpatialGraphNodeKind::Context)
			{
				ProjectNode(*this, Record);
			}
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
		return nullptr;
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
	if (IsSpatialGraphMeasurement(NewRecord) && NewRecord.OutputName.IsNone())
	{
		const FName SuggestedName = NewRecord.Stage.Label.IsNone()
			? FName(*StaticEnum<ENexusSpatialProgramStageKind>()->GetNameStringByValue(static_cast<int64>(NewRecord.Stage.Kind)).RightChop(7))
			: NewRecord.Stage.Label;
		NewRecord.OutputName = MakeUniqueMeasurementOutputName(Program->AuthoringGraph, NewRecord.Id, SuggestedName);
	}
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
					if (IsStructuralPin(Pin.Pin))
					{
						UEdGraphPin* GraphPin = CreatePin(Pin.bOutput ? EGPD_Output : EGPD_Input, PinCategory(Pin.Type), PinName(Pin.Pin));
						GraphPin->PinFriendlyName = PinCaption(GraphPin->PinName);
					}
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
		return IsConnectedTo(Link, TargetNode.NodeGuid) && IsStructuralPin(Link.FromPin) && IsStructuralPin(Link.ToPin);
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
	return new FSpatialConnectionDrawingPolicy(BackLayer, FrontLayer, ZoomFactor, ClippingRect, DrawElements);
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
				if (!IsStructuralPin(Pin.Pin) || Pin.bOutput == (From->Direction == EGPD_Output))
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
