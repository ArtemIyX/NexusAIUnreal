#include "VisionFixture.h"

#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Vision/Integration/VisionTransmittancePort.h"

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
		if (!Fixture.Prepare() || !FAttentionAllocationProbe::Calibrate() || !VerifyPrepareRecovery(Fixture)
			|| !VerifyCompositionRecovery() || !Fixture.Prepare())
		{
			return false;
		}
		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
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
		return FVisionFixture::Require(
			bHasCapacity && bHasBackpressure && Before == After
				&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeFallible,
			"Calibrated zero allocations through maxima, pair churn, queue saturation and acknowledged cleanup");
	}

private:
	static constexpr std::size_t MaxFailureAttempts = 32;

	[[nodiscard]] static bool VerifyPrepareRecovery(FVisionFixture& Fixture)
	{
		FVisionProfile Next = Fixture.Profile;
		Next.Limits.MaxPairs /= 2;
		const std::size_t PreviousBytes = Fixture.Vision.GetReservedBytes();
		for (std::size_t FailureAt = 0; FailureAt < MaxFailureAttempts; ++FailureAt)
		{
			const RuntimeSupport::FAllocationFailureScope Fault(FailureAt);
			const EVisionStatus Status = Fixture.Vision.Prepare(Next);
			if (Status == EVisionStatus::Ok)
			{
				return FVisionFixture::Require(FailureAt > 0 && Fixture.Vision.GetReservedBytes() < PreviousBytes,
					"successful Vision preparation publishes the new capacity");
			}
			if (!FVisionFixture::Require(
					Status == EVisionStatus::AllocationFailure && Fixture.Vision.GetReservedBytes() == PreviousBytes,
					"failed Vision preparation preserves previous capacity"))
			{
				return false;
			}
		}
		return false;
	}

	[[nodiscard]] static bool VerifyCompositionRecovery()
	{
		FVisionTransmittancePort Composition;
		const FVisionTransmittanceLimits Initial{2, 16};
		if (Composition.Prepare(Initial) != EVisionStatus::Ok)
		{
			return false;
		}
		FVisionTransmittanceLimits Next = Initial;
		++Next.MaxRaysPerBatch;
		const std::size_t PreviousBytes = Composition.GetStats().ReservedBytes;
		for (std::size_t FailureAt = 0; FailureAt < MaxFailureAttempts; ++FailureAt)
		{
			const RuntimeSupport::FAllocationFailureScope Fault(FailureAt);
			const EVisionStatus Status = Composition.Prepare(Next);
			if (Status == EVisionStatus::Ok)
			{
				return FVisionFixture::Require(FailureAt > 0 && Composition.GetStats().ReservedBytes > PreviousBytes,
					"successful composition preparation publishes the new capacity");
			}
			if (!FVisionFixture::Require(
					Status == EVisionStatus::AllocationFailure && Composition.GetStats().ReservedBytes == PreviousBytes,
					"failed composition preparation preserves previous capacity"))
			{
				return false;
			}
		}
		return false;
	}
};
}

int main()
{
	return Nexus::Vision::Tests::FVisionAllocationTest::Run() ? 0 : 1;
}
