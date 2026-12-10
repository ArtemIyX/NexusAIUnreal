#include "VisionFixture.h"

#include "AttentionAllocationProbe.h"

namespace Nexus::Vision::Tests
{
class FVisionAllocationTest
{
public:
	[[nodiscard]] static bool Run()
	{
		using Nexus::Attention::Tests::FAttentionAllocationProbe;
		FVisionFixture Fixture(32, 32);
		Fixture.Profile.Limits.MaxCandidateVisits = 256;
		Fixture.Profile.Limits.MaxPairs = 64;
		Fixture.Profile.Limits.MaxRaysPerFrame = 32;
		Fixture.Profile.Limits.EngagedReserve = 16;
		Fixture.Profile.Limits.MaxOutstandingBatches = 2;
		Fixture.Profile.UnseenRefreshUs = 1;
		Fixture.Port.SetRule({32, 3});
		if (!Fixture.Prepare() || !FAttentionAllocationProbe::Calibrate())
		{
			return false;
		}
		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		bool bHasBackpressure = false;
		bool bHasCapacity = false;
		for (FVisionTimeUs Frame = 0; Frame < 128; ++Frame)
		{
			++Fixture.Targets[0].Entity.Generation;
			Fixture.References[0].Expected = Fixture.Targets[0].Entity;
			const EVisionStatus Status = Fixture.Tick(Frame * 10'000);
			if (Status != EVisionStatus::Ok && Status != EVisionStatus::Backpressure)
			{
				return false;
			}
			const FVisionCounters Work = Fixture.Vision.GetCounters();
			bHasBackpressure |= Status == EVisionStatus::Backpressure;
			bHasCapacity |= Work.ActivePairs == Fixture.Profile.Limits.MaxPairs
						 && Work.CandidateVisits == Fixture.Profile.Limits.MaxCandidateVisits
						 && Work.RaysScheduled == Fixture.Profile.Limits.MaxRaysPerFrame;
		}
		while (Fixture.Vision.Shutdown(Fixture.Port) == EVisionStatus::Pending)
		{
		}
		const std::size_t After = FAttentionAllocationProbe::GetCount();
		return FVisionFixture::Require(bHasCapacity && bHasBackpressure && Before == After,
			"Calibrated zero allocations through maxima, pair churn, queue saturation and acknowledged cleanup");
	}
};
}

int main()
{
	return Nexus::Vision::Tests::FVisionAllocationTest::Run() ? 0 : 1;
}
