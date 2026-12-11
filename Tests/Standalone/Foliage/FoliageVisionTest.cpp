#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "ScriptedTransmittancePort.h"
#include "VisionFixture.h"
#include <array>
#include <limits>

namespace Nexus::Foliage::Tests
{
using namespace Nexus::Vision;

class FFoliageVisionTest
{
public:
	[[nodiscard]] static bool Run()
	{
		return Vision::Tests::FVisionFixture::Require(JoinAndCancel(), "Delayed children, swaps and cancellation")
			&& Vision::Tests::FVisionFixture::Require(BadMedia(), "Media failures and reordered results")
			&& Vision::Tests::FVisionFixture::Require(MalformedChildren(), "Malformed child polls cannot reuse prior slot data")
			&& Vision::Tests::FVisionFixture::Require(BlockedWithDuplicateClear(), "Duplicate clear cannot pin blocked output")
			&& Vision::Tests::FVisionFixture::Require(VisionTimeout(), "Vision timeout drains both children")
			&& Vision::Tests::FVisionFixture::Require(Supersession(), "Delayed older samples stay stale after a newer submit")
			&& Vision::Tests::FVisionFixture::Require(Fractional(), "Fractional evidence reaches threshold at the expected tick");
	}

private:
	[[nodiscard]] static std::array<FVisionRayRequest, 2> Rays() noexcept
	{
		std::array<FVisionRayRequest, 2> Result{};
		Result[0].Sequence = 5;
		Result[0].SubmitFrame = 1;
		Result[0].To = {1, 0, 0};
		Result[1] = Result[0];
		Result[1].Sequence = 4;
		Result[1].To = {0, 1, 0};
		Result[1].Tier = EVisionTier::Far;
		return Result;
	}

	[[nodiscard]] static bool JoinAndCancel()
	{
		using Nexus::Attention::Tests::FAttentionAllocationProbe;
		Vision::Tests::FScriptedVisionRayPort Solid;
		FScriptedTransmittancePort Media;
		FGridTransmittancePort Grid;
		Vision::Tests::FScriptedVisionRayPort ReplacementSolid;
		FVisionTransmittancePort Joined;
		const FFoliageTile Tile{0, 0, true};
		FFoliageSnapshotHandle Snapshot;
		if (!Solid.Prepare(1, 2) || !ReplacementSolid.Prepare(1, 2) || Grid.Prepare({1, 2}) != EFoliageBuildStatus::Ready
			|| FFoliageSnapshot::Build({1, {}, {}, std::span(&Tile, 1)}, {}, Snapshot) != EFoliageBuildStatus::Ready
			|| Grid.Publish(Snapshot) != EFoliageBuildStatus::Ready || Joined.Prepare({1, 2}) != EVisionStatus::Ok
			|| Joined.BindProviders(Solid, Media) != EVisionStatus::Ok || !FAttentionAllocationProbe::Calibrate())
		{
			return false;
		}
		Solid.SetRule({0, 2, EVisionRayOutcome::Clear, false, true});
		Media.NextDelay = 3;
		Media.CancelDelay = 1;
		Joined.SetAdmission({1, 0, 1});
		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		const std::array<FVisionRayRequest, 2> In = Rays();
		std::array<FVisionRayResult, 2> Out{};
		bool bValid = Joined.Submit(1, In) == EVisionSubmitStatus::Accepted
			&& Joined.BindProviders(Solid, Grid) == EVisionStatus::Pending
			&& Joined.Submit(2, In) == EVisionSubmitStatus::Backpressure;
		Joined.RequestCancel(1);
		Joined.RequestCancel(1);
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Pending;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Pending;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Cancelled;
		bValid &= Solid.GetCancelCalls() == 1 && Media.Cancels == 1 && Joined.GetStats().Outstanding == 0;
		bValid &= Joined.BindProviders(Solid, Grid) == EVisionStatus::Ok;
		Joined.SetAdmission({1, 0, 1});
		bValid &= Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Sequence == 4 && Out[1].Sequence == 5 && Out[0].MediaTransmittance == 1.0;
		ReplacementSolid.SetRule({0, 0, EVisionRayOutcome::Blocked});
		bValid &= Joined.BindProviders(ReplacementSolid, Grid) == EVisionStatus::Ok;
		Joined.SetAdmission({1, 0, 1});
		bValid &= Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Outcome == EVisionRayOutcome::Blocked && Out[1].Outcome == EVisionRayOutcome::Blocked;
		return bValid && Joined.GetStats().Outstanding == 0 && FAttentionAllocationProbe::GetCount() == Before
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeFallible;
	}

