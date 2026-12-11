#include "Beliefs/Beliefs.h"

#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefUpdate.h"

#include <array>
#include <cmath>
#include <iostream>

namespace Nexus::Beliefs::Tests
{
class FBeliefsGaussianTest final
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	static constexpr FBeliefAudienceId Audience = 10;
	static constexpr FBeliefTimeUs SecondUs = 1'000'000;
	static constexpr FBeliefTimeUs FreshUs = 100'000;
	static constexpr FBeliefIdentityCue RecognizedPerson = 17;

	[[nodiscard]] static bool VerifyLifecycle() noexcept;
	[[nodiscard]] static bool VerifyDelayedBoundary() noexcept;
	[[nodiscard]] static bool VerifyPromotion() noexcept;
	[[nodiscard]] static bool VerifyVisualSampleIntegrity() noexcept;
	[[nodiscard]] static bool VerifySimultaneousAndAmbiguous() noexcept;
	[[nodiscard]] static bool VerifyRecognizedMerge() noexcept;
	[[nodiscard]] static bool VerifyHearing() noexcept;
	[[nodiscard]] static bool VerifyIndexedBatch() noexcept;
	[[nodiscard]] static bool Require(bool bIsTrue, const char* Message) noexcept;
	[[nodiscard]] static FBeliefEvidence Sight(
		FBeliefTimeUs AtUs, std::uint64_t Sequence, std::uint64_t Observation, double X) noexcept;
	[[nodiscard]] static bool Deliver(FBeliefs& Runtime, const FBeliefEvidence& Evidence) noexcept;
};

FBeliefEvidence FBeliefsGaussianTest::Sight(
	const FBeliefTimeUs AtUs, const std::uint64_t Sequence, const std::uint64_t Observation, const double X) noexcept
{
	FBeliefEvidence Evidence{
		Audience, {1, 1, Sequence}, AtUs, AtUs, EBeliefEvidenceKind::Identified, FBeliefPosition{{X, 0.0, 0.0}, 0.25}};
	Evidence.VisualSample = {Observation, Sequence};
	return Evidence;
}

bool FBeliefsGaussianTest::Deliver(FBeliefs& Runtime, const FBeliefEvidence& Evidence) noexcept
{
	return Runtime.Update({Evidence.DeliveryUs, {&Evidence, 1}}) == EBeliefStatus::Ok;
}

bool FBeliefsGaussianTest::VerifyLifecycle() noexcept
{
	FBeliefSettings Settings;
	Settings.FreshVisionUs = FreshUs;
	Settings.Filter.LostAfterUs = SecondUs;
	Settings.Filter.StaleAfterUs = 3 * SecondUs;
	Settings.Filter.RetireAfterUs = 4 * SecondUs;
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok || !Deliver(Runtime, Sight(0, 1, 1, 0.0)))
	{
		return false;
	}
	const FBeliefTrackHandle Handle = Runtime.GetTracks().front().Handle;
	constexpr FBeliefTimeUs MotionUs = SecondUs / 2;
	if (!Deliver(Runtime, Sight(MotionUs, 2, 1, 1.0)))
	{
		return false;
	}
	const FBeliefTrack* Track = Runtime.FindTrack(Handle);
	if (Track == nullptr || Track->State != EBeliefTrackState::Visible || Track->VelocityMps.X <= 0.0
		|| Track->VelocityMps.X > Settings.Filter.MaxSpeedMps)
	{
		return false;
	}
	FBeliefEvidence Delayed = Sight(MotionUs - FreshUs, 3, 1, 0.9);
	Delayed.DeliveryUs = MotionUs + 2 * FreshUs;
	if (!Deliver(Runtime, Delayed) || Runtime.GetTracks().size() != 1)
	{
		return false;
	}
	Track = Runtime.FindTrack(Handle);
	if (Track == nullptr || Track->State != EBeliefTrackState::Recent || Track->LatestSampleUs != MotionUs
		|| !std::isfinite(Track->Position.SigmaM) || Runtime.Update({MotionUs + SecondUs, {}}) != EBeliefStatus::Ok)
	{
		return false;
	}
	Track = Runtime.FindTrack(Handle);
	if (Track == nullptr || Track->State != EBeliefTrackState::Lost
		|| !Deliver(Runtime, Sight(MotionUs + SecondUs + FreshUs, 4, 1, 2.5)))
	{
		return false;
	}
	Track = Runtime.FindTrack(Handle);
	if (Track == nullptr || Track->State != EBeliefTrackState::Visible || Runtime.GetTracks().size() != 1)
	{
		return false;
	}
	const FBeliefTimeUs LastUs = Track->LatestSampleUs;
	return Runtime.Update({LastUs + Settings.Filter.StaleAfterUs, {}}) == EBeliefStatus::Ok
		&& Runtime.GetTracks().front().State == EBeliefTrackState::Stale
		&& Runtime.Update({LastUs + Settings.Filter.RetireAfterUs, {}}) == EBeliefStatus::Ok
		&& Runtime.GetTracks().empty() && Runtime.FindTrack(Handle) == nullptr;
}

