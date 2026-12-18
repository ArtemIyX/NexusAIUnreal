#include "SSpatialProgramEditor.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/SInvalidationPanel.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SSplitter.h"

namespace Nexus::Spatial::Editor
{
namespace
{
constexpr float NodeWidth = 166;
constexpr float ColumnGap = 22;
constexpr float NodeGap = 14;
constexpr float Margin = 12;
constexpr float CanvasWidth = 5 * NodeWidth + 4 * ColumnGap + 2 * Margin;
constexpr float HeadingTopPadding = 10;
constexpr float HeadingMinimumHeight = 24;
constexpr float PinOffset = 38;
constexpr float NestedInset = 12;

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

const FButtonStyle& CardButtonStyle()
{
	static const FButtonStyle Style = []
	{
		FButtonStyle Result;
		Result.SetNormal(FSlateNoResource())
			.SetHovered(FSlateColorBrush(FLinearColor(1, 1, 1, 0.045F)))
			.SetPressed(FSlateColorBrush(FLinearColor(1, 1, 1, 0.09F)))
			.SetNormalPadding(FMargin(0))
			.SetPressedPadding(FMargin(0));
		return Result;
	}();
	return Style;
}

struct FGraphColumn
{
	TSharedPtr<SWidget> Heading;
	TArray<TSharedRef<SWidget>> Cards;
};

class SProgramGraphSurface final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProgramGraphSurface) {}
		SLATE_ARGUMENT(TArray<FGraphColumn>, Columns)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments)
	{
		Columns = Arguments._Columns;
		SetVisibility(EVisibility::SelfHitTestInvisible);
		ChildSlot[Arguments._Content.Widget];
	}


	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2D Size = Geometry.GetLocalSize();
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
		const auto PaintLink = [&](const FVector2D& Start, const FVector2D& End, bool bVertical)
		{
			if (FMath::Max(Start.X, End.X) + 10 < VisibleMin.X || FMath::Min(Start.X, End.X) - 10 > VisibleMax.X ||
				FMath::Max(Start.Y, End.Y) + 10 < VisibleMin.Y || FMath::Min(Start.Y, End.Y) - 10 > VisibleMax.Y)
			{
				return;
			}
			const FVector2D Tangent = bVertical ? FVector2D(0, 10) : FVector2D(FMath::Max(7.0, (End.X - Start.X) * 0.55), 0);
			FSlateDrawElement::MakeCubicBezierSpline(Elements, Layer + 1, Paint, Start, Start + Tangent, End - Tangent, End,
				1.8F, ESlateDrawEffect::None, Wire);
			for (const FVector2D Point : {Start, End})
			{
				TArray<FVector2f> Ring;
				Ring.Reserve(13);
				for (int32 Index = 0; Index <= 12; ++Index)
				{
					const double Angle = (2 * UE_PI * Index) / 12;
					Ring.Add(FVector2f(Point + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 3.5));
				}
				FSlateDrawElement::MakeLines(Elements, Layer + 2, Paint, MoveTemp(Ring), ESlateDrawEffect::None, Wire, true, 1.5F);
			}
		};

		// The phase columns use AutoHeight slots. Derive wire endpoints from the same
		// current prepass sizes, so font metrics and wrapping at a new DPI cannot desynchronize the graph.
		TOptional<FVector2D> Previous;
		for (int32 ColumnIndex = 0; ColumnIndex < Columns.Num(); ++ColumnIndex)
		{
			const FGraphColumn& Column = Columns[ColumnIndex];
			const double X = Margin + ColumnIndex * (NodeWidth + ColumnGap);
			double Y = HeadingTopPadding + Column.Heading->GetDesiredSize().Y;
			TOptional<FVector2D> LastBottom;
			for (const TSharedRef<SWidget>& Card : Column.Cards)
			{
				const double Height = Card->GetDesiredSize().Y;
				const double PinY = Y + FMath::Min(static_cast<double>(PinOffset), Height * 0.5);
				if (!LastBottom && Previous)
				{
					PaintLink(*Previous, FVector2D(X - 4, PinY), false);
				}
				if (LastBottom)
				{
					PaintLink(*LastBottom, FVector2D(X + NodeWidth * 0.5, Y - 3), true);
				}
				Previous = FVector2D(X + NodeWidth + 4, PinY);
				LastBottom = FVector2D(X + NodeWidth * 0.5, Y + Height + 3);
				Y += Height + NodeGap;
			}
		}
		return SCompoundWidget::OnPaint(Args, Geometry, CullingRect, Elements, Layer + 3, Style, bParentEnabled);
	}

