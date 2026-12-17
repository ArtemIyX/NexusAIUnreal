#include "SSpatialProgramEditor.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SSplitter.h"

namespace Nexus::Spatial::Editor
{
namespace
{
constexpr float CanvasWidth = 870;
constexpr float NodeWidth = 150;
constexpr float ColumnGap = 24;
constexpr float NodeGap = 14;
constexpr float Margin = 12;
constexpr float HeaderHeight = 28;
constexpr float NodeHeight = 86;
constexpr float RuleHeight = 58;
constexpr float AddHeight = 28;
constexpr float ColumnTop = 34;

const EProgramPhase Phases[] = {
	EProgramPhase::Generate, EProgramPhase::Transform, EProgramPhase::Measure, EProgramPhase::Filter, EProgramPhase::Score
};
const TCHAR* Names[] = {TEXT("GENERATE"), TEXT("TRANSFORM"), TEXT("MEASURE"), TEXT("FILTER"), TEXT("SCORE")};
const TCHAR* AddNames[] = {TEXT("+ Add generator"), TEXT("+ Add transform"), TEXT("+ Add measurement"), TEXT("+ Add filter"), TEXT("+ Add score")};
const FColor PhaseColors[] = {FColor(121,205,229), FColor(145,178,218), FColor(185,166,255), FColor(246,197,128), FColor(156,228,186)};
const FColor PhaseFills[] = {FColor(39,70,81), FColor(48,63,89), FColor(66,54,92), FColor(81,66,53), FColor(47,74,64)};

FLinearColor PhaseColor(EProgramPhase Phase)
{
	return FLinearColor::FromSRGBColor(PhaseColors[static_cast<int32>(Phase)]);
}

FLinearColor PhaseFill(EProgramPhase Phase)
{
	return FLinearColor::FromSRGBColor(PhaseFills[static_cast<int32>(Phase)]);
}

const FSlateBrush* White()
{
	return FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
}

struct FLink
{
	FVector2D Start;
	FVector2D End;
	bool bVertical = false;
};

class SProgramGraphSurface final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SProgramGraphSurface) {}
		SLATE_ARGUMENT(FVector2D, Size)
		SLATE_ARGUMENT(TArray<FLink>, Links)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments)
	{
		Size = Arguments._Size;
		Links = Arguments._Links;
		SetVisibility(EVisibility::HitTestInvisible);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return Size; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const FPaintGeometry Paint = Geometry.ToPaintGeometry();
		const FVector2D VisibleMin = Geometry.AbsoluteToLocal(FVector2D(CullingRect.Left, CullingRect.Top));
		const FVector2D VisibleMax = Geometry.AbsoluteToLocal(FVector2D(CullingRect.Right, CullingRect.Bottom));
		const int32 FirstX = FMath::Max(0, FMath::FloorToInt(VisibleMin.X / 16) * 16);
		const int32 FirstY = FMath::Max(0, FMath::FloorToInt(VisibleMin.Y / 16) * 16);
		for (int32 X = FirstX; X <= FMath::Min(Size.X, VisibleMax.X + 16); X += 16)
		{
			const FLinearColor Color = FLinearColor::FromSRGBColor(X % 96 == 0 ? FColor(42,45,55) : FColor(32,35,45));
			FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{{float(X), 0}, {float(X), float(Size.Y)}},
				ESlateDrawEffect::None, Color, false, 1);
		}
		for (int32 Y = FirstY; Y <= FMath::Min(Size.Y, VisibleMax.Y + 16); Y += 16)
		{
			const FLinearColor Color = FLinearColor::FromSRGBColor(Y % 96 == 0 ? FColor(42,45,55) : FColor(32,35,45));
			FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{{0, float(Y)}, {float(Size.X), float(Y)}},
				ESlateDrawEffect::None, Color, false, 1);
		}
		const FLinearColor Wire = FLinearColor::FromSRGBColor(FColor(146,149,168));
		for (const FLink& Link : Links)
		{
			const FVector2D Tangent = Link.bVertical ? FVector2D(0, 10) : FVector2D(FMath::Max(7.0, (Link.End.X - Link.Start.X) * 0.55), 0);
			FSlateDrawElement::MakeCubicBezierSpline(Elements, Layer + 1, Paint, Link.Start, Link.Start + Tangent, Link.End - Tangent, Link.End,
				1.8F, ESlateDrawEffect::None, Wire);
			for (const FVector2D Point : {Link.Start, Link.End})
			{
				TArray<FVector2f> Ring;
				for (int32 Index = 0; Index <= 12; ++Index)
				{
					const double Angle = (2 * UE_PI * Index) / 12;
					Ring.Add(FVector2f(Point + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 3.5));
				}
				FSlateDrawElement::MakeLines(Elements, Layer + 2, Paint, MoveTemp(Ring), ESlateDrawEffect::None, Wire, true, 1.5F);
			}
		}
		return Layer + 2;
	}

