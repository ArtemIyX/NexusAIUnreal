#include "Foliage/Bake/FoliageCook.h"
#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "FoliageBushFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <iostream>

namespace Nexus::Foliage::Tests
{
using RuntimeSupport::FAllocationFailureScope;
using RuntimeSupport::FFallibleAllocation;

class FFoliageAllocationFailureTest
{
public:
	[[nodiscard]] static bool Cook()
	{
		const FFoliageProfile Profile = FFoliageBushFixture::Profile();
		const FFoliagePlacement Placement{1, Profile.Key, {-3.0, 1.0, 0.25}};
		const FFoliageTile Tile{-1, 0, true};
		FFoliageCookedData Input;
		if (!Input.Profiles.TryAssign(&Profile, &Profile + 1) || !Input.Tiles.TryAssign(&Tile, &Tile + 1)
			|| !Input.Placements.TryAssign(&Placement, &Placement + 1))
		{
			return false;
		}

		FFoliageCookedBytes Binary;
		const std::size_t BeforeEncode = FFallibleAllocation::AllocationAttempts();
		if (FFoliageCook::Encode(Input, {}, Binary) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const std::size_t EncodeAllocations = FFallibleAllocation::AllocationAttempts() - BeforeEncode;
		FFoliageCookedBytes Previous;
		if (EncodeAllocations == 0 || !Previous.TryCopy(Binary))
		{
			return false;
		}
		for (std::size_t FailAfter = 0; FailAfter < EncodeAllocations; ++FailAfter)
		{
			const FAllocationFailureScope Failure(FailAfter);
			if (FFoliageCook::Encode(Input, {}, Binary) != EFoliageBuildStatus::Capacity
				|| !std::ranges::equal(Binary, Previous))
			{
				return false;
			}
		}

		return Decode(Binary);
	}

	[[nodiscard]] static bool Snapshot()
	{
		const FFoliageProfile Profile = FFoliageBushFixture::Profile();
		const FFoliagePlacement Placement{1, Profile.Key, {-3.0, 1.0, 0.25}};
		const FFoliageTile Tile{-1, 0, true};
		FFoliageSnapshotInput Input{1, std::span(&Profile, 1), std::span(&Placement, 1), std::span(&Tile, 1)};
		FFoliageGridConfig Grid;
		Grid.TileSideCells = 4;
		Grid.bHasFarCellAverages = true;
		FFoliageSnapshotHandle Original;
		const std::size_t Before = FFallibleAllocation::AllocationAttempts();
		if (FFoliageSnapshot::Build(Input, Grid, Original) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const std::size_t Allocations = FFallibleAllocation::AllocationAttempts() - Before;
		if (Allocations < 2)
		{
			return false;
		}
		Input.Revision = 2;
		FFoliageSnapshotHandle Output = Original;
		for (std::size_t FailAfter = 0; FailAfter + 1 < Allocations; ++FailAfter)
		{
			const FAllocationFailureScope Failure(FailAfter);
			if (FFoliageSnapshot::Build(Input, Grid, Output) != EFoliageBuildStatus::Capacity
				|| Output.get() != Original.get())
			{
				return false;
			}
		}
		const FAllocationFailureScope Failure(Allocations - 1);
		if (FFoliageSnapshot::Build(Input, Grid, Output) != EFoliageBuildStatus::Ready || Output->GetRevision() != 2
			|| Output->GetStats().ReservedBytes >= Original->GetStats().ReservedBytes)
		{
			return false;
		}

		return SameTransmission(*Original, *Output);
	}

	[[nodiscard]] static bool Provider()
	{
		const FFoliageTile Tile{0, 0, true};
		FFoliageSnapshotHandle Snapshot;
		FGridTransmittancePort Port;
		const FGridTransmittanceConfig Config{2, 2};
		const std::size_t Before = FFallibleAllocation::AllocationAttempts();
		if (Port.Prepare(Config) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const std::size_t Allocations = FFallibleAllocation::AllocationAttempts() - Before;
		if (Allocations == 0
			|| FFoliageSnapshot::Build({1, {}, {}, std::span(&Tile, 1)}, {}, Snapshot) != EFoliageBuildStatus::Ready
			|| Port.Publish(Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}

		const std::size_t Reserved = Port.GetStats().ReservedBytes;
		const FTransmittanceQuery Query{1, 1, 0, {0.25, 0.25, 0.25}, {0.75, 0.25, 0.25}};
		for (std::size_t FailAfter = 0; FailAfter < Allocations; ++FailAfter)
		{
			const FAllocationFailureScope Failure(FailAfter);
			if (Port.Prepare(Config) != EFoliageBuildStatus::Capacity || Port.GetStats().ReservedBytes != Reserved)
			{
				return false;
			}

			const std::size_t AfterPrepare = FFallibleAllocation::AllocationAttempts();
			FTransmittanceResult Result;
			if (Port.Submit(1, std::span(&Query, 1)) != ETransmittanceSubmitStatus::Accepted
				|| Port.Poll(1, std::span(&Result, 1)).Status != ETransmittancePollStatus::Complete
				|| Result.Status != ETransmittanceStatus::Exact
				|| FFallibleAllocation::AllocationAttempts() != AfterPrepare)
			{
				return false;
			}
		}
		return true;
	}

private:
	[[nodiscard]] static bool Decode(const FFoliageCookedBytes& Binary)
	{
		FFoliageCookedData Output;
		const std::size_t Before = FFallibleAllocation::AllocationAttempts();
		if (FFoliageCook::Decode(Binary, {}, Output) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const std::size_t Allocations = FFallibleAllocation::AllocationAttempts() - Before;
		const FFoliageProfile* const Previous = Output.Profiles.data();
		for (std::size_t FailAfter = 0; FailAfter < Allocations; ++FailAfter)
		{
			const FAllocationFailureScope Failure(FailAfter);
			if (FFoliageCook::Decode(Binary, {}, Output) != EFoliageBuildStatus::Capacity
				|| Output.Profiles.data() != Previous || Output.Profiles.size() != 1 || Output.Placements.size() != 1
				|| Output.Tiles.size() != 1)
			{
				return false;
			}
		}
		return Allocations != 0;
	}

	[[nodiscard]] static bool SameTransmission(const FFoliageSnapshot& Direct, const FFoliageSnapshot& Sparse)
	{
		FTransmittanceQuery Query{1, Direct.GetRevision(), 0, {-7.0, 1.0, 0.0}, {-1.0, 1.0, 0.0}};
		for (const ETransmittanceTier Tier : {ETransmittanceTier::Near, ETransmittanceTier::Far})
		{
			Query.Tier = Tier;
			Query.Revision = Direct.GetRevision();
			const FTransmittanceResult A = FFoliageGridMarcher::March(Direct, Query);
			Query.Revision = Sparse.GetRevision();
			const FTransmittanceResult B = FFoliageGridMarcher::March(Sparse, Query);
			if (A.Status != ETransmittanceStatus::Exact || A.Status != B.Status || A.OpticalDepth != B.OpticalDepth
				|| A.Transmittance != B.Transmittance || A.Work.Cells != B.Work.Cells
				|| A.Work.Intersections != B.Work.Intersections)
			{
				return false;
			}
		}
		return true;
	}
};
}

int main()
{
	using Nexus::Foliage::Tests::FFoliageAllocationFailureTest;
	if (!FFoliageAllocationFailureTest::Cook())
	{
		std::cerr << "Allocation failure changed foliage cook output\n";
		return 1;
	}
	if (!FFoliageAllocationFailureTest::Snapshot())
	{
		std::cerr << "Allocation failure changed retained foliage snapshot or lookup results\n";
		return 1;
	}
	if (!FFoliageAllocationFailureTest::Provider())
	{
		std::cerr << "Allocation failure changed active foliage provider state\n";
		return 1;
	}
	return 0;
}
