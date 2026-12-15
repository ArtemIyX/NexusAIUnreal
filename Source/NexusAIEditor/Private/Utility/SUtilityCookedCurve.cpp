#include "SUtilityCookedCurve.h"

#include "UtilityEditorStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/AppStyle.h"
#include "Utility/NexusUtilityDecisionFixture.h"
#include "Utility/UtilityDecisionCapture.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include <cmath>

#define LOCTEXT_NAMESPACE "NexusUtilityCurve"

namespace Nexus::Utility
{
namespace
{
constexpr int32 LastSample = static_cast<int32>(FUtilityProfileLimits::CurveSamples) - 1;

struct FCurveMarker
{
	float Position;
	float Score;
};

TOptional<FCurveMarker> MakeMarker(const FUtilityProfileConsideration& Consideration,
	const TOptional<double>& Value)
{
	if (!Value || !FMath::IsFinite(Value.GetValue()) || Consideration.Maximum <= Consideration.Minimum)
	{
		return {};
	}
	const double Input = static_cast<FUtilityValue>(Value.GetValue());
	const double Minimum = Consideration.Minimum;
	const double Maximum = Consideration.Maximum;
	const double Position = FMath::Clamp((Input - Minimum) / (Maximum - Minimum), 0.0, 1.0);
	const double Offset = Position * LastSample;
	const int32 Lower = static_cast<int32>(Offset);
	const double Score = Lower < LastSample
		? std::lerp(static_cast<double>(Consideration.Samples[Lower]),
			static_cast<double>(Consideration.Samples[Lower + 1]), Offset - Lower)
		: Consideration.Samples.back();
	return FCurveMarker{static_cast<float>(Position), static_cast<float>(Score)};
}

class SUtilityCurvePlot final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityCurvePlot) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FUtilityProfileConsideration& Consideration,
		const TOptional<FCurveMarker>& InMarker)
	{
		Samples = Consideration.Samples;
		Marker = InMarker;
	}

	FVector2D ComputeDesiredSize(float) const override
	{
		return {176.0, 132.0};
	}

	int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const FVector2f Size(Geometry.GetLocalSize());
		constexpr float Left = 25.0F;
		constexpr float Top = 9.0F;
		const float Right = Size.X - Top;
		const float Bottom = Size.Y - Top;
		if (Right <= Left || Bottom <= Top)
		{
			return Layer;
		}
		const FVector2f Extents(Right - Left, Bottom - Top);
		const FPaintGeometry Paint = Geometry.ToPaintGeometry();
		const FLinearColor& Grid = FUtilityEditorStyle::Color(TEXT("Grid"));
		const FLinearColor& Accent = FUtilityEditorStyle::Color(TEXT("Accent"));
		const FLinearColor& Muted = FUtilityEditorStyle::Color(TEXT("Muted"));
		const FSlateFontInfo& LabelFont = FAppStyle::GetFontStyle(TEXT("SmallFont"));
		constexpr int32 Divisions = 4;
		for (int32 Index = 0; Index <= Divisions; ++Index)
		{
			const float Fraction = static_cast<float>(Index) / Divisions;
			const float X = Left + Fraction * Extents.X;
			const float Y = Top + Fraction * Extents.Y;
			FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{{X, Top}, {X, Bottom}},
				ESlateDrawEffect::None, Grid);
			FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{{Left, Y}, {Right, Y}},
				ESlateDrawEffect::None, Grid);
			if (Index % 2 == 0)
			{
				const FString Label = FText::AsNumber(1.0F - Fraction).ToString();
				FSlateDrawElement::MakeText(Elements, Layer + 1,
					Geometry.ToPaintGeometry(FVector2f(Left, 12.0F), FSlateLayoutTransform(FVector2f(1.0F, Y - 6.0F))),
					Label, LabelFont, ESlateDrawEffect::None, Muted);
			}
		}

		TArray<FVector2f> Points;
		Points.Reserve(Samples.size());
		for (int32 Index = 0; Index <= LastSample; ++Index)
		{
			const float Fraction = static_cast<float>(Index) / LastSample;
			Points.Add({Left + Fraction * Extents.X, Bottom - Samples[Index] * Extents.Y});
		}
		DrawArea(Geometry, Elements, Layer + 1, Points, Bottom);
		FSlateDrawElement::MakeLines(Elements, Layer + 2, Paint, MoveTemp(Points), ESlateDrawEffect::None,
			Accent, true, 2.0F);

		if (Marker)
		{
			const FVector2f Point(Left + Marker->Position * Extents.X, Bottom - Marker->Score * Extents.Y);
			constexpr float MarkerRadius = 4.0F;
			if (Point.Y < Bottom)
			{
				FSlateDrawElement::MakeDashedLines(Elements, Layer + 2, Paint, {{Point.X, Bottom}, Point},
					ESlateDrawEffect::None, Accent, 1.0F, 4.0F);
			}
			FSlateDrawElement::MakeBox(Elements, Layer + 3,
				Geometry.ToPaintGeometry(FVector2f(MarkerRadius * 2.0F), FSlateLayoutTransform(
					Point - FVector2f(MarkerRadius))), FUtilityEditorStyle::Brush(TEXT("ChartMarker")));
		}
		return Layer + 3;
	}