private:
	FVector2D Size;
	TArray<FLink> Links;
};

void Place(const TSharedRef<SConstraintCanvas>& Canvas, const TSharedRef<SWidget>& Widget, float X, float Y, float Width, float Height)
{
	Canvas->AddSlot().Anchors(FAnchors(0, 0)).Alignment(FVector2D::ZeroVector).Offset(FMargin(X, Y, Width, Height))[Widget];
}
}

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
				[
					SNew(STextBlock).Text_Lambda([this] { return Branch() ? FText::FromName(Branch()->Label) : Text(TEXT("No branch")); })
					.ColorAndOpacity(FStyle::Color(TEXT("Accent"))).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5, 0)
				[SNew(STextBlock).Text_Lambda([this] { return Text(FString::Printf(TEXT("%d stages"), Branch() ? Branch()->Stages.Num() : 0)); }).ColorAndOpacity(FStyle::Color(TEXT("Muted")))]
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("−")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ZoomGraph, -0.1F))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(7, 0)[SNew(STextBlock).Text(this, &SSpatialProgramEditor::ZoomText)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 5, 0)[Button(Text(TEXT("+")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::ZoomGraph, 0.1F))]
				+ SHorizontalBox::Slot().AutoWidth()[Button(Text(TEXT("Fit")), FOnClicked::CreateSP(this, &SSpatialProgramEditor::FitGraph))]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1)
		[
			SAssignNew(GraphViewport, SBox)
			[
				SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Canvas"))).Padding(0)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(12, 9)
					[
						SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(8)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[SNew(STextBlock).Text_Lambda([this]
							{
								return Branch() ? Text(FString::Printf(TEXT("%s · %s"), BranchIndex == 0 ? TEXT("Primary") : TEXT("Fallback"), *Branch()->Label.ToString())) : Text(TEXT("Create a branch to start"));
							}).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
							[SNew(STextBlock).Text_Lambda([this] { return Text(Asset.IsValid() && BranchIndex + 1 < Asset->Branches.Num()
								? TEXT("If no candidates pass, the next branch runs.") : TEXT("The last branch returns Empty when no candidates pass.")); }).ColorAndOpacity(FStyle::Color(TEXT("Muted")))]
						]
					]
					+ SVerticalBox::Slot().FillHeight(1)
					[
						SAssignNew(GraphHorizontal, SScrollBox).Orientation(Orient_Horizontal)
						+ SScrollBox::Slot()
						[
							SAssignNew(GraphVertical, SScrollBox).Orientation(Orient_Vertical)
							+ SScrollBox::Slot()
							[
								SNew(SBox)
								.WidthOverride_Lambda([this] { return FOptionalSize(CanvasWidth * Zoom); })
								.HeightOverride_Lambda([this] { return FOptionalSize(GraphHeight * Zoom); })
								[
									SNew(SScaleBox).Stretch(EStretch::UserSpecified).UserSpecifiedScale_Lambda([this] { return Zoom; })
									.HAlign(HAlign_Left).VAlign(VAlign_Top)
									[SAssignNew(GraphContent, SBox)]
								]
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBorder).BorderImage(FStyle::Brush(TEXT("CategoryHeader"))).Padding(FMargin(10, 7))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1)[Hint(Text(TEXT("Candidate flow · ordered stages")))]
							+ SHorizontalBox::Slot().AutoWidth()[Hint(Text(TEXT("First surviving branch wins")))]
						]
					]
				]
			]
		];
	return SNew(SSplitter).Orientation(Orient_Vertical).PhysicalSplitterHandleSize(4)
		+ SSplitter::Slot().Value(0.76F).MinSize(260)[GraphPanel]
		+ SSplitter::Slot().Value(0.24F).MinSize(125)[MakeTests()];
}

