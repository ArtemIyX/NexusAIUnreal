#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include <array>
#include <bit>
#include <iostream>

namespace Nexus::Foliage::Tests
{
class FFoliagePacketTest
{
public:
	[[nodiscard]] static bool Run()
	{
		const FFoliageProfile Profiles[] = {
			{1, 1, 1, {1.0, 0.75, 1.0}, 0.4, 1.7, 0.125}, {2, 1, 1, {1.0, 0.75, 1.0}, 0.4, 1.7, 0.125}};
		const FFoliageTile Tile{0, 0, true};
		std::array<FFoliagePlacement, 4> Placements{
			{{1, 1, {1.0, 1.0, 0.0}}, {2, 1, {2.0, 1.25, 0.25}}, {3, 1, {3.0, 0.5, 0.25}}, {4, 1, {3.75, 1.5, 0.0}}}};
		Placements[1].DensityMultiplier = 0.5;
		std::shared_ptr<const FFoliageSnapshot> Packet;
		std::shared_ptr<const FFoliageSnapshot> Scalar;
		const FFoliageSnapshotInput Input{1, Profiles, Placements, std::span(&Tile, 1)};
		if (FFoliageSnapshot::Build(Input, {}, Packet) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		// Different profile keys keep the scalar path while preserving each instance's density and geometry.
		Placements[1].ProfileKey = Profiles[1].Key;
		Placements[3].ProfileKey = Profiles[1].Key;
		if (FFoliageSnapshot::Build(Input, {}, Scalar) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		return CompareRays(*Packet, *Scalar);
	}

private:
	[[nodiscard]] static bool CompareRays(const FFoliageSnapshot& Packet, const FFoliageSnapshot& Scalar)
	{
		const FTransmittanceQuery Queries[] = {{1, 1, 0, {0.0, 1.0, 0.0}, {5.0, 1.0, 0.0}},
			{2, 1, 0, {5.0, 1.0, 0.75}, {0.0, 1.0, -0.5}}, {3, 1, 0, {1.0, 1.0, 0.0}, {5.0, 2.0, 1.0}},
			{4, 1, 0, {0.0, 1.75, 0.0}, {5.0, 1.75, 0.0}}, {5, 1, 0, {0.0, 4.0, 0.0}, {5.0, 4.0, 0.0}}};
		for (const FTransmittanceQuery& Query : Queries)
		{
			if (!Equal(FFoliageGridMarcher::March(Packet, Query), FFoliageGridMarcher::March(Scalar, Query)))
			{
				return false;
			}
		}
		return true;
	}

	[[nodiscard]] static bool Equal(const FTransmittanceResult& A, const FTransmittanceResult& B) noexcept
	{
		return A.Status == B.Status && A.Work.Cells == B.Work.Cells && A.Work.Intersections == B.Work.Intersections
			&& std::bit_cast<std::uint64_t>(A.OpticalDepth) == std::bit_cast<std::uint64_t>(B.OpticalDepth)
			&& std::bit_cast<std::uint64_t>(A.Transmittance) == std::bit_cast<std::uint64_t>(B.Transmittance);
	}
};
}

int main()
{
	if (!Nexus::Foliage::Tests::FFoliagePacketTest::Run())
	{
		std::cerr << "Packet and scalar chord results differ\n";
		return 1;
	}
	return 0;
}
