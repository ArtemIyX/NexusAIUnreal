#include "FoliageEditorSampler.h"
#include "Containers/Set.h"
#include <cmath>

namespace Nexus::Foliage
{
double FFoliageEditorSampler::OpacityAt(const FFoliageMaskedSurface& S, const FVector2D& UV) noexcept
{
	if (UV.ContainsNaN())
	{
		return 0.0;
	}
	if (S.Bytes.IsEmpty())
	{
		return S.Coverage;
	}
	const double U = UV.X - std::floor(UV.X);
	const double V = UV.Y - std::floor(UV.Y);
	const int64 X = FMath::Min(static_cast<int64>(U * static_cast<double>(S.Width)), S.Width - 1);
	const int64 Y = FMath::Min(static_cast<int64>(V * static_cast<double>(S.Height)), S.Height - 1);
	const int64 Index = (Y * S.Width + X) * S.Channels + S.Channels - 1;
	constexpr double MaxTexel = 255.0;
	return static_cast<double>(S.Bytes[Index]) / MaxTexel >= S.Clip ? S.Coverage : 0.0;
}

FIntPoint FFoliageEditorSampler::GetBoundary(const FFoliageLeafTriangle& T, const double U, const double V) noexcept
{
	const double Weights[] = {1.0 - U - V, U, V};
	int32 Vertices[3]{};
	int32 Count = 0;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Weights); ++Index)
	{
		if (Weights[Index] > BarycentricTolerance)
		{
			Vertices[Count++] = T.VertexIds[Index];
		}
	}
	if (Count == 1)
	{
		return {Vertices[0], INDEX_NONE};
	}
	if (Count == 2)
	{
		return {FMath::Min(Vertices[0], Vertices[1]), FMath::Max(Vertices[0], Vertices[1])};
	}
	return {INDEX_NONE, INDEX_NONE};
}

FFoliageLeafHit FFoliageEditorSampler::Trace(
	const FFoliageEditorChord& C, const FFoliageLeafTriangle& T, const FFoliageMaskedSurface& Surface) noexcept
{
	const FVector A = T.Positions[1] - T.Positions[0];
	const FVector B = T.Positions[2] - T.Positions[0];
	const FVector Cross = FVector::CrossProduct(C.Delta, B);
	const double Determinant = FVector::DotProduct(A, Cross);
	constexpr double ParallelTolerance = 1e-10;
	if (!std::isfinite(Determinant) || FMath::Abs(Determinant) <= ParallelTolerance)
	{
		return {};
	}
	const FVector Offset = C.From - T.Positions[0];
	const double U = FVector::DotProduct(Offset, Cross) / Determinant;
	const FVector OtherCross = FVector::CrossProduct(Offset, A);
	const double V = FVector::DotProduct(C.Delta, OtherCross) / Determinant;
	const double Fraction = FVector::DotProduct(B, OtherCross) / Determinant;
	if (!std::isfinite(U) || !std::isfinite(V) || !std::isfinite(Fraction) || U < -BarycentricTolerance
		|| V < -BarycentricTolerance || U + V > 1.0 + BarycentricTolerance || Fraction < 0.0 || Fraction >= 1.0)
	{
		return {};
	}
	const FVector2D UV = T.UVs[0] * (1.0 - U - V) + T.UVs[1] * U + T.UVs[2] * V;
	return {OpacityAt(Surface, UV), GetBoundary(T, U, V), true};
}

FFoliageBakeSample FFoliageEditorSampler::Sample(const FFoliageEditorGeometry& G, const FFoliageEditorChord& C) noexcept
{
	double T = 1.0;
	TSet<FIntPoint> Boundaries;
	for (const FFoliageLeafTriangle& Triangle : G.Triangles)
	{
		const FFoliageLeafHit Hit = Trace(C, Triangle, G.Surfaces[Triangle.Surface]);
		if (!Hit.bHasHit || (Hit.Boundary.X != INDEX_NONE && Boundaries.Contains(Hit.Boundary)))
		{
			continue;
		}
		if (Hit.Boundary.X != INDEX_NONE)
		{
			// Mesh topology identifies triangulation edges without conflating separate cards.
			Boundaries.Add(Hit.Boundary);
		}
		T *= 1.0 - Hit.Opacity;
	}
	const double Path = C.Delta.Size() / CentimetresPerMetre;
	double Low = C.From.Z < C.SplitCentimetres ? Path : 0.0;
	if (C.Delta.Z != 0.0)
	{
		const double U = FMath::Clamp((C.SplitCentimetres - C.From.Z) / C.Delta.Z, 0.0, 1.0);
		Low = (C.Delta.Z > 0.0 ? U : 1.0 - U) * Path;
	}
	return {Low, Path - Low, T};
}

FFoliageEditorChord FFoliageEditorSampler::MakeChord(
	const FFoliageProfile& P, const FVector& Centre, const FVector& Direction, const double Offset) noexcept
{
	const FVector Axis = Direction.GetSafeNormal();
	const FVector Orthogonal =
		Axis.Z != 1.0 ? (FVector::UpVector - Axis.Z * Axis).GetSafeNormal() : FVector::RightVector;
	const FVector Radius(P.RadiiMetres.X * CentimetresPerMetre, P.RadiiMetres.Y * CentimetresPerMetre,
		P.RadiiMetres.Z * CentimetresPerMetre);
	const double Extent = std::sqrt(1.0 - Offset * Offset);
	const FVector From = Centre + Radius * (Orthogonal * Offset - Axis * Extent);
	return {From, Radius * Axis * (2.0 * Extent), Centre.Z + P.SplitHeightMetres * CentimetresPerMetre};
}

void FFoliageEditorSampler::Capture(const FFoliageEditorGeometry& G, const FFoliageProfile& P,
	TArray<FFoliageBakeSample>& Fit, TArray<FFoliageBakeSample>& Holdout)
{
	const FVector Directions[] = {
		{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}, {1, -1, 0}, {1, 1, 1}, {1, -1, 1}};
	constexpr double Offsets[] = {-0.77, -0.49, -0.21, 0.12, 0.44, 0.73};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Directions); ++Index)
	{
		TArray<FFoliageBakeSample>& Samples = Index < 6 ? Fit : Holdout;
		for (const double Offset : Offsets)
		{
			Samples.Add(Sample(G, MakeChord(P, G.Centre, Directions[Index], Offset)));
		}
	}
}
}
