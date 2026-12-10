#include "AttentionFixture.h"

#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Attention/Data/Structs/AttentionDiagnostic.h"
#include "Attention/Data/Structs/AttentionReflex.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "State/AttentionDelayQueue.h"

#include <array>
#include <limits>
#include <vector>

namespace Nexus::Attention::Tests
{
class FAttentionDelayTest
{
public:
	[[nodiscard]] static bool Run();

private:
	[[nodiscard]] static bool TestRelease();
	[[nodiscard]] static bool TestSaturation();
	[[nodiscard]] static bool TestStartlePriority();
	[[nodiscard]] static bool TestStartleInbox();
	[[nodiscard]] static bool TestLateAndOverflow();
	[[nodiscard]] static bool TestIndexedLane();
};

bool FAttentionDelayTest::TestRelease()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener))
	{
		return false;
	}
	const std::array<FAttentionCue, 2> Cues{F::Cue(2), F::Cue(1)};
	const FAttentionResult Submitted = Listener.Submit({F::Snapshot(0), Cues});
	std::array<FAttentionReflex, 2> Reflex{};
	std::array<FAttentionCognitive, 2> Cognitive{};
	const FAttentionResult Early = Listener.Release({F::Binding, F::ReflexUs - 1, true, true, Reflex, Cognitive});
	const std::uint64_t Before = Listener.GetStateDigest();
	const FAttentionResult Short = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, {}});
	if (!F::Check(Submitted.Status == EAttentionStatus::Ok && Early.Status == EAttentionStatus::Ok
					  && Early.Reflex.Released == 0 && Early.Reflex.Deferred == 2 && Early.Cognitive.Deferred == 2
					  && Short.Status == EAttentionStatus::OutputCapacity && Listener.GetStateDigest() == Before
					  && Reflex[0] == FAttentionReflex{},
			"short cognitive span cannot drain reflexes or advance clock"))
	{
		return false;
	}
	const FAttentionResult ReflexDue = Listener.Release({F::Binding, F::ReflexUs, true, true, Reflex, Cognitive});
	const FAttentionResult CogDue = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, Cognitive});
	const FAttentionResult Repeat = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, Cognitive});
	const FAttentionResult Old = Listener.Release({F::Binding, F::CognitiveUs - 1, true, true, Reflex, Cognitive});
	return F::Check(ReflexDue.Reflex.Released == 2 && ReflexDue.Cognitive.Released == 0 && CogDue.Reflex.Released == 0
						&& CogDue.Cognitive.Released == 2 && Reflex[0].Cue.Ordinal == 1 && Reflex[1].Cue.Ordinal == 2
						&& Cognitive[0].Cue.Ordinal == 1 && Cognitive[1].Cue.Ordinal == 2
						&& Reflex[0].ReadyUs == F::ReflexUs && Cognitive[0].ReadyUs == F::CognitiveUs,
			   "releases at exact independent deadlines with stable equal-time ties")
		&& F::Check(Repeat.Status == EAttentionStatus::Ok && Repeat.Cognitive.Released == 0
						&& Old.Status == EAttentionStatus::ClockRegression,
			"repeated release accepted at same tick; regression rejected");
}

bool FAttentionDelayTest::TestSaturation()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener, {F::Binding.Listener, 4, 1, 2}))
	{
		return false;
	}
	std::array<FAttentionCue, 1> First{F::Cue(1)};
	First[0].ExplanationFactor = 0.8;
	First[0].Direction.reset();
	std::array<FAttentionCue, 1> Strong{F::Cue(2)};
	Strong[0].Direction.reset();
	std::array<FAttentionCue, 1> Weak{F::Cue(3)};
	Weak[0].ExplanationFactor = 0.4;
	Weak[0].Direction.reset();

	const FAttentionResult A = Listener.Submit({F::Snapshot(0), First});
	const FAttentionResult B = Listener.Submit({F::Snapshot(1), Strong});
	const FAttentionResult C = Listener.Submit({F::Snapshot(2), Weak});
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 2> Cognitive{};
	const FAttentionResult Release = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, Cognitive});
	return F::Check(A.Status == EAttentionStatus::Ok && B.Reflex.Replaced == 1 && B.Cognitive.Replaced == 0
						&& C.Cognitive.Dropped == 1 && Release.Reflex.Released == 1 && Release.Cognitive.Released == 2
						&& Reflex.front().Cue.Ordinal == 2 && Cognitive[0].Cue.Ordinal == 1
						&& Cognitive[1].Cue.Ordinal == 2,
		"two lanes use independent caps, preserve the stronger cue, and count replacement/drop separately");
}