bool FBeliefsGaussianTest::VerifyDelayedBoundary() noexcept
{
	FBeliefSettings Settings;
	Settings.FreshVisionUs = FreshUs;
	Settings.Filter.LostAfterUs = 4 * FreshUs;
	constexpr FBeliefTimeUs SampleUs = 10;
	const FBeliefTimeUs Now = SampleUs + Settings.Filter.LostAfterUs;
	const FBeliefEvidence Report{
		Audience, {2, 1, 1}, SampleUs, Now, EBeliefEvidenceKind::Report, FBeliefPosition{{2.0, 0.0, 0.0}, 1.0}};
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok || !Deliver(Runtime, Report)
		|| Runtime.GetTracks().front().State != EBeliefTrackState::Lost || Runtime.GetTransitions().size() != 2)
	{
		return false;
	}
	if (Runtime.Update({Now, {}}) != EBeliefStatus::Ok || !Runtime.GetTransitions().empty())
	{
		return false;
	}
	FBeliefEvidence Fresh = Sight(Now, 1, 1, 2.0);
	Fresh.Estimate = FBeliefPosition{{2.0, 0.0, 0.0}, 2.0 * Settings.Filter.LostSigmaM};
	return Deliver(Runtime, Fresh) && Runtime.GetTracks().front().State == EBeliefTrackState::Visible;
}

bool FBeliefsGaussianTest::VerifyPromotion() noexcept
{
	FBeliefs Runtime;
	FBeliefEvidence First = Sight(10, 1, 1, 2.0);
	First.Kind = EBeliefEvidenceKind::Glimpse;
	if (Runtime.Prepare(Audience, {}) != EBeliefStatus::Ok || !Deliver(Runtime, First))
	{
		return false;
	}
	const FBeliefTrack Initial = Runtime.GetTracks().front();
	FBeliefEvidence Promoted = First;
	Promoted.Kind = EBeliefEvidenceKind::Recognized;
	Promoted.Key.Sequence = 2;
	Promoted.AuthorizedIdentity = RecognizedPerson;
	return Initial.State == EBeliefTrackState::Recent && Deliver(Runtime, Promoted) && Runtime.GetTracks().size() == 1
		&& Runtime.GetTracks().front().Handle == Initial.Handle
		&& Runtime.GetTracks().front().State == EBeliefTrackState::Visible
		&& Runtime.GetTracks().front().Identity == RecognizedPerson
		&& Runtime.GetTracks().front().Position == Initial.Position;
}

bool FBeliefsGaussianTest::VerifyVisualSampleIntegrity() noexcept
{
	FBeliefs Runtime;
	const FBeliefEvidence Sample = Sight(10, 1, 1, 2.0);
	if (Runtime.Prepare(Audience, {}) != EBeliefStatus::Ok || !Deliver(Runtime, Sample))
	{
		return false;
	}
	const FBeliefTrack* const Published = Runtime.GetTracks().data();
	FBeliefEvidence Altered = Sample;
	Altered.Key.Sequence = 2;
	Altered.SampleUs = 20;
	Altered.DeliveryUs = 20;
	if (Runtime.Update({20, {&Altered, 1}}) != EBeliefStatus::InvalidEvidence
		|| Runtime.GetTracks().data() != Published)
	{
		return false;
	}
	Altered.SampleUs = Sample.SampleUs;
	Altered.Estimate = FBeliefPosition{{3.0, 0.0, 0.0}, 0.25};
	return Runtime.Update({20, {&Altered, 1}}) == EBeliefStatus::InvalidEvidence
		&& Runtime.GetTracks().data() == Published && Runtime.GetTracks().front().Position.MeanM.X == 2.0
		&& Runtime.Update({10, {}}) == EBeliefStatus::Ok;
}