private:
	static void DrawArea(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer,
		const TArray<FVector2f>& Points, float Bottom)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
		{
			return;
		}
		const FSlateResourceHandle Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
			*FAppStyle::GetBrush(TEXT("WhiteBrush")));
		constexpr float AreaOpacity = 0.62F;
		const FColor Color = FUtilityEditorStyle::Color(TEXT("Selection")).CopyWithNewOpacity(AreaOpacity).ToFColor(false);
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		Vertices.Reserve(Points.Num() * 2);
		Indices.Reserve((Points.Num() - 1) * 6);
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector2f Point = Points[Index];
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, FVector2f::ZeroVector, Color));
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, FVector2f(Point.X, Bottom),
				FVector2f::ZeroVector, Color));
			if (Index == 0)
			{
				continue;
			}
			const SlateIndex First = static_cast<SlateIndex>((Index - 1) * 2);
			Indices.Add(First);
			Indices.Add(First + 2);
			Indices.Add(First + 1);
			Indices.Add(First + 1);
			Indices.Add(First + 2);
			Indices.Add(First + 3);
		}
		FSlateDrawElement::MakeCustomVerts(Elements, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
	}

	std::array<FUtilityValue, FUtilityProfileLimits::CurveSamples> Samples{};
	TOptional<FCurveMarker> Marker;
};
}

TOptional<double> FUtilityCurvePreview::ReadSample(const FUtilityProfileFact& Fact,
	const FNexusUtilityDecisionFixture& Fixture, FUtilityTargetKey Target)
{
	TConstArrayView<FNexusUtilityFixtureFact> Facts = Fixture.Facts;
	if (Fact.Source == EUtilityFactSource::SanitizedTarget)
	{
		const FNexusUtilityFixtureTarget* TargetInput = Fixture.Targets.FindByPredicate([Target](const FNexusUtilityFixtureTarget& Candidate)
		{
			return Candidate.SubjectId > 0 && Candidate.Generation > 0
				&& static_cast<FUtilitySubjectId>(Candidate.SubjectId) == Target.Subject
				&& static_cast<std::uint32_t>(Candidate.Generation) == Target.Generation;
		});
		if (!Fixture.bHasTargetFrame || !TargetInput || Fixture.Tick < 0 || TargetInput->ValidThroughTick < Fixture.Tick)
		{
			return {};
		}
		Facts = TargetInput->Facts;
	}
	TOptional<double> Sample;
	for (const FNexusUtilityFixtureFact& Candidate : Facts)
	{
		if (Candidate.Id <= 0 || static_cast<std::uint32_t>(Candidate.Id) != Fact.Id)
		{
			continue;
		}
		if (Sample || static_cast<EUtilityFactSource>(Candidate.Source) != Fact.Source
			|| static_cast<EUtilityFactType>(Candidate.Type) != Fact.Type || !Fact.Accepts(Candidate.Value))
		{
			return {};
		}
		Sample = Candidate.Value;
	}
	if (!Sample && Fact.bHasDefault)
	{
		Sample = Fact.DefaultValue;
	}
	return Sample;
}

TOptional<double> FUtilityCurvePreview::ReadSample(const FUtilityProfileFact& Fact,
	const FUtilityDecisionCapture& Capture, FUtilityTargetKey Target)
{
	if (!Capture.Profile)
	{
		return {};
	}
	const FUtilityCookedProfile& Cooked = Capture.Profile->GetCooked();
	const FUtilityProfileFact* CapturedFact = Cooked.FindFact(Fact.Id);
	if (!CapturedFact || CapturedFact->Type != Fact.Type || CapturedFact->Source != Fact.Source)
	{
		return {};
	}
	const FUtilityIndex Index = static_cast<FUtilityIndex>(CapturedFact - Cooked.GetFacts().data());
	const FUtilityFactSnapshot* Snapshot = &Capture.Agent;
	if (Fact.Source == EUtilityFactSource::SanitizedTarget)
	{
		Snapshot = nullptr;
		for (const FUtilityRuntimeTarget& Candidate : Capture.MakeInput().Targets)
		{
			if (Candidate.Key == Target && Candidate.ValidThrough >= Capture.Tick && Candidate.bHasValidFacts)
			{
				Snapshot = &Candidate.Facts;
				break;
			}
		}
	}
	const std::optional<double> Value = Snapshot ? Snapshot->Read(Index) : std::nullopt;
	return Value ? TOptional<double>(*Value) : TOptional<double>();
}

void SUtilityCookedCurve::Construct(const FArguments& Args, const FUtilityProfileConsideration& Consideration)
{
	const FText FactName = Args._FactName.IsEmpty()
		? FText::Format(LOCTEXT("UnnamedFact", "Fact {0}"), FText::AsNumber(Consideration.FactId)) : Args._FactName;
	const TOptional<FCurveMarker> Marker = MakeMarker(Consideration, Args._SampleValue);
	const FText Summary = Marker
		? FText::Format(LOCTEXT("PreviewSample", "Preview input {0} gives a curve score of {1}."),
			FText::AsNumber(Args._SampleValue.GetValue()), FText::AsNumber(Marker->Score))
		: LOCTEXT("NoPreviewSample", "Run a preview with a value for this fact to place a marker on the curve.");
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FUtilityEditorStyle::Brush(TEXT("Field")))
		.Padding(8.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(FactName).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 5.0F)
			[
				SNew(SUtilityCurvePlot, Consideration, Marker)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("InputRange", "Input range {0} to {1}"),
					FText::AsNumber(Consideration.Minimum), FText::AsNumber(Consideration.Maximum)))
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
				.AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 4.0F, 0.0F, 0.0F)
			[
				SNew(STextBlock).Text(Summary)
				.ColorAndOpacity(FUtilityEditorStyle::Color(Marker ? TEXT("Accent") : TEXT("Muted")))
				.AutoWrapText(true)
			]
		]
	];
}
}

#undef LOCTEXT_NAMESPACE