bool FAttentionDelayTest::TestStartlePriority()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener, {F::Binding.Listener, 4, 1, 1}))
	{
		return false;
	}

	const std::array<FAttentionCue, 1> Ordinary{F::Cue(1)};
	const FAttentionResult First = Listener.Submit({F::Snapshot(0), Ordinary});
	std::array<FAttentionCue, 1> Startle{F::Cue(2)};
	Startle[0].Category = F::StartleId;
	Startle[0].Direction = F::Rear;
	Startle[0].Distance = FAttentionDistance{1.0, 5.0};
	FAttentionSnapshot Focused = F::Snapshot(1);
	Focused.FocusDirection = F::Front;
	Focused.FocusStrength = 1.0;
	Focused.CognitiveLoad = 1.0;
	const FAttentionResult Second = Listener.Submit({Focused, Startle});
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 1> Cognitive{};
	const FAttentionResult Release = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, Cognitive});
	return F::Check(First.Status == EAttentionStatus::Ok && Second.Status == EAttentionStatus::Ok
						&& Second.Reflex.Replaced == 1 && Second.Cognitive.Replaced == 0 && Release.Reflex.Released == 1
						&& Release.Cognitive.Released == 1 && Reflex[0].Cue.Ordinal == 2 && Reflex[0].Salience == 0.9
						&& Reflex[0].bMayInterrupt && Reflex[0].Quadrant == EAttentionQuadrant::Rear
						&& Cognitive[0].Cue.Ordinal == 1,
		"rear startle uses raw priority in the reflex lane without altering the cognitive lane");
}

bool FAttentionDelayTest::TestStartleInbox()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	const std::array<FAttentionCategory, 3> Categories = F::Categories();
	FAttentionProfile Profile = F::Profile(Categories);
	Profile.NearInboxSlots = 1;
	Profile.FarInboxSlots = 1;
	if (!F::Check(Attention.Prepare(Profile) == EAttentionStatus::Ok
					  && Listener.Prepare(Attention, {F::Binding.Listener}).Status == EAttentionStatus::Ok,
			"prepare saturated startle inbox"))
	{
		return false;
	}
	std::array<FAttentionCue, 2> Incoming{F::Cue(1), F::Cue(2)};
	Incoming[0].ExplanationFactor = 0.8;
	Incoming[1].Category = F::StartleId;
	Incoming[1].Direction = F::Rear;
	Incoming[1].Distance = FAttentionDistance{1.0, 5.0};
	FAttentionSnapshot Focused = F::Snapshot(0);
	Focused.FocusDirection = F::Front;
	Focused.FocusStrength = 1.0;
	Focused.CognitiveLoad = 1.0;
	std::array<FAttentionDiagnostic, 2> Diagnostics{};
	const FAttentionResult Submitted = Listener.Submit({Focused, Incoming, Diagnostics});
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 1> Cognitive{};
	const FAttentionResult Released = Listener.Release({F::Binding, F::CognitiveUs, true, true, Reflex, Cognitive});
	return F::Check(Submitted.Status == EAttentionStatus::Ok && Submitted.InboxDropped == 1
						&& Diagnostics[0].Score.Effective > 0.0
						&& Diagnostics[0].Score.Effective < Diagnostics[1].Score.Raw
						&& Diagnostics[1].Score.Effective == 0.0 && Released.Reflex.Released == 1
						&& Released.Cognitive.Released == 0 && Reflex[0].Cue.Ordinal == 2 && Reflex[0].bMayInterrupt,
		"rear startle bypasses focus under shared inbox pressure");
}

