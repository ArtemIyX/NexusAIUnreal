#include "Beliefs/Beliefs.h"

#include "AttentionAllocationProbe.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefUpdate.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

namespace Nexus::Beliefs::Tests
{
class FBeliefsPoolTest final
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	static constexpr FBeliefAudienceId Audience = 12;
	static constexpr FBeliefTimeUs LatenessUs = 100;
	static constexpr FBeliefTimeUs FreshVisionUs = 50;
	static constexpr std::size_t MaxInjectedAllocations = 32;

	[[nodiscard]] static bool VerifyCapacity() noexcept;
	[[nodiscard]] static bool VerifyPreparation() noexcept;
	[[nodiscard]] static bool VerifyUpdates() noexcept;
	[[nodiscard]] static bool VerifyCanonicalZero() noexcept;
	[[nodiscard]] static bool Require(bool bIsTrue, const char* Message) noexcept;
	[[nodiscard]] static FBeliefSettings MakeSettings() noexcept;
	[[nodiscard]] static FBeliefEvidence MakeReport(FBeliefTimeUs Time, double X) noexcept;
	[[nodiscard]] static EBeliefStatus Submit(FBeliefs& Runtime, const FBeliefEvidence& Row) noexcept;
};

bool FBeliefsPoolTest::Require(const bool bIsTrue, const char* const Message) noexcept
{
	if (!bIsTrue)
	{
		std::cerr << Message << '\n';
	}
	return bIsTrue;
}

FBeliefSettings FBeliefsPoolTest::MakeSettings() noexcept
{
	FBeliefSettings Settings;
	Settings.MaxTracks = 1;
	Settings.MaxEvidencePerUpdate = 3;
	Settings.MaxRetainedEvidence = 3;
	Settings.MaxTransitions = 1;
	Settings.MaxLatenessUs = LatenessUs;
	Settings.FreshVisionUs = FreshVisionUs;
	return Settings;
}

FBeliefEvidence FBeliefsPoolTest::MakeReport(const FBeliefTimeUs Time, const double X) noexcept
{
	return {Audience, {1, 1, Time}, Time, Time, EBeliefEvidenceKind::Report, FBeliefPosition{{X, 0.0, 0.0}, 1.0}};
}

EBeliefStatus FBeliefsPoolTest::Submit(FBeliefs& Runtime, const FBeliefEvidence& Row) noexcept
{
	return Runtime.Update({Row.DeliveryUs, {&Row, 1}});
}

bool FBeliefsPoolTest::VerifyCapacity() noexcept
{
	FBeliefs Runtime;
	const FBeliefSettings Settings = MakeSettings();
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Submit(Runtime, MakeReport(1, 0.0)) != EBeliefStatus::Ok)
	{
		return false;
	}
	const FBeliefTrackHandle Initial = Runtime.GetTracks().front().Handle;
	if (Submit(Runtime, MakeReport(2, 50.0)) != EBeliefStatus::Ok || Runtime.FindTrack(Initial) != nullptr
		|| Runtime.GetCounters().TransitionDrops != 1 || Runtime.GetTransitions().size() != 1)
	{
		return false;
	}

	const FBeliefTrack* const Published = Runtime.GetTracks().data();
	const FBeliefTransition* const Transitions = Runtime.GetTransitions().data();
	const std::array<FBeliefEvidence, 2> Overflow{MakeReport(3, 100.0), MakeReport(4, 150.0)};
	if (!Require(Runtime.Update({4, Overflow}) == EBeliefStatus::CapacityExceeded
					 && Runtime.GetTracks().data() == Published && Runtime.GetTransitions().data() == Transitions
					 && Runtime.GetTracks().front().Position.MeanM.X == 50.0,
			"Exhausting admissible history must preserve prior views and tracks"))
	{
		return false;
	}
	FBeliefEvidence WrongAudience = MakeReport(3, 100.0);
	++WrongAudience.Audience;
	return Require(Submit(Runtime, WrongAudience) == EBeliefStatus::InvalidEvidence
					   && Runtime.GetTracks().data() == Published
					   && Submit(Runtime, Overflow.front()) == EBeliefStatus::Ok
					   && Runtime.Update({2, {}}) == EBeliefStatus::ClockRewind,
		"Invalid audience and failed update must preserve the clock and pending capacity");
}