	[[nodiscard]] static bool BadMedia()
	{
		Vision::Tests::FScriptedVisionRayPort Solid;
		FScriptedTransmittancePort Media;
		FVisionTransmittancePort Joined;
		if (!Solid.Prepare(1, 2) || Joined.Prepare({1, 2}) != EVisionStatus::Ok
			|| Joined.BindProviders(Solid, Media) != EVisionStatus::Ok)
		{
			return false;
		}
		Joined.SetAdmission({1, 0, 1});
		std::array<FVisionRayResult, 2> Out{};
		const std::array<FVisionRayRequest, 2> In = Rays();
		Media.NextStatus = ETransmittanceStatus::RegionalFallback;
		Media.NextDelay = 1;
		bool bValid = Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Pending;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Sequence == 4 && Out[0].MediaTransmittance == 0.5 && Out[1].Sequence == 5;
		Media.NextDelay = 0;
		Media.bIsDuplicate = true;
		bValid &= Fails(Joined, In, Out);
		Media.bIsDuplicate = false;
		Media.bHasWrongRevision = true;
		bValid &= Fails(Joined, In, Out);
		Media.bHasWrongRevision = false;
		Media.NextTransmittance = std::numeric_limits<double>::quiet_NaN();
		bValid &= Fails(Joined, In, Out);
		Media.NextSubmission = ETransmittanceSubmitStatus::Capacity;
		bValid &= Fails(Joined, In, Out);
		Solid.SetRule({0, 0, EVisionRayOutcome::Blocked});
		bValid &= Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Outcome == EVisionRayOutcome::Blocked && Out[1].Outcome == EVisionRayOutcome::Blocked;
		const FVisionTransmittanceStats Stats = Joined.GetStats();
		return bValid && Stats.MediaFailed == 6 && Stats.MediaBudgetExhausted == 2 && Stats.Fallback == 2;
	}

	[[nodiscard]] static bool Fails(FVisionTransmittancePort& Port, const std::span<const FVisionRayRequest> In,
		const std::span<FVisionRayResult> Out) noexcept
	{
		const bool bAccepted = Port.Submit(1, In) == EVisionSubmitStatus::Accepted;
		const FVisionPoll P = Port.Poll(1, Out);
		return bAccepted && P.Status == EVisionPollStatus::Complete
			&& Out[0].Outcome == EVisionRayOutcome::Failed && Out[1].Outcome == EVisionRayOutcome::Failed;
	}

	[[nodiscard]] static bool MalformedChildren()
	{
		Vision::Tests::FScriptedVisionRayPort Solid;
		FScriptedTransmittancePort Media;
		FVisionTransmittancePort Joined;
		if (!Solid.Prepare(1, 2) || Joined.Prepare({1, 2}) != EVisionStatus::Ok
			|| Joined.BindProviders(Solid, Media) != EVisionStatus::Ok)
		{
			return false;
		}
		Joined.SetAdmission({1, 0, 1});
		const std::array<FVisionRayRequest, 2> In = Rays();
		std::array<FVisionRayResult, 2> Out{};
		bool bValid = Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete;
		Media.bIsUnderwritten = true;
		bValid &= Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Outcome == EVisionRayOutcome::Clear && Out[1].Outcome == EVisionRayOutcome::Failed;
		Media.bIsUnderwritten = false;
		Media.bIsOverstated = true;
		bValid &= Fails(Joined, In, Out);
		Media.bIsOverstated = false;
		Media.bHasUnknownPoll = true;
		Media.CancelDelay = 1;
		bValid &= Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Pending && Media.Cancels == 1;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Pending;
		bValid &= Joined.Poll(1, Out).Status == EVisionPollStatus::Complete
			&& Out[0].Outcome == EVisionRayOutcome::Failed && Out[1].Outcome == EVisionRayOutcome::Failed;
		return bValid && Joined.GetStats().Outstanding == 0;
	}

	[[nodiscard]] static bool BlockedWithDuplicateClear()
	{
		Vision::Tests::FScriptedVisionRayPort Solid;
		FScriptedTransmittancePort Media;
		FVisionTransmittancePort Joined;
		if (!Solid.Prepare(1, 3) || Joined.Prepare({1, 3}) != EVisionStatus::Ok
			|| Joined.BindProviders(Solid, Media) != EVisionStatus::Ok)
		{
			return false;
		}
		const Vision::Tests::FVisionBox Box{{-0.1, 0.3, -0.1}, {0.1, 0.6, 0.1}, {}, 1};
		Solid.SetScene(std::span(&Box, 1));
		Solid.SetRule({0, 0, EVisionRayOutcome::Clear, true, false, false, true});
		Media.NextDelay = 8;
		Joined.SetAdmission({1, 0, 1});
		const std::array<FVisionRayRequest, 2> Pair = Rays();
		std::array<FVisionRayRequest, 3> In{Pair[0], Pair[1], Pair[1]};
		In[2].Sequence = 6;
		std::array<FVisionRayResult, 3> Out{};
		const bool bAccepted = Joined.Submit(1, In) == EVisionSubmitStatus::Accepted;
		const FVisionPoll P = Joined.Poll(1, Out);
		if (P.Status == EVisionPollStatus::Pending && bAccepted)
		{
			Joined.RequestCancel(1);
			(void)Joined.Poll(1, Out);
		}
		return bAccepted && P.Status == EVisionPollStatus::Complete && Media.Cancels == 1
			&& Out[0].Outcome == EVisionRayOutcome::Failed && Out[1].Outcome == EVisionRayOutcome::Failed
			&& Out[2].Outcome == EVisionRayOutcome::Blocked;
	}