bool FBeliefsGaussianTest::VerifySimultaneousAndAmbiguous() noexcept
{
	FBeliefs Runtime;
	const std::array<FBeliefEvidence, 2> Crossing{Sight(0, 2, 2, 0.3), Sight(0, 1, 1, -0.3)};
	constexpr FBeliefTimeUs ReportUs = 200;
	const FBeliefEvidence Uncertain{
		Audience, {2, 1, 0}, ReportUs, ReportUs, EBeliefEvidenceKind::Report, FBeliefPosition{{0.0, 0.0, 0.0}, 0.8}};
	if (Runtime.Prepare(Audience, {}) != EBeliefStatus::Ok || Runtime.Update({0, Crossing}) != EBeliefStatus::Ok
		|| Runtime.GetTracks().size() != 2 || !Deliver(Runtime, Uncertain))
	{
		return false;
	}
	const std::span<const FBeliefTrack> Tracks = Runtime.GetTracks();
	return Tracks.size() == 3 && Tracks[0].LatestSource.Sequence == 1 && Tracks[1].LatestSource.Sequence == 2
		&& Tracks[2].Identity == 0 && Tracks[2].Provenance == EBeliefProvenance::Report;
}

bool FBeliefsGaussianTest::VerifyRecognizedMerge() noexcept
{
	FBeliefs Runtime;
	FBeliefEvidence First = Sight(0, 1, 1, 0.0);
	FBeliefEvidence Second = Sight(0, 2, 2, 1.0);
	First.Kind = EBeliefEvidenceKind::Recognized;
	Second.Kind = EBeliefEvidenceKind::Recognized;
	First.AuthorizedIdentity = RecognizedPerson;
	Second.AuthorizedIdentity = RecognizedPerson;
	const std::array<FBeliefEvidence, 2> Simultaneous{First, Second};
	if (Runtime.Prepare(Audience, {}) != EBeliefStatus::Ok || Runtime.Update({0, Simultaneous}) != EBeliefStatus::Ok
		|| Runtime.GetTracks().size() != 2)
	{
		return false;
	}
	const FBeliefTrackHandle Older = Runtime.GetTracks().front().Handle;
	const FBeliefTrackHandle Newer = Runtime.GetTracks().back().Handle;
	constexpr FBeliefTimeUs NewestUs = 2 * FreshUs;
	First.SampleUs = FreshUs;
	First.DeliveryUs = NewestUs;
	First.Key.Sequence = 3;
	First.VisualSample.RaySequence = 3;
	Second.SampleUs = NewestUs;
	Second.DeliveryUs = NewestUs;
	Second.Key.Sequence = 4;
	Second.VisualSample.RaySequence = 4;
	const std::array<FBeliefEvidence, 2> Compatible{First, Second};
	if (Runtime.Update({NewestUs, Compatible}) != EBeliefStatus::Ok || Runtime.GetTracks().size() != 1
		|| Runtime.FindTrack(Older) != nullptr)
	{
		return false;
	}
	const FBeliefTrack* const Survivor = Runtime.FindTrack(Newer);
	return Survivor != nullptr && Survivor->State == EBeliefTrackState::Visible && Survivor->LatestSampleUs == NewestUs
		&& Survivor->Position.MeanM.X == 1.0
		&& Runtime.GetTransitions().back().Reason == EBeliefTransitionReason::Merged;
}

