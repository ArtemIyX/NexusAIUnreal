#include "Beliefs/BeliefIntake.h"
#include "Beliefs/Beliefs.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefCounters.h"
#include <limits>
#include "Beliefs/BeliefUpdate.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <array>
#include <cstdio>
using namespace Nexus::Beliefs;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
FBeliefIntakeHearing Hearing(std::uint64_t Ordinal, FBeliefTimeUs Sample = 1)
{
	return {{1, 1, Ordinal, Sample + 1}, Sample, Sample + 2, FBeliefWedge{{0, 0, 0}, {1, 0, 0}, .2, 5, 10}, .8};
}
int main()
{
	FBeliefIntake Intake;
	REQUIRE(Intake.ReadHearingStatus(Hearing(1).Key) == EBeliefIntakeCaptureStatus::NotPrepared);
	FBeliefIntakeSettings Settings; FBeliefIntakeBinding Binding{1, 1, 1, 0}; FBeliefIntakeCapacity Capacity;
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FBeliefIntake::MeasurePreparation(Settings, Capacity) == EBeliefStatus::Ok && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Intake.Prepare(Binding, Settings) == EBeliefStatus::Ok && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount);
	REQUIRE(Intake.SetInitialSeeds({19}) == EBeliefStatus::Ok);
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		EBeliefStatus Status; { Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = Intake.Prepare(Binding, Settings); }
		REQUIRE(Status == EBeliefStatus::AllocationFailure && Intake.GetSeeds().NextVisionOrdinal == 19);
	}
	auto Small = Settings; Small.MaxPreparedBytes = Capacity.ReservedBytes - 1;
	const auto Attempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Intake.Prepare(Binding, Small) == EBeliefStatus::CapacityExceeded && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	auto Missing = Hearing(1); Missing.Localization.reset(); Missing.Confidence = 0;
	REQUIRE(Intake.CaptureHearing(Missing) == EBeliefIntakeCaptureStatus::Unknown && !Intake.HasPending());
	auto Bad = Hearing(1); Bad.Confidence = 0;
	REQUIRE(Intake.CaptureHearing(Bad) == EBeliefIntakeCaptureStatus::Rejected && !Intake.HasPending());
	Bad = Hearing(1); Bad.Localization->MinRangeM = 0;
	REQUIRE(Intake.CaptureHearing(Bad) == EBeliefIntakeCaptureStatus::Rejected && !Intake.HasPending());
	auto Cue = Hearing(1);
	REQUIRE(Intake.CaptureHearing(Cue) == EBeliefIntakeCaptureStatus::Captured && Intake.HasPending());
	REQUIRE(Intake.CaptureHearing(Cue) == EBeliefIntakeCaptureStatus::Duplicate);
	auto Conflict = Cue; Conflict.Confidence = .5; REQUIRE(Intake.CaptureHearing(Conflict) == EBeliefIntakeCaptureStatus::Conflict);
	FBeliefs Kernel; FBeliefIntakeRelease Release{Cue.Key, 5}; FBeliefIntakeFrame Frame;
	Frame.NowUs = 10; Frame.Released = std::span{&Release, 1};
	REQUIRE(Intake.Update(Frame, Kernel) == EBeliefStatus::NotPrepared && Intake.HasPending());
	REQUIRE(Intake.CancelHearing(Cue.Key) == EBeliefIntakeCaptureStatus::Cancelled
		&& Intake.ReadHearingStatus(Cue.Key) == EBeliefIntakeCaptureStatus::Cancelled
		&& Intake.ReadHearingStatus(Hearing(99).Key) == EBeliefIntakeCaptureStatus::NotFound);
	REQUIRE(Kernel.Prepare(1, {}) == EBeliefStatus::Ok && Intake.Update(Frame, Kernel) == EBeliefStatus::Ok && Kernel.GetTracks().empty() && !Intake.HasPending());
	REQUIRE(Intake.CancelHearing(Hearing(99).Key) == EBeliefIntakeCaptureStatus::NotFound);
	Cue = Hearing(2, 11); Release = {Cue.Key, 15}; Frame.NowUs = 20;
	REQUIRE(Intake.CaptureHearing(Cue) == EBeliefIntakeCaptureStatus::Captured && Intake.Update(Frame, Kernel) == EBeliefStatus::Ok && Kernel.GetTracks().size() == 1
		&& Intake.CancelHearing(Cue.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered);
	const auto Handle = Kernel.GetTracks()[0].Handle;
	REQUIRE(Intake.Update(Frame, Kernel) == EBeliefStatus::Ok && Kernel.GetTracks().size() == 1);
	Cue = Hearing(3, 21); REQUIRE(Intake.CaptureHearing(Cue) == EBeliefIntakeCaptureStatus::Captured);
	FBeliefIntakeVisual Visual{1, {7, 1}, 22, 1000, EBeliefEvidenceKind::Identified, FBeliefPosition{{8, 0, 0}, .5}, .85, true};
	Frame.NowUs = 30; Frame.Released = {}; Frame.VisionEpoch = 2; Frame.Observations = std::span{&Visual, 1};
	REQUIRE(Intake.Update(Frame, Kernel) == EBeliefStatus::Ok && Intake.HasPending());
	Visual.Position->MeanM.X = std::numeric_limits<double>::quiet_NaN(); Frame.NowUs = 35; Frame.VisionEpoch = 3;
	REQUIRE(Intake.Update(Frame, Kernel) == EBeliefStatus::InvalidEvidence && Intake.GetSeeds().NextVisionOrdinal == 20 && Intake.HasPending());
	Frame.VisionEpoch = 2;
	Release = {Cue.Key, 35}; Frame.NowUs = 40; Frame.Released = std::span{&Release, 1}; Frame.Observations = {};
	REQUIRE(Intake.Update(Frame, Kernel) == EBeliefStatus::Ok && Intake.CancelHearing(Cue.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered);
	REQUIRE(Kernel.ResetForAudience(2) == EBeliefStatus::Ok && Kernel.GetTracks().empty() && Kernel.FindTrack(Handle) == nullptr);
	Binding = {2, 2, 2, 3};
	REQUIRE(Intake.ResetForAudience(Binding) == EBeliefStatus::Ok && !Intake.HasPending() && Intake.GetSeeds().NextVisionOrdinal == 20 && Intake.CaptureHearing(Hearing(4, 10)) == EBeliefIntakeCaptureStatus::Rejected);
	FBeliefEvidence Old{2, {2, 2, 100}, 40, 50, EBeliefEvidenceKind::Hearing, *Cue.Localization, .8};
	REQUIRE(Kernel.Update({50, std::span{&Old, 1}}) == EBeliefStatus::Ok && Kernel.GetTracks().empty());
	Old.SampleUs = 51; Old.DeliveryUs = 52; Old.Key.Sequence = 101;
	REQUIRE(Kernel.Update({52, std::span{&Old, 1}}) == EBeliefStatus::Ok && Kernel.GetTracks().size() == 1 && Kernel.GetTracks()[0].Handle.Generation > Handle.Generation);
	REQUIRE(Nexus::AITransport::Tests::AllocationProbe::Calibrate());
	const auto WarmAttempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts(); bool Valid = true;
	Nexus::AITransport::Tests::AllocationProbe::Begin();
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		Frame = {}; Frame.NowUs = 60 + Index;
		if (Kernel.ResetForAudience(2) != EBeliefStatus::Ok || Intake.ResetForAudience(Binding) != EBeliefStatus::Ok || Intake.Update(Frame, Kernel) != EBeliefStatus::Ok) { Valid = false; break; }
	}
	const auto Allocations = Nexus::AITransport::Tests::AllocationProbe::End();
	REQUIRE(Valid && Allocations == 0 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == WarmAttempts);
	FBeliefs LimitedKernel; FBeliefSettings KernelSettings; KernelSettings.MaxEvidencePerUpdate = 1;
	FBeliefIntake Retry; FBeliefIntakeSettings RetrySettings; RetrySettings.MaxHearingCues = 2;
	REQUIRE(LimitedKernel.Prepare(1, KernelSettings) == EBeliefStatus::Ok && Retry.Prepare({1, 1, 1, 0}, RetrySettings) == EBeliefStatus::Ok);
	const auto First = Hearing(1), Second = Hearing(2);
	REQUIRE(Retry.CaptureHearing(First) == EBeliefIntakeCaptureStatus::Captured && Retry.CaptureHearing(Second) == EBeliefIntakeCaptureStatus::Captured
		&& Retry.CaptureHearing(Hearing(3)) == EBeliefIntakeCaptureStatus::CapacityExceeded);
	const std::array<FBeliefIntakeRelease, 2> Releases{{{First.Key, 5}, {Second.Key, 5}}};
	FBeliefIntakeFrame RetryFrame; RetryFrame.NowUs = 10; RetryFrame.Released = Releases;
	REQUIRE(Retry.Update(RetryFrame, LimitedKernel) == EBeliefStatus::CapacityExceeded && Retry.HasPending() && LimitedKernel.GetTracks().empty()
		&& Retry.ReadHearingStatus(First.Key) == EBeliefIntakeCaptureStatus::Captured && Retry.ReadHearingStatus(Second.Key) == EBeliefIntakeCaptureStatus::Captured);
	RetryFrame.Released = std::span{Releases}.first(1);
	REQUIRE(Retry.Update(RetryFrame, LimitedKernel) == EBeliefStatus::Ok && Retry.HasPending() && LimitedKernel.GetCounters().EvidenceRows == 1
		&& Retry.CancelHearing(First.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered
		&& Retry.ReadHearingStatus(First.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered && Retry.ReadHearingStatus(Second.Key) == EBeliefIntakeCaptureStatus::Captured);
	RetryFrame.Released = std::span{Releases}.last(1); RetryFrame.NowUs = 11;
	REQUIRE(Retry.Update(RetryFrame, LimitedKernel) == EBeliefStatus::Ok && !Retry.HasPending() && LimitedKernel.GetCounters().EvidenceRows == 1
		&& LimitedKernel.GetCounters().DuplicateRows == 0 && LimitedKernel.GetCounters().DedupHighWater == 2);
	RetryFrame.Released = {}; RetryFrame.NowUs = 12;
	REQUIRE(Retry.Update(RetryFrame, LimitedKernel) == EBeliefStatus::Ok && LimitedKernel.GetCounters().EvidenceRows == 0);
	FBeliefIntake Promote; FBeliefs PromotionKernel;
	REQUIRE(Promote.Prepare({3, 3, 3, 1}, {}) == EBeliefStatus::Ok && PromotionKernel.Prepare(3, {}) == EBeliefStatus::Ok);
	FBeliefIntakeVisual Promotion{3, {1, 1}, 1, 1000, EBeliefEvidenceKind::Glimpse, FBeliefPosition{{8, 0, 0}, 3}, .25, true};
	FBeliefIntakeFrame PromotionFrame; PromotionFrame.NowUs = 10; PromotionFrame.VisionEpoch = 1; PromotionFrame.Observations = std::span{&Promotion, 1};
	REQUIRE(Promote.Update(PromotionFrame, PromotionKernel) == EBeliefStatus::Ok);
	Promotion.Kind = EBeliefEvidenceKind::Identified; Promotion.Position->SigmaM = .5; Promotion.Confidence = .85; PromotionFrame.NowUs = 11;
	REQUIRE(Promote.Update(PromotionFrame, PromotionKernel) == EBeliefStatus::Ok && Promote.GetSeeds().NextVisionOrdinal == 3);
	FBeliefIntake Partial; FBeliefs PartialKernel; auto BatchOne = Settings; BatchOne.MaxEvidencePerUpdate = 1;
	REQUIRE(Partial.Prepare({1, 1, 1, 0}, BatchOne) == EBeliefStatus::Ok && PartialKernel.Prepare(1, {}) == EBeliefStatus::Ok
		&& Partial.CaptureHearing(First) == EBeliefIntakeCaptureStatus::Captured && Partial.CaptureHearing(Second) == EBeliefIntakeCaptureStatus::Captured);
	RetryFrame.NowUs = 10; RetryFrame.Released = Releases;
	REQUIRE(Partial.Update(RetryFrame, PartialKernel) == EBeliefStatus::Ok && PartialKernel.GetCounters().EvidenceRows == 1
		&& Partial.ReadHearingStatus(First.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered && Partial.ReadHearingStatus(Second.Key) == EBeliefIntakeCaptureStatus::Captured);
	RetryFrame.NowUs = 11; RetryFrame.Released = {};
	REQUIRE(Partial.Update(RetryFrame, PartialKernel) == EBeliefStatus::Ok && PartialKernel.GetCounters().EvidenceRows == 1
		&& PartialKernel.GetCounters().DuplicateRows == 0 && Partial.ReadHearingStatus(Second.Key) == EBeliefIntakeCaptureStatus::AlreadyDelivered);
	RetryFrame.NowUs = 12;
	REQUIRE(Partial.Update(RetryFrame, PartialKernel) == EBeliefStatus::Ok && PartialKernel.GetCounters().EvidenceRows == 0);
	FBeliefIntake Delayed; FBeliefs DelayedKernel;
	REQUIRE(Delayed.Prepare({4, 4, 4, 1}, {}) == EBeliefStatus::Ok && DelayedKernel.Prepare(4, {}) == EBeliefStatus::Ok);
	FBeliefIntakeVisual DelayedVisual{4, {1, 1}, 1, 1'000'000, EBeliefEvidenceKind::Identified, FBeliefPosition{{8, 0, 0}, .5}, .85, true};
	FBeliefIntakeFrame DelayedFrame; DelayedFrame.NowUs = 500'001; DelayedFrame.VisionEpoch = 1; DelayedFrame.Observations = std::span{&DelayedVisual, 1};
	REQUIRE(Delayed.Update(DelayedFrame, DelayedKernel) == EBeliefStatus::Ok && DelayedKernel.GetTracks().size() == 1
		&& DelayedKernel.GetTracks()[0].LatestSampleUs == 1 && DelayedKernel.GetTracks()[0].State == EBeliefTrackState::Recent);
	std::printf("intake bytes=%zu cold allocations=%zu hot=%zu\n", Capacity.ReservedBytes, Capacity.AllocationCount, Allocations);
	return 0;
}