float SSpatialProgramEditor::StageHeight(int32 Index, int32 End) const
{
	const auto* Current = Branch();
	if (!Current || !Current->Stages.IsValidIndex(Index))
	{
		return NodeHeight;
	}
	if (!IsGroup(Current->Stages[Index].Kind))
	{
		return Index == End ? NodeHeight : RuleHeight;
	}
	float Height = HeaderHeight + AddHeight + 18;
	for (int32 Child = Index + 1; Child < End;)
	{
		const int32 ChildEnd = IsGroup(Current->Stages[Child].Kind) ? FindGroupEnd(Current->Stages, Child) : Child;
		const int32 SafeEnd = ChildEnd == INDEX_NONE ? Child : ChildEnd;
		Height += IsGroup(Current->Stages[Child].Kind) ? StageHeight(Child, SafeEnd) + 4 : RuleHeight + 4;
		Child = SafeEnd + 1;
	}
	return Height;
}

TSharedRef<SWidget> SSpatialProgramEditor::MakeStageCard(int32 Index, int32 End, float Width, bool bNested)
{
	const FNexusSpatialProgramStage Entry = Branch()->Stages[Index];
	const EProgramPhase Phase = PhaseOf(Entry.Kind);
	const int64 Id = Entry.Id;
	const bool bGroup = IsGroup(Entry.Kind);
	const TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
	const FText Caption = bGroup ? StageName(Entry.Kind) : (Entry.Label.IsNone() ? StageName(Entry.Kind) : FText::FromName(Entry.Label));
	Content->AddSlot().AutoHeight()
	[
		SNew(SBox).HeightOverride(bNested && !bGroup ? 21 : HeaderHeight)
		[
			SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Fill).ContentPadding(FMargin(6, 3))
			.ButtonColorAndOpacity(PhaseColor(Phase))
			.OnClicked_Lambda([this, Id] { Select(ESelection::Stage, Id); return FReply::Handled(); })
			.ToolTipText(StageName(Entry.Kind))
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(PhaseFill(Phase)).Padding(0)
				[
					SNew(STextBlock).Text(Caption).Font(FAppStyle::GetFontStyle(TEXT("SmallFont")))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(FStyle::Color(TEXT("Text")))
				]
			]
		]
	];
	if (bGroup)
	{
		for (int32 Child = Index + 1; Child < End;)
		{
			const int32 ChildEnd = IsGroup(Branch()->Stages[Child].Kind) ? FindGroupEnd(Branch()->Stages, Child) : Child;
			const int32 SafeEnd = ChildEnd == INDEX_NONE ? Child : ChildEnd;
			const float Height = IsGroup(Branch()->Stages[Child].Kind) ? StageHeight(Child, SafeEnd) : RuleHeight;
			Content->AddSlot().AutoHeight().Padding(3, 2)
			[
				SNew(SBox).HeightOverride(Height)[MakeStageCard(Child, SafeEnd, Width - 8, true)]
			];
			Child = SafeEnd + 1;
		}
		Content->AddSlot().AutoHeight().Padding(3, 4)
		[SNew(SBox).HeightOverride(AddHeight)[MakeAddMenu(Text(TEXT("+ Add rule")), FOnGetContent::CreateSP(this, &SSpatialProgramEditor::MakeStageMenu, EProgramPhase::Filter, Id))]];
	}
	else
	{
		Content->AddSlot().FillHeight(1)
		[
			SNew(SButton).ButtonStyle(FStyle::Button()).HAlign(HAlign_Left).VAlign(VAlign_Top).ContentPadding(FMargin(6, 5))
			.OnClicked_Lambda([this, Id] { Select(ESelection::Stage, Id); return FReply::Handled(); })
			[
				SNew(STextBlock).Text(StageDescription(Entry)).ColorAndOpacity(FStyle::Color(TEXT("Muted")))
				.Font(FAppStyle::GetFontStyle(TEXT("SmallFont"))).AutoWrapText(true)
			]
		];
	}
	const TSharedRef<SWidget> Card = SNew(SBorder).BorderImage(White()).BorderBackgroundColor_Lambda([this, Id] { return StageOutline(Id); }).Padding(2)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Panel"))).Padding(1)[Content]
		];
	GraphNodes.Add(Id, Card);
	return Card;
}