private:
	TArray<FGraphColumn> Columns;
};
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
								SNew(SScaleBox).Stretch(EStretch::UserSpecified).UserSpecifiedScale_Lambda([this] { return Zoom; })
								.HAlign(HAlign_Left).VAlign(VAlign_Top)
								[SAssignNew(GraphContent, SBox)]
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

TSharedRef<SWidget> SSpatialProgramEditor::MakeStageCard(int32 Index, int32 End, float Width, bool bNested)
{
	const FNexusSpatialProgramStage Entry = Branch()->Stages[Index];
	const EProgramPhase Phase = PhaseOf(Entry.Kind);
	const int64 Id = Entry.Id;
	const bool bGroup = IsGroup(Entry.Kind);
	const TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
	const FText Caption = bGroup ? StageName(Entry.Kind) : (Entry.Label.IsNone() ? StageName(Entry.Kind) : FText::FromName(Entry.Label));
	const FText Description = StageDescription(Entry);
	// Reserve extra horizontal room for glyph rounding at fractional layout scales.
	const float TextWidth = FMath::Max(24.0F, Width - 28.0F);
	const TSharedRef<SWidget> Header = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(PhaseFill(Phase))
		.Padding(FMargin(8, 6)).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Caption).Font_Lambda([this] { return GraphFont(true); }).WrapTextAt(TextWidth).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
				.ColorAndOpacity(FStyle::Color(TEXT("Text")))
		];
	const auto SelectCard = [this, Id] { Select(ESelection::Stage, Id); return FReply::Handled(); };
	TSharedRef<SWidget> CardBody = SNullWidget::NullWidget;
	if (bGroup)
	{
		Content->AddSlot().AutoHeight()
		[
			SNew(SButton).ButtonStyle(&CardButtonStyle()).ContentPadding(0).HAlign(HAlign_Fill)
				.OnClicked_Lambda(SelectCard).ToolTipText(Caption)[Header]
		];
		for (int32 Child = Index + 1; Child < End;)
		{
			const int32 ChildEnd = IsGroup(Branch()->Stages[Child].Kind) ? FindGroupEnd(Branch()->Stages, Child) : Child;
			const int32 SafeEnd = ChildEnd == INDEX_NONE ? Child : ChildEnd;
			Content->AddSlot().AutoHeight().Padding(4, 3)
			[MakeStageCard(Child, SafeEnd, FMath::Max(54.0F, Width - NestedInset), true)];
			Child = SafeEnd + 1;
		}
		Content->AddSlot().AutoHeight().Padding(4, 4)
		[MakeAddMenu(Text(TEXT("+ Add rule")), FOnGetContent::CreateSP(this, &SSpatialProgramEditor::MakeStageMenu, EProgramPhase::Filter, Id), FMath::Max(24.0F, Width - 32.0F))];
		CardBody = Content;
	}
	else
	{
		Content->AddSlot().AutoHeight()[Header];
		Content->AddSlot().AutoHeight()
		[
			SNew(SBox).MinDesiredHeight(bNested ? 27.0F : 44.0F).VAlign(VAlign_Top).Padding(FMargin(8, 7))
			[
				SNew(STextBlock).Text(Description).Font_Lambda([this] { return GraphFont(false); }).WrapTextAt(TextWidth).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
					.ColorAndOpacity(FStyle::Color(TEXT("Muted")))
			]
		];
		CardBody = SNew(SButton).ButtonStyle(&CardButtonStyle()).ContentPadding(0)
			.HAlign(HAlign_Fill).VAlign(VAlign_Fill).OnClicked_Lambda(SelectCard)
			.ToolTipText(FText::Format(Text(TEXT("{0}\n{1}\n{2}")), Caption, StageName(Entry.Kind), Description))[Content];
	}
	const TSharedRef<SWidget> Card = SNew(SBox).WidthOverride(Width)
	[
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor_Lambda([this, Id] { return StageOutline(Id); }).Padding(2)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FStyle::Color(TEXT("Panel"))).Padding(0)[CardBody]
		]
	];
	GraphNodes.Add(Id, Card);
	return Card;
}