bool FBeliefsPoolTest::VerifyPreparation() noexcept
{
	FBeliefs Runtime;
	const FBeliefSettings Settings = MakeSettings();
	FBeliefSettings Next = Settings;
	std::size_t Bytes = 1;
	Next.MaxPreparedBytes = 1;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (FBeliefs::MeasurePreparation(Next, Bytes) != EBeliefStatus::CapacityExceeded || Bytes != 1
		|| Runtime.Prepare(Audience, Next) != EBeliefStatus::CapacityExceeded
		|| RuntimeSupport::FFallibleAllocation::AllocationAttempts() != Before)
	{
		return false;
	}
	Next = Settings;
	Next.MaxTracks = (std::numeric_limits<std::size_t>::max)();
	if (Runtime.Prepare(Audience, Next) != EBeliefStatus::InvalidSettings
		|| RuntimeSupport::FFallibleAllocation::AllocationAttempts() != Before
		|| Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok
		|| Submit(Runtime, MakeReport(1, 0.0)) != EBeliefStatus::Ok)
	{
		return false;
	}

	const FBeliefTrack* const Previous = Runtime.GetTracks().data();
	const FBeliefTrackHandle Old = Previous->Handle;
	Next = Settings;
	++Next.MaxTracks;
	for (std::size_t FailAt = 0; FailAt < MaxInjectedAllocations; ++FailAt)
	{
		const RuntimeSupport::FAllocationFailureScope Failure(FailAt);
		const EBeliefStatus Status = Runtime.Prepare(Audience, Next);
		if (Status == EBeliefStatus::Ok)
		{
			return Require(
				FailAt > 0 && Runtime.FindTrack(Old) == nullptr
					&& Submit(Runtime, MakeReport(1, 0.0)) == EBeliefStatus::Ok && Runtime.GetTracks().empty()
					&& Submit(Runtime, MakeReport(2, 50.0)) == EBeliefStatus::Ok && Runtime.FindTrack(Old) == nullptr,
				"Reprepare must invalidate old handles and reject pre-replacement samples");
		}
		if (Status != EBeliefStatus::AllocationFailure || Runtime.GetTracks().data() != Previous
			|| Runtime.FindTrack(Old) == nullptr)
		{
			return false;
		}
	}
	return false;
}

bool FBeliefsPoolTest::VerifyUpdates() noexcept
{
	using Nexus::Attention::Tests::FAttentionAllocationProbe;
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, MakeSettings()) != EBeliefStatus::Ok || !FAttentionAllocationProbe::Calibrate())
	{
		return false;
	}
	const std::size_t RegularBefore = FAttentionAllocationProbe::GetCount();
	const std::size_t FallibleBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	constexpr FBeliefTimeUs StepUs = LatenessUs + 1;
	constexpr std::size_t Updates = 128;
	for (std::size_t Index = 1; Index <= Updates; ++Index)
	{
		const FBeliefEvidence Report = MakeReport(Index * StepUs, static_cast<double>(Index) * 50.0);
		const std::array<FBeliefEvidence, 2> Duplicates{Report, Report};
		if (Runtime.Update({Report.DeliveryUs, Duplicates}) != EBeliefStatus::Ok
			|| Runtime.GetCounters().DuplicateRows != 1 || Runtime.GetTracks().size() != 1)
		{
			return false;
		}
	}
	return Require(Runtime.GetCounters().TrackHighWater == 1 && Runtime.GetCounters().DedupHighWater == 1
					   && RegularBefore == FAttentionAllocationProbe::GetCount()
					   && FallibleBefore == RuntimeSupport::FFallibleAllocation::AllocationAttempts(),
		"Repeated saturated updates must allocate zero bytes and suppress the repeated sample");
}

bool FBeliefsPoolTest::VerifyCanonicalZero() noexcept
{
	const FBeliefEvidence Negative = MakeReport(1, -0.0);
	const FBeliefEvidence Positive = MakeReport(1, 0.0);
	const std::array<FBeliefEvidence, 2> Forward{Negative, Positive};
	const std::array<FBeliefEvidence, 2> Reverse{Positive, Negative};
	FBeliefs First;
	FBeliefs Second;
	return First.Prepare(Audience, MakeSettings()) == EBeliefStatus::Ok
		&& Second.Prepare(Audience, MakeSettings()) == EBeliefStatus::Ok
		&& First.Update({1, Forward}) == EBeliefStatus::Ok && Second.Update({1, Reverse}) == EBeliefStatus::Ok
		&& !std::signbit(First.GetTracks().front().Position.MeanM.X)
		&& !std::signbit(Second.GetTracks().front().Position.MeanM.X) && First.GetCounters().DuplicateRows == 1
		&& Second.GetCounters().DuplicateRows == 1;
}

bool FBeliefsPoolTest::Run() noexcept
{
	return Require(VerifyCapacity(), "Beliefs pool capacity or generation check failed")
		&& Require(VerifyPreparation(), "Beliefs preparation rollback check failed")
		&& Require(VerifyUpdates(), "Beliefs steady state check failed")
		&& Require(VerifyCanonicalZero(), "Equivalent zero coordinates must replay identically across input order");
}
}

int main()
{
	return Nexus::Beliefs::Tests::FBeliefsPoolTest::Run() ? 0 : 1;
}
