#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include <array>
#include <iostream>

namespace Nexus::Foliage::Tests
{
class FFoliageProviderTest
{
public:
	[[nodiscard]] static bool ReusePreservesBudget()
	{
		const FFoliageTile Tile{0, 0, false, 0.5};
		FFoliageSnapshotHandle Snapshot;
		FGridTransmittanceConfig Config;
		Config.MaxOutstandingBatches = 1;
		Config.MaxQueriesPerBatch = 3;
		Config.BatchBudget.Cells = 2;
		FGridTransmittancePort Grid;
		if (FFoliageSnapshot::Build({1, {}, {}, std::span(&Tile, 1)}, {}, Snapshot) != EFoliageBuildStatus::Ready
			|| Grid.Prepare(Config) != EFoliageBuildStatus::Ready || Grid.Publish(Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const FTransmittanceQuery Queries[] = {{1, 1, 0, {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}},
			{2, 1, 0, {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}, {3, 1, 0, {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}};
		FTransmittanceResult Results[3];
		if (Grid.Submit(1, Queries) != ETransmittanceSubmitStatus::Accepted
			|| Grid.Poll(1, Results).Count != std::size(Results))
		{
			return false;
		}
		return Results[0].Status == ETransmittanceStatus::RegionalFallback
			&& Results[1].Status == Results[0].Status && Results[1].Sequence == 2
			&& Results[1].OpticalDepth == Results[0].OpticalDepth && Results[1].Work.Cells == 1
			&& Results[2].Sequence == 3 && Results[2].Status == ETransmittanceStatus::Capacity
			&& Grid.GetStats().ReusedQueries == 1 && Grid.GetStats().Work.Cells == 2;
	}

	[[nodiscard]] static bool Run()
	{
		using Nexus::Attention::Tests::FAttentionAllocationProbe;
		FFoliageTile Tile{0, 0, true};
		FFoliageSnapshotHandle Old;
		FFoliageSnapshotHandle Replacement;
		if (FFoliageSnapshot::Build({1, {}, {}, std::span(&Tile, 1)}, {}, Old) != EFoliageBuildStatus::Ready
			|| FFoliageSnapshot::Build({2, {}, {}, std::span(&Tile, 1)}, {}, Replacement) != EFoliageBuildStatus::Ready
			|| !FAttentionAllocationProbe::Calibrate())
		{
			return false;
		}
		FGridTransmittanceConfig Config;
		Config.MaxOutstandingBatches = 2;
		Config.MaxQueriesPerBatch = 2;
		Config.MaxRetainedRevisions = 1;
		Config.BatchBudget.Cells = 1;
		FGridTransmittancePort Grid;
		if (Grid.Prepare(Config) != EFoliageBuildStatus::Ready || Grid.Publish(Old) != EFoliageBuildStatus::Ready)
		{
			return false;
		}

		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		Old.reset();
		std::array<FTransmittanceQuery, 2> Queries{{{1, 1, 0, {0.1, 0, 0}, {0.9, 0, 0}},
			{2, 1, 0, {0.1, 0, 0}, {0.9, 0, 0}}}};
		std::array<FTransmittanceResult, 2> Results{};
		if (Grid.Submit(1, Queries) != ETransmittanceSubmitStatus::Accepted
			|| Grid.Submit(2, Queries) != ETransmittanceSubmitStatus::Accepted
			|| Grid.Submit(3, Queries) != ETransmittanceSubmitStatus::Capacity)
		{
			return false;
		}
		Queries[0].Sequence = 99;
		Grid.RequestCancel(1);
		Grid.RequestCancel(1);
		if (Grid.Publish(Replacement) != EFoliageBuildStatus::Capacity
			|| Grid.Poll(1, {}).Status != ETransmittancePollStatus::Cancelled
			|| Grid.Publish(Replacement) != EFoliageBuildStatus::Capacity
			|| Grid.Poll(2, std::span(Results).first(1)).Status != ETransmittancePollStatus::Pending
			|| Grid.Poll(2, Results).Status != ETransmittancePollStatus::Complete || !CheckOutput(Results)
			|| Grid.Publish(Replacement) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		Queries[0].Sequence = Queries[1].Sequence;
		const FGridTransmittanceStats Stats = Grid.GetStats();
		return Grid.Submit(2, Queries) == ETransmittanceSubmitStatus::InvalidInput && Stats.Outstanding == 0
			&& Stats.Cancelled == 2 && Stats.BudgetExhausted == 2 && Stats.PeakRetainedRevisions == 1
			&& FAttentionAllocationProbe::GetCount() == Before
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeFallible;
	}

private:
	[[nodiscard]] static bool CheckOutput(const std::array<FTransmittanceResult, 2>& R) noexcept
	{
		return R[0].Sequence == 1 && R[0].Revision == 1 && R[0].Status == ETransmittanceStatus::Exact
			&& R[0].Transmittance == 1.0 && R[1].Sequence == 2 && R[1].Status == ETransmittanceStatus::Capacity;
	}
};
}

int main()
{
	if (!Nexus::Foliage::Tests::FFoliageProviderTest::Run()
		|| !Nexus::Foliage::Tests::FFoliageProviderTest::ReusePreservesBudget())
	{
		std::cerr << "Port ownership, bounded poll, work cap or allocation validation failed\n";
		return 1;
	}
	return 0;
}
