#include "Geometry/FoliageChordPacket.h"
#include "Foliage/Data/Structs/FoliagePlacement.h"
#include "Foliage/Data/Structs/FoliageProfile.h"
#include "Geometry/FoliageChordDirection.h"
#include "Geometry/FoliageIntersections.h"
#include "Profiling/FoliageInsights.h"

#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
#include <immintrin.h>
#endif

namespace Nexus::Foliage
{
std::array<FFoliageRayChord, FFoliageChordPacket::Width> FFoliageChordPacket::Solve(
	const std::span<const FFoliagePlacement, Width> Placements, const FFoliageProfile& Profile,
	const FFoliageVector& From, const FFoliageChordDirection& Direction) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_EllipsoidPacketSolve);
	std::array<FFoliageRayChord, Width> Chords;
#if defined(_M_X64) && defined(_MSC_VER) && !defined(__clang__)
	const FFoliageVector& A = Placements[0].CentreMetres;
	const FFoliageVector& B = Placements[1].CentreMetres;
	const FFoliageVector& C = Placements[2].CentreMetres;
	const FFoliageVector& D = Placements[3].CentreMetres;
	const __m256d LocalX = _mm256_sub_pd(_mm256_set1_pd(From.X), _mm256_set_pd(D.X, C.X, B.X, A.X));
	const __m256d LocalY = _mm256_sub_pd(_mm256_set1_pd(From.Y), _mm256_set_pd(D.Y, C.Y, B.Y, A.Y));
	const __m256d LocalZ = _mm256_sub_pd(_mm256_set1_pd(From.Z), _mm256_set_pd(D.Z, C.Z, B.Z, A.Z));
	const __m256d X = _mm256_div_pd(LocalX, _mm256_set1_pd(Profile.RadiiMetres.X));
	const __m256d Y = _mm256_div_pd(LocalY, _mm256_set1_pd(Profile.RadiiMetres.Y));
	const __m256d Z = _mm256_div_pd(LocalZ, _mm256_set1_pd(Profile.RadiiMetres.Z));
	const __m256d Dx = _mm256_set1_pd(Direction.Unit.X);
	const __m256d Dy = _mm256_set1_pd(Direction.Unit.Y);
	const __m256d Dz = _mm256_set1_pd(Direction.Unit.Z);
	const __m256d Projection = _mm256_xor_pd(_mm256_set1_pd(-0.0),
		_mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(X, Dx), _mm256_mul_pd(Y, Dy)), _mm256_mul_pd(Z, Dz)));
	const __m256d Nx = _mm256_fmadd_pd(Projection, Dx, X);
	const __m256d Ny = _mm256_fmadd_pd(Projection, Dy, Y);
	const __m256d Nz = _mm256_fmadd_pd(Projection, Dz, Z);
	const __m256d One = _mm256_set1_pd(1.0);
	const __m256d Zero = _mm256_setzero_pd();
	const __m256d Radius = _mm256_sub_pd(
		One, _mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(Nx, Nx), _mm256_mul_pd(Ny, Ny)), _mm256_mul_pd(Nz, Nz)));
	const __m256d PositiveRadius = _mm256_cmp_pd(Radius, Zero, _CMP_GT_OQ);
	const __m256d Half = _mm256_sqrt_pd(_mm256_and_pd(Radius, PositiveRadius));
	const __m256d Length = _mm256_set1_pd(Direction.Length);
	const __m256d First =
		_mm256_max_pd(_mm256_div_pd(_mm256_and_pd(_mm256_sub_pd(Projection, Half), PositiveRadius), Length), Zero);
	const __m256d Last =
		_mm256_min_pd(_mm256_div_pd(_mm256_and_pd(_mm256_add_pd(Projection, Half), PositiveRadius), Length), One);
	const std::uint32_t Hits = static_cast<std::uint32_t>(
		_mm256_movemask_pd(_mm256_and_pd(PositiveRadius, _mm256_cmp_pd(First, Last, _CMP_LT_OQ))));
	std::array<double, Width> Starts;
	std::array<double, Width> Ends;
	std::array<double, Width> Heights;
	_mm256_storeu_pd(Starts.data(), First);
	_mm256_storeu_pd(Ends.data(), Last);
	_mm256_storeu_pd(Heights.data(), LocalZ);
	const int HeightDirection = (Direction.LocalZ > 0.0) - (Direction.LocalZ < 0.0);
	for (std::size_t I = 0; I < Width; ++I)
	{
		const bool bHasHit = (Hits & (std::uint32_t{1} << I)) != 0;
		const double Split =
			bHasHit && HeightDirection != 0 ? (Profile.SplitHeightMetres - Heights[I]) / Direction.LocalZ : 0.0;
		Chords[I] = {Starts[I], Ends[I], Split, HeightDirection, bHasHit, Heights[I] < Profile.SplitHeightMetres};
	}
	_mm256_zeroupper();
#else
	for (std::size_t I = 0; I < Width; ++I)
	{
		Chords[I] = FFoliageIntersections::PrepareChord(Placements[I], Profile, From, Direction);
	}
#endif
	return Chords;
}
}