bool FAttentionDelayTest::TestLateAndOverflow()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener))
	{
		return false;
	}
	constexpr FAttentionTimeUs LateUs = 1'000'000;
	const std::array<FAttentionCue, 1> Late{F::Cue(1)};
	const FAttentionResult First = Listener.Submit({F::Snapshot(LateUs), Late});
	std::array<FAttentionReflex, 1> Reflex{};
	std::array<FAttentionCognitive, 1> Cognitive{};
	const FAttentionResult Ready = Listener.Release({F::Binding, LateUs, true, true, Reflex, Cognitive});
	if (!F::Check(First.Status == EAttentionStatus::Ok && Ready.Reflex.Released == 1 && Ready.Cognitive.Released == 1
					  && Reflex.front().ArrivalUs == 0 && Cognitive.front().ArrivalUs == 0
					  && Reflex.front().ReadyUs == F::ReflexUs && Cognitive.front().ReadyUs == F::CognitiveUs,
			"late intake preserves physical arrival and is already eligible"))
	{
		return false;
	}
	std::array<FAttentionCue, 1> Overflow{F::Cue(2)};
	constexpr FAttentionTimeUs Last = (std::numeric_limits<FAttentionTimeUs>::max)();
	Overflow[0].ArrivalUs = Last - F::ReflexUs;
	// Reflex deadline is representable, but the peer cognitive deadline overflows.
	std::array<FAttentionDiagnostic, 1> Output{};
	const std::array<FAttentionDiagnostic, 1> Sentinel = Output;
	const std::uint64_t Before = Listener.GetStateDigest();
	const FAttentionResult Failed = Listener.Submit({F::Snapshot(Last), Overflow, Output});
	return F::Check(
		Failed.Status == EAttentionStatus::TimeOverflow && Listener.GetStateDigest() == Before && Output == Sentinel,
		"overflow in one path preserves both queues, state and diagnostics");
}

bool FAttentionDelayTest::TestIndexedLane()
{
	using F = FAttentionFixture;
	using FQueue = FAttentionDelayQueue;
	constexpr std::size_t Capacity = FQueue::MinIndexedCapacity;
	constexpr std::size_t Offers = Capacity * 3U;
	constexpr std::size_t BatchCount = 3;
	constexpr std::size_t RankCount = 17;
	std::vector<FAttentionCognitive> Linear;
	std::vector<FAttentionCognitive> Indexed;
	FQueue::FIndex Scratch;
	Linear.reserve(Capacity);
	Indexed.reserve(Capacity);
	Scratch.reserve(Capacity);

	for (std::size_t Batch = 0; Batch < BatchCount; ++Batch)
	{
		Scratch.clear();
		FAttentionLaneStats Expected;
		FAttentionLaneStats Actual;
		for (std::size_t Offer = 0; Offer < Offers; ++Offer)
		{
			const std::size_t Ordinal = Batch * Offers + Offer;
			const FAttentionCognitive Item{F::Binding.Listener, F::Cue(Ordinal).Key, Batch, Batch + Offer % BatchCount,
				EAttentionBand::Notice, static_cast<double>(Offer % RankCount) / RankCount};
			FQueue::Insert(Linear, Capacity, Item, Expected);
			FQueue::Insert(Indexed, Capacity, Item, Actual, &Scratch);
			if (!F::Check(
					Expected == Actual && Linear == Indexed, "indexed insertion matches linear slot and counters"))
			{
				return false;
			}
		}

		std::array<FAttentionCognitive, Capacity> LinearOutput{};
		std::array<FAttentionCognitive, Capacity> IndexedOutput{};
		const std::size_t Due = FQueue::CountDue(Linear, Batch);
		FQueue::Release(Linear, std::span<FAttentionCognitive>(LinearOutput), Due);
		FQueue::Release(Indexed, std::span<FAttentionCognitive>(IndexedOutput), Due);
		if (!F::Check(Expected.Dropped > 0 && Expected.Replaced > 0 && Due > 0 && Linear == Indexed
						  && LinearOutput == IndexedOutput,
				"indexed lane handles pressure and the next batch rebuilds after release"))
		{
			return false;
		}
	}

	Linear.clear();
	Indexed.clear();
	Scratch.clear();
	FAttentionLaneStats Expected;
	FAttentionLaneStats Actual;
	for (std::size_t Slot = 0; Slot < Capacity; ++Slot)
	{
		const FAttentionCognitive Item{F::Binding.Listener, F::Cue(0).Key, 0, Slot, EAttentionBand::Notice, 0.0};
		FQueue::Insert(Linear, Capacity, Item, Expected);
		FQueue::Insert(Indexed, Capacity, Item, Actual, &Scratch);
	}
	const FAttentionCognitive Stronger{F::Binding.Listener, F::Cue(0).Key, 0, Capacity, EAttentionBand::Notice, 1.0};
	FQueue::Insert(Linear, Capacity, Stronger, Expected);
	FQueue::Insert(Indexed, Capacity, Stronger, Actual, &Scratch);
	return F::Check(Expected == Actual && Indexed == Linear && Indexed.front() == Stronger,
		"equal-priority residents replace the lowest slot first");
}

bool FAttentionDelayTest::Run()
{
	return TestRelease() && TestSaturation() && TestStartlePriority() && TestStartleInbox() && TestLateAndOverflow()
		&& TestIndexedLane();
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionDelayTest::Run() ? 0 : 1;
}