	[[nodiscard]] static bool VisionTimeout()
	{
		Vision::Tests::FVisionFixture Fixture(1, 1);
		Fixture.Targets[0].PointMask = 1;
		Fixture.Profile.BatchTimeoutUs = 40'000;
		Fixture.Port.SetRule({3, 1});
		FScriptedTransmittancePort Media;
		Media.NextDelay = 3;
		Media.CancelDelay = 1;
		FVisionTransmittancePort Port;
		if (!Fixture.Prepare() || Port.Prepare({8, 2}) != EVisionStatus::Ok
			|| Port.BindProviders(Fixture.Port, Media) != EVisionStatus::Ok)
		{
			return false;
		}
		Port.SetAdmission({1, 0, 1});
		bool bValid = Fixture.Vision.Update({1, 0, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok;
		bValid &= Fixture.Vision.Update({2, 40'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Port.GetStats().Outstanding == 1 && Fixture.Port.GetCancelCalls() == 1 && Media.Cancels == 1;
		bValid &= Fixture.Vision.Update({3, 50'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Fixture.Vision.GetCounters().CancelledResults == 1 && Port.GetStats().Outstanding == 0;
		while (Fixture.Vision.Shutdown(Port) == EVisionStatus::Pending)
		{
		}
		return bValid;
	}

	[[nodiscard]] static bool Supersession()
	{
		Vision::Tests::FVisionFixture Fixture(1, 1);
		Fixture.Targets[0].PointMask = 1;
		Fixture.Observers[0].Engaged = Fixture.References;
		Fixture.Port.SetRule({2, 0});
		FGridTransmittancePort Grid;
		FVisionTransmittancePort Port;
		const FFoliageTile Tile{0, 0, true};
		FFoliageSnapshotHandle Snapshot;
		if (!Fixture.Prepare() || Grid.Prepare({2, 2}) != EFoliageBuildStatus::Ready
			|| FFoliageSnapshot::Build({1, {}, {}, std::span(&Tile, 1)}, {}, Snapshot) != EFoliageBuildStatus::Ready
			|| Grid.Publish(Snapshot) != EFoliageBuildStatus::Ready || Port.Prepare({2, 2}) != EVisionStatus::Ok
			|| Port.BindProviders(Fixture.Port, Grid) != EVisionStatus::Ok)
		{
			return false;
		}
		Port.SetAdmission({1, 0, 1});
		bool bValid = Fixture.Vision.Update({1, 0, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok;
		Fixture.Port.SetRule({});
		Port.SetAdmission({2, 40'000, 1});
		bValid &= Fixture.Vision.Update({2, 40'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Port.GetStats().Outstanding == 2;
		bValid &= Fixture.Vision.Update({3, 50'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Fixture.Vision.GetCounters().OldestAppliedResultAgeUs == 10'000;
		bValid &= Fixture.Vision.Update({4, 60'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Fixture.Vision.GetCounters().StaleResults == 1 && Port.GetStats().Outstanding == 0;
		while (Fixture.Vision.Shutdown(Port) == EVisionStatus::Pending)
		{
		}
		return bValid;
	}

	[[nodiscard]] static bool Fractional()
	{
		Vision::Tests::FVisionFixture Fixture(1, 1);
		Fixture.Targets[0].PointMask = 1;
		Fixture.Targets[0].AngularSize = 2.0;
		Fixture.Profile.UnseenRefreshUs = 1'000'000;
		Fixture.Profile.EvidenceTtlUs[0] = 900'000;
		FScriptedTransmittancePort Media;
		FVisionTransmittancePort Port;
		if (!Fixture.Prepare() || Port.Prepare({8, 2}) != EVisionStatus::Ok
			|| Port.BindProviders(Fixture.Port, Media) != EVisionStatus::Ok)
		{
			return false;
		}
		Port.SetAdmission({1, 0, 1});
		bool bValid = Fixture.Vision.Update({1, 0, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok;
		bValid &= Fixture.Vision.Update({2, 10'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok;
		bValid &= Fixture.Vision.Update({3, 509'999, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Fixture.Vision.GetObservations().empty();
		bValid &= Fixture.Vision.Update({4, 510'000, Fixture.Observers, Fixture.Targets}, Port) == EVisionStatus::Ok
			&& Fixture.Vision.GetObservations().size() == 1
			&& Fixture.Vision.GetObservations()[0].Stage == EVisionStage::Glimpse
			&& Fixture.Vision.GetObservations()[0].LastVisibleUs == 0;
		while (Fixture.Vision.Shutdown(Port) == EVisionStatus::Pending)
		{
		}
		return bValid;
	}
};
}

int main()
{
	return Nexus::Foliage::Tests::FFoliageVisionTest::Run() ? 0 : 1;
}