void SSpatialProgramEditor::RebuildGraph()
{
	GraphNodes.Reset();
	const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas);
	TArray<FLink> Links;
	const auto* Current = Branch();
	float MaximumY = 360;
	TOptional<FVector2D> Previous;
	for (int32 Column = 0; Column < UE_ARRAY_COUNT(Phases); ++Column)
	{
		const EProgramPhase Phase = Phases[Column];
		const float X = Margin + Column * (NodeWidth + ColumnGap);
		Place(Canvas, SNew(STextBlock).Text(Text(Names[Column])).ColorAndOpacity(PhaseColor(Phase)).Font(FAppStyle::GetFontStyle(TEXT("SmallFont"))),
			X, 10, NodeWidth, 20);
		float Y = ColumnTop;
		bool bHasNode = false;
		TOptional<FVector2D> LastBottom;
		if (Current)
		{
			for (int32 Index = 0; Index < Current->Stages.Num();)
			{
				const auto& Entry = Current->Stages[Index];
				if (PhaseOf(Entry.Kind) != Phase)
				{
					++Index;
					continue;
				}
				const int32 GroupEnd = IsGroup(Entry.Kind) ? FindGroupEnd(Current->Stages, Index) : Index;
				const int32 End = GroupEnd == INDEX_NONE ? Index : GroupEnd;
				const float Height = StageHeight(Index, End);
				Place(Canvas, MakeStageCard(Index, End, NodeWidth, false), X, Y, NodeWidth, Height);
				if (!bHasNode && Previous)
				{
					Links.Add({*Previous, FVector2D(X - 4, Y + HeaderHeight + 12), false});
				}
				if (LastBottom)
				{
					Links.Add({*LastBottom, FVector2D(X + NodeWidth * 0.5F, Y - 3), true});
				}
				Previous = FVector2D(X + NodeWidth + 4, Y + HeaderHeight + 12);
				LastBottom = FVector2D(X + NodeWidth * 0.5F, Y + Height + 3);
				Y += Height + NodeGap;
				bHasNode = true;
				Index = End + 1;
			}
		}
		if (!bHasNode)
		{
			Place(Canvas, SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[Hint(Text(TEXT("No stages")))], X, Y, NodeWidth, 58);
			Y += 58 + NodeGap;
		}
		if (Current)
		{
			Place(Canvas, MakeAddMenu(Text(AddNames[Column]), FOnGetContent::CreateSP(this, &SSpatialProgramEditor::MakeStageMenu, Phase, int64(0))),
				X, Y, NodeWidth, AddHeight);
		}
		MaximumY = FMath::Max(MaximumY, Y + AddHeight + 15);
	}
	GraphHeight = MaximumY;
	GraphContent->SetContent(SNew(SBox).WidthOverride(CanvasWidth).HeightOverride(GraphHeight)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SProgramGraphSurface).Size(FVector2D(CanvasWidth, GraphHeight)).Links(MoveTemp(Links))]
			+ SOverlay::Slot()[Canvas]
		]);
}