bool FBeliefsGaussianTest::VerifyHearing() noexcept
{
	FBeliefs Runtime;
	FBeliefEvidence Noise{Audience, {2, 1, 0}, 0, 2 * FreshUs, EBeliefEvidenceKind::Hearing,
		FBeliefWedge{{2.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 0.3, 5.0, 15.0}, 0.65};
	if (Runtime.Prepare(Audience, {}) != EBeliefStatus::Ok || !Deliver(Runtime, Noise))
	{
		return false;
	}
	const FBeliefTrack& Track = Runtime.GetTracks().front();
	Noise.AuthorizedIdentity = RecognizedPerson;
	return Track.Identity == 0 && Track.State == EBeliefTrackState::Recent && Track.Position.SigmaM >= 5.0
		&& Track.Provenance == EBeliefProvenance::Hearing
		&& Runtime.Update({Noise.DeliveryUs, {&Noise, 1}}) == EBeliefStatus::InvalidEvidence;
}

bool FBeliefsGaussianTest::Require(const bool bIsTrue, const char* const Message) noexcept
{
	if (!bIsTrue)
	{
		std::cerr << Message << '\n';
	}
	return bIsTrue;
}

bool FBeliefsGaussianTest::VerifyIndexedBatch() noexcept
{
	constexpr std::size_t Listeners = 16;
	constexpr double SpacingM = 40.0;
	std::array<FBeliefEvidence, Listeners> Batch{};
	FBeliefSettings Settings;
	Settings.MaxTracks = Listeners;
	FBeliefs Indexed;
	FBeliefs Linear;
	if (Indexed.Prepare(Audience, Settings) != EBeliefStatus::Ok)
	{
		return false;
	}
	constexpr std::size_t AboveGridCapacity = 65;
	Settings.MaxTracks = AboveGridCapacity;
	if (Linear.Prepare(Audience, Settings) != EBeliefStatus::Ok)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Batch.size(); ++Index)
	{
		Batch[Index] = Sight(0, Index + 1, Index + 1, SpacingM * static_cast<double>(Index));
	}
	if (Indexed.Update({0, Batch}) != EBeliefStatus::Ok || Linear.Update({0, Batch}) != EBeliefStatus::Ok)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Batch.size(); ++Index)
	{
		Batch[Index] = Sight(FreshUs, Index + 1 + Batch.size(), Index + 1, SpacingM * static_cast<double>(Index) + 0.1);
	}
	if (Indexed.Update({FreshUs, Batch}) != EBeliefStatus::Ok || Linear.Update({FreshUs, Batch}) != EBeliefStatus::Ok
		|| Indexed.GetTracks().size() != Batch.size() || Linear.GetTracks().size() != Batch.size()
		|| Indexed.GetCounters().AssociationCandidates >= Linear.GetCounters().AssociationCandidates)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Batch.size(); ++Index)
	{
		const FBeliefTrack& A = Indexed.GetTracks()[Index];
		const FBeliefTrack& B = Linear.GetTracks()[Index];
		if (A.Handle != B.Handle || A.Position != B.Position || A.LatestSource != B.LatestSource)
		{
			return false;
		}
	}
	FBeliefEvidence Conflict = Batch.front();
	Conflict.Key.Sequence += Batch.size();
	std::get<FBeliefPosition>(Conflict.Estimate).MeanM.X += 1.0;
	Batch.fill(Conflict);
	const FBeliefTrack* const Previous = Indexed.GetTracks().data();
	return Indexed.Update({FreshUs, Batch}) == EBeliefStatus::InvalidEvidence && Indexed.GetTracks().data() == Previous;
}

bool FBeliefsGaussianTest::Run() noexcept
{
	return Require(VerifyLifecycle(), "Gaussian tracking and delayed lifecycle")
		&& Require(VerifyDelayedBoundary(), "Delayed evidence must cross lifecycle boundaries on admission")
		&& Require(VerifyPromotion(), "Promotion must not repeat fusion")
		&& Require(VerifyVisualSampleIntegrity(), "Raw visual sample geometry and time must remain immutable")
		&& Require(VerifySimultaneousAndAmbiguous(), "Simultaneous vision and ambiguous reports")
		&& Require(VerifyRecognizedMerge(), "Recognized merge must retire its old handle")
		&& Require(VerifyHearing(), "Hearing must retain uncertainty and anonymity")
		&& Require(
			VerifyIndexedBatch(), "Spatial pruning preserves association and indexed raw-key conflicts roll back");
}
}

int main()
{
	return Nexus::Beliefs::Tests::FBeliefsGaussianTest::Run() ? 0 : 1;
}
