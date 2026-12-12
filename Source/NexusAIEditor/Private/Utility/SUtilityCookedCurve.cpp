#include "SUtilityCookedCurve.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"

namespace Nexus::Utility
{
void SUtilityCookedCurve::Construct(const FArguments&, const FUtilityProfileConsideration& Consideration)
{
	Samples = Consideration.Samples;
}

FVector2D SUtilityCookedCurve::ComputeDesiredSize(float) const
{
	return {240.0, 68.0};
}

int32 SUtilityCookedCurve::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
	const FPaintGeometry Paint = Geometry.ToPaintGeometry();
	const FVector2f Size(Geometry.GetLocalSize());
	constexpr float Padding = 5.0F;
	const float Width = FMath::Max(0.0F, Size.X - Padding * 2.0F);
	const float Height = FMath::Max(0.0F, Size.Y - Padding * 2.0F);
	FSlateDrawElement::MakeBox(Elements, Layer, Paint, FAppStyle::GetBrush(TEXT("Brushes.Panel")));
	TArray<FVector2f> Points;
	Points.Reserve(Samples.size());
	for (FUtilityIndex Index = 0; Index < Samples.size(); ++Index)
	{
		const float Fraction = static_cast<float>(Index) / static_cast<float>(Samples.size() - 1);
		Points.Add({Padding + Fraction * Width, Padding + (1.0F - Samples[Index]) * Height});
	}
	const FLinearColor Line(0.22F, 0.73F, 0.79F);
	FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, MoveTemp(Points), ESlateDrawEffect::None, Line, true, 1.5F);
	return Layer + 1;
}
}