FText SSpatialProgramEditor::StageDescription(const FNexusSpatialProgramStage& Entry) const
{
	switch (Entry.Kind)
	{
	case EKind::GeneratePoint: case EKind::GeneratePointSet:
		return InputLabel(Entry.InputId);
	case EKind::GenerateRing: case EKind::GenerateGrid:
		return Text(FString::Printf(TEXT("%s\n%d samples · %.2f m"), *InputLabel(Entry.InputId).ToString(), Entry.Samples, Entry.Distance));
	case EKind::Deduplicate: return Text(TEXT("Keep unique positions"));
	case EKind::Offset: return Text(FString::Printf(TEXT("Offset %.1f, %.1f, %.1f m"), Entry.Offset.X, Entry.Offset.Y, Entry.Offset.Z));
	case EKind::Project: return Text(FString::Printf(TEXT("Max %.2f m"), Entry.Distance));
	case EKind::MeasureCustom: return Text(FString::Printf(TEXT("Extension %lld v%d\nM%d"), Entry.ExtensionId, Entry.ExtensionVersion, Entry.MetricSlot));
	case EKind::MeasureDistance: case EKind::MeasureHeight: case EKind::MeasurePathDistance: case EKind::MeasureVisibility:
		return Text(FString::Printf(TEXT("%s\nM%d · %s"), *InputLabel(Entry.InputId).ToString(), Entry.MetricSlot, *StageName(Entry.Kind).ToString()));
	case EKind::FilterRange:
		return Text(FString::Printf(TEXT("M%d · %.2f–%.2f"), Entry.MetricSlot, Entry.Minimum, Entry.Maximum));
	case EKind::Score:
		return Text(FString::Printf(TEXT("%s\n%s · %.2f weight"), *MetricLabel(Entry.MetricSlot).ToString(), Entry.bPreferLowerValues ? TEXT("Lower") : TEXT("Higher"), Entry.Weight));
	case EKind::EndGroup: return Text(TEXT("Unmatched group boundary"));
	default: return StageName(Entry.Kind);
	}
}

FText SSpatialProgramEditor::InputLabel(int64 Id) const
{
	if (const auto* Entry = Input(Id))
	{
		return FText::FromName(Entry->Label);
	}
	return Id == 0 ? Text(TEXT("No input")) : Text(TEXT("Missing input"));
}

FText SSpatialProgramEditor::MetricLabel(int32 Slot) const
{
	if (const auto* Current = Branch())
	{
		if (const auto* Entry = Current->Stages.FindByPredicate([Slot](const auto& Value) { return PhaseOf(Value.Kind) == EProgramPhase::Measure && Value.MetricSlot == Slot; }))
		{
			return FText::FromName(Entry->Label);
		}
	}
	return Text(FString::Printf(TEXT("Missing metric M%d"), Slot));
}

bool SSpatialProgramEditor::IsStageSelected(int64 Id) const
{
	return Selection == ESelection::Stage && SelectedId == Id;
}

FSlateColor SSpatialProgramEditor::StageOutline(int64 Id) const
{
	if (Issues.ContainsByPredicate([this, Id](const FProgramIssue& Issue) { return Issue.Branch == BranchIndex && Issue.StageId == Id; }))
	{
		return FStyle::Color(TEXT("Error"));
	}
	return FStyle::Color(IsStageSelected(Id) ? TEXT("Accent") : TEXT("Outline"));
}

FReply SSpatialProgramEditor::FitGraph()
{
	if (GraphViewport)
	{
		const float Available = static_cast<float>(GraphViewport->GetCachedGeometry().GetLocalSize().X);
		Zoom = FMath::Clamp((Available - 15) / CanvasWidth, 0.5F, 1.0F);
	}
	return FReply::Handled();
}

FReply SSpatialProgramEditor::ZoomGraph(float Delta)
{
	Zoom = FMath::Clamp(Zoom + Delta, 0.5F, 1.35F);
	return FReply::Handled();
}

FText SSpatialProgramEditor::ZoomText() const
{
	return Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Zoom * 100)));
}
}