void SSpatialProgramEditor::RebuildGraph()
{
	GraphNodes.Reset();
	const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas);
	TArray<FGraphColumn> Columns;
	Columns.Reserve(UE_ARRAY_COUNT(Phases));
	const auto* Current = Branch();
	for (int32 ColumnIndex = 0; ColumnIndex < UE_ARRAY_COUNT(Phases); ++ColumnIndex)
	{
		const EProgramPhase Phase = Phases[ColumnIndex];
		const float X = Margin + ColumnIndex * (NodeWidth + ColumnGap);
		FGraphColumn& Column = Columns.AddDefaulted_GetRef();
		const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
		const TSharedRef<SWidget> Heading = SNew(SBox).MinDesiredHeight(HeadingMinimumHeight).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Text(Names[ColumnIndex])).ColorAndOpacity(PhaseColor(Phase))
			.Font_Lambda([this] { return GraphFont(true); }).WrapTextAt(NodeWidth - 8).WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
		];
		Column.Heading = Heading;
		Stack->AddSlot().AutoHeight().Padding(0, HeadingTopPadding, 0, 0)[Heading];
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
				const TSharedRef<SWidget> Card = MakeStageCard(Index, End, NodeWidth, false);
				Column.Cards.Add(Card);
				Stack->AddSlot().AutoHeight().Padding(0, 0, 0, NodeGap)[Card];
				Index = End + 1;
			}
		}
		if (Column.Cards.IsEmpty())
		{
			// Leave candidate flow visible through a phase without stages.
			Stack->AddSlot().AutoHeight().Padding(0, 56, 0, NodeGap)
			[
				SNew(SBox).MinDesiredHeight(35)
				[
					SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[SNew(STextBlock).Text(Text(TEXT("No stages"))).Font_Lambda([this] { return GraphFont(false); })
						.ColorAndOpacity(FStyle::Color(TEXT("Muted"))).WrapTextAt(NodeWidth - 12)]
				]
			];
		}
		if (Current)
		{
			Stack->AddSlot().AutoHeight().Padding(0, 0, 0, 15)
			[MakeAddMenu(Text(AddNames[ColumnIndex]), FOnGetContent::CreateSP(this, &SSpatialProgramEditor::MakeStageMenu, Phase, int64(0)), NodeWidth - 22)];
		}
		Canvas->AddSlot().Anchors(FAnchors(0, 0)).Alignment(FVector2D::ZeroVector).Offset(FMargin(X, 0, 0, 0)).AutoSize(true)
		[SNew(SBox).WidthOverride(NodeWidth)[Stack]];
	}
	GraphContent->SetContent(SNew(SBox).WidthOverride(CanvasWidth).MinDesiredHeight(360)
		[
			SNew(SInvalidationPanel)
			[
				SNew(SProgramGraphSurface).Columns(MoveTemp(Columns))[Canvas]
			]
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
	if (const TSet<int64>* Invalid = InvalidStagesByBranch.Find(BranchIndex); Invalid && Invalid->Contains(Id))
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
		SetGraphZoom(FMath::Clamp((Available - 15) / CanvasWidth, 0.5F, 1.0F));
	}
	return FReply::Handled();
}

FReply SSpatialProgramEditor::ZoomGraph(float Delta)
{
	SetGraphZoom(Zoom + Delta);
	return FReply::Handled();
}

void SSpatialProgramEditor::SetGraphZoom(float NewZoom)
{
	NewZoom = FMath::Clamp(NewZoom, 0.5F, 1.35F);
	if (FMath::IsNearlyEqual(Zoom, NewZoom))
	{
		return;
	}
	Zoom = NewZoom;
	if (GraphContent)
	{
		GraphContent->Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Prepass);
	}
	Invalidate(EInvalidateWidgetReason::Layout);
}

FSlateFontInfo SSpatialProgramEditor::GraphFont(bool bBold) const
{
	// Keep captions readable when the graph is zoomed out. Auto-height columns accommodate the extra lines.
	static const FSlateFontInfo Regular = FAppStyle::GetFontStyle(TEXT("NormalFont"));
	static const FSlateFontInfo Bold = FAppStyle::GetFontStyle(TEXT("NormalFontBold"));
	FSlateFontInfo Font = bBold ? Bold : Regular;
	Font.Size = FMath::Max(11, FMath::CeilToInt(10.0F / FMath::Max(Zoom, 0.5F)));
	return Font;
}

FText SSpatialProgramEditor::ZoomText() const
{
	return Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Zoom * 100)));
}
}
