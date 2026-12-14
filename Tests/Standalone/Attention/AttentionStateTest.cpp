#include "AttentionFixture.h"

#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Attention/Data/Structs/AttentionDiagnostic.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionReflex.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"

#include <algorithm>
#include <array>

namespace Nexus::Attention::Tests
{
class FAttentionStateTest
{
public:
	[[nodiscard]] static bool Run();

private:
	[[nodiscard]] static bool TestSameTick();
	[[nodiscard]] static bool TestRecovery();
	[[nodiscard]] static bool TestAlternatingRecoveryAfterFailure();
	[[nodiscard]] static bool TestInvalidRequests();
	[[nodiscard]] static bool TestRebind();
	[[nodiscard]] static bool TestProfileRevision();
	[[nodiscard]] static bool TestInboxPermutation();
	[[nodiscard]] static bool TestTinyInboxSelection(std::size_t Capacity);
	[[nodiscard]] static bool TestAdmissionOrderFailures();
	[[nodiscard]] static bool TestDirectionalScoring();
};

bool FAttentionStateTest::TestSameTick()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener))
	{
		return false;
	}

	std::array<FAttentionCue, 2> Same{F::Cue(2), F::Cue(1)};
	Same[0].ExplanationFactor = 0.1;
	Same[1].ExplanationFactor = 0.1;
	const FAttentionSnapshot First = F::Snapshot(0);
	std::array<FAttentionDiagnostic, 2> Initial{};
	const FAttentionResult Result = Listener.Submit({First, Same, Initial});
	const std::uint64_t FirstDigest = Listener.GetStateDigest();
	const FAttentionResult Duplicate = Listener.Submit({First, Same});
	if (!F::Check(Result.Status == EAttentionStatus::Ok && Duplicate.Status == EAttentionStatus::DuplicateTick
					  && FirstDigest == Listener.GetStateDigest(),
			"same successful tick cannot double-update"))
	{
		return false;
	}

	std::array<FAttentionCue, 2> Next{F::Cue(3), F::Cue(4)};
	Next[1].Direction = F::Rear;
	std::array<FAttentionDiagnostic, 2> After{};
	const FAttentionResult Later = Listener.Submit({F::Snapshot(1), Next, After});
	return F::Check(Initial[0].Key.Ordinal == 1 && Initial[1].Key.Ordinal == 2 && Initial[0].Score == Initial[1].Score
						&& Initial[0].Score.Band == EAttentionBand::None && Initial[0].Score.NoveltyFactor == 1.0,
			   "both below-notice cues score from the same frozen bucket, in canonical order")
		&& F::Check(Later.Status == EAttentionStatus::Ok && After[0].Score.NoveltyFactor == 0.0
						&& After[1].Score.NoveltyFactor == 1.0,
			"below-notice repetition saturates only its quadrant");
}

bool FAttentionStateTest::TestRecovery()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Long;
	FAttentionListener Short;
	if (!F::Prepare(Attention, Long)
		|| !F::Check(Short.Prepare(Attention, {F::Binding.Listener}).Status == EAttentionStatus::Ok,
			"bind recovery comparison listener"))
	{
		return false;
	}

	const std::array<FAttentionCue, 1> First{F::Cue(1)};
	const std::array<FAttentionCue, 1> Next{F::Cue(2)};
	if (!F::Check(Long.Submit({F::Snapshot(0), First}).Status == EAttentionStatus::Ok
					  && Short.Submit({F::Snapshot(0), First}).Status == EAttentionStatus::Ok,
			"seed habituation"))
	{
		return false;
	}
	constexpr FAttentionTimeUs StepUs = 123'457;
	constexpr std::size_t Steps = 24;
	for (std::size_t Index = 1; Index < Steps; ++Index)
	{
		if (!F::Check(Short.Submit({F::Snapshot(Index * StepUs), {}}).Status == EAttentionStatus::Ok,
				"advance empty short steps"))
		{
			return false;
		}
	}

	const FAttentionSnapshot End = F::Snapshot(Steps * StepUs);
	std::array<FAttentionDiagnostic, 1> LongOutput{};
	std::array<FAttentionDiagnostic, 1> ShortOutput{};
	const FAttentionResult LongResult = Long.Submit({End, Next, LongOutput});
	const FAttentionResult ShortResult = Short.Submit({End, Next, ShortOutput});
	// Independent expected fixed-point value after 2,962,968 us at 45 s recovery.
	constexpr double ExpectedNovelty = 1.0 - 28'453.0 / 65'535.0;
	return F::Check(LongResult.Status == EAttentionStatus::Ok && ShortResult == LongResult && ShortOutput == LongOutput
						&& LongOutput[0].Score.NoveltyFactor == ExpectedNovelty
						&& Short.GetStateDigest() == Long.GetStateDigest(),
		"fractional recovery is partition independent and state digests agree");
}

bool FAttentionStateTest::TestAlternatingRecoveryAfterFailure()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener))
	{
		return false;
	}
	std::array<FAttentionCue, 3> Seed{F::Cue(1), F::Cue(2), F::Cue(3)};
	Seed.back().Direction = F::Rear;
	if (!F::Check(Listener.Submit({F::Snapshot(0), Seed}).Status == EAttentionStatus::Ok,
			"seed two differently habituated quadrants"))
	{
		return false;
	}

	std::array<FAttentionCue, 5> Cues{F::Cue(4), F::Cue(5), F::Cue(6), F::Cue(7), F::Cue(8)};
	Cues[1].Direction = F::Rear;
	Cues[3].Direction = F::Rear;
	const std::uint64_t Before = Listener.GetStateDigest();
	Cues.back().ArrivalUs = 2;
	if (!F::Check(Listener.Submit({F::Snapshot(1), Cues}).Status == EAttentionStatus::InvalidCue
					  && Listener.GetStateDigest() == Before,
			"reject a malformed cue after earlier scoring"))
	{
		return false;
	}

	// After half the configured 45 s recovery, both seeded levels decay by floor(65535 / 2).
	const FAttentionSnapshot Snapshot = F::Snapshot(22'500'000);
	constexpr std::array<FAttentionHabituation, Cues.size()> ExpectedLevels{32'768, 1, 32'768, 1, 32'768};
	std::array<FAttentionDiagnostic, Cues.size()> Scores{};
	if (!F::Check(
			Listener.Submit({Snapshot, Cues, Scores}).Status == EAttentionStatus::Ok, "retry at a later tick succeeds"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Cues.size(); ++Index)
	{
		const FAttentionScore Expected = Attention.Evaluate({Snapshot, Cues[Index], ExpectedLevels[Index]});
		if (!F::Check(Scores[Index].Score == Expected, "alternating cues retain exact pre-tick scores after retry"))
		{
			return false;
		}
	}
	return true;
}

bool FAttentionStateTest::TestInvalidRequests()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener, {F::Binding.Listener, 2, 1, 1}))
	{
		return false;
	}

	const FAttentionSnapshot Initial = F::Snapshot(10);
	std::array<FAttentionDiagnostic, 1> Output{};
	std::array<FAttentionCue, 3> Input{F::Cue(5), F::Cue(5), F::Cue(7)};
	const std::span<const FAttentionCue> Pair = std::span<const FAttentionCue>(Input).first(2);
	const std::uint64_t Before = Listener.GetStateDigest();
	const std::array<FAttentionDiagnostic, 1> Sentinel = Output;
	const FAttentionResult Cap = Listener.Submit({Initial, Input});
	const FAttentionResult Short = Listener.Submit({Initial, Pair, Output});
	const FAttentionResult Duplicate = Listener.Submit({Initial, Pair});
	Input[1] = F::Cue(6);
	Input[1].ArrivalUs = 11;
	const FAttentionResult Future = Listener.Submit({Initial, Pair});
	if (!F::Check(Cap.Status == EAttentionStatus::IngressCapacity && Short.Status == EAttentionStatus::OutputCapacity
					  && Duplicate.Status == EAttentionStatus::DuplicateCue
					  && Future.Status == EAttentionStatus::InvalidCue && Listener.GetStateDigest() == Before
					  && Output == Sentinel,
			"invalid submits leave digest and output untouched"))
	{
		return false;
	}
	const FAttentionResult Retry = Listener.Submit({Initial, Pair.first(1), Output});
	const FAttentionResult Regression = Listener.Submit({F::Snapshot(9), {}});
	return F::Check(Retry.Status == EAttentionStatus::Ok && Output.front().Key.Ordinal == 5
						&& Regression.Status == EAttentionStatus::ClockRegression,
		"failed request can be retried on its original tick");
}

bool FAttentionStateTest::TestRebind()
{
	using F = FAttentionFixture;
	FAttentionListener Listener;
	{
		FAttention Temporary;
		if (!F::Prepare(Temporary, Listener))
		{
			return false;
		}
	}
	const std::array<FAttentionCue, 1> Cues{F::Cue(1)};
	const FAttentionResult Initial = Listener.Submit({F::Snapshot(4), Cues});
	FAttention Next;
	const std::array<FAttentionCategory, 3> Cats = F::Categories();
	FAttentionProfile Profile = F::Profile(Cats);
	Profile.Revision = 2;
	if (!F::Check(Initial.Status == EAttentionStatus::Ok && Next.Prepare(Profile) == EAttentionStatus::Ok,
			"bound profile survives evaluator destruction"))
	{
		return false;
	}

	const FAttentionResult Reset = Listener.Prepare(Next, {{F::Binding.Listener.Id, 2}});
	const std::uint64_t Digest = Listener.GetStateDigest();
	const FAttentionResult Old = Listener.Submit({F::Snapshot(5), Cues});
	const FAttentionResult Regress = Listener.Prepare(Next, {F::Binding.Listener});
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	Snapshot.Binding = {{F::Binding.Listener.Id, 2}, 2};
	std::array<FAttentionDiagnostic, 1> Diagnostic{};
	if (!F::Check(Reset.Status == EAttentionStatus::Ok && Reset.Reflex.ExpiredGeneration == 1
					  && Reset.Cognitive.ExpiredGeneration == 1 && Old.Status == EAttentionStatus::StaleBinding
					  && Regress.Status == EAttentionStatus::StaleBinding && Listener.GetStateDigest() == Digest,
			"respawn expires queued work and a stale binding cannot mutate it"))
	{
		return false;
	}
	return F::Check(Listener.Submit({Snapshot, Cues, Diagnostic}).Status == EAttentionStatus::Ok
						&& Diagnostic.front().Score.NoveltyFactor == 1.0,
		"respawn resets habituation");
}

bool FAttentionStateTest::TestProfileRevision()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener))
	{
		return false;
	}
	constexpr FAttentionTimeUs Tick = 10;
	const std::array<FAttentionCue, 1> Cues{F::Cue(1)};
	if (!F::Check(Listener.Submit({F::Snapshot(Tick), Cues}).Status == EAttentionStatus::Ok, "queue old profile work"))
	{
		return false;
	}

	const std::array<FAttentionCategory, 3> Cats = F::Categories();
	FAttentionProfile Revised = F::Profile(Cats);
	Revised.Revision = 2;
	if (!F::Check(Attention.Prepare(Revised) == EAttentionStatus::Ok, "prepare later profile"))
	{
		return false;
	}
	const FAttentionResult Bind = Listener.Prepare(Attention, {F::Binding.Listener});
	FAttentionSnapshot NewSnapshot = F::Snapshot(Tick);
	NewSnapshot.Binding.ProfileRevision = Revised.Revision;
	const FAttentionResult Duplicate = Listener.Submit({NewSnapshot, Cues});
	--NewSnapshot.SampleUs;
	const FAttentionResult Regression = Listener.Submit({NewSnapshot, Cues});
	NewSnapshot.SampleUs = Tick + 1;
	std::array<FAttentionDiagnostic, 1> Diagnostic{};
	const FAttentionResult Fresh = Listener.Submit({NewSnapshot, Cues, Diagnostic});
	return F::Check(Bind.Status == EAttentionStatus::Ok && Bind.Reflex.ClearedOnRebind == 1
						&& Bind.Cognitive.ClearedOnRebind == 1 && Duplicate.Status == EAttentionStatus::DuplicateTick
						&& Regression.Status == EAttentionStatus::ClockRegression
						&& Fresh.Status == EAttentionStatus::Ok && Diagnostic.front().Score.NoveltyFactor == 1.0,
		"profile rebind clears old queued work and habituation but preserves the live listener timeline");
}

bool FAttentionStateTest::TestInboxPermutation()
{
	using F = FAttentionFixture;
	FAttention Attention;
	const std::array<FAttentionCategory, 3> Cats = F::Categories();
	FAttentionProfile Profile = F::Profile(Cats);
	Profile.NearInboxSlots = 1;
	Profile.FarInboxSlots = 1;
	FAttentionListener Ascending;
	FAttentionListener Descending;
	if (!F::Check(Attention.Prepare(Profile) == EAttentionStatus::Ok
					  && Ascending.Prepare(Attention, {F::Binding.Listener}).Status == EAttentionStatus::Ok
					  && Descending.Prepare(Attention, {F::Binding.Listener}).Status == EAttentionStatus::Ok,
			"prepare single-slot inboxes"))
	{
		return false;
	}
	const FAttentionSnapshot Snapshot = F::Snapshot(0);
	constexpr std::size_t CandidateCount = 8;
	std::array<FAttentionCue, CandidateCount> Early{};
	for (std::size_t Index = 0; Index < Early.size(); ++Index)
	{
		Early[Index] = F::Cue(Index + 1U);
	}
	Early.front().ExplanationFactor = 0.0;
	std::array<FAttentionCue, CandidateCount> Reverse = Early;
	std::reverse(Reverse.begin(), Reverse.end());

	std::array<FAttentionDiagnostic, CandidateCount> AscendingDiagnostic{};
	std::array<FAttentionDiagnostic, CandidateCount> DescendingDiagnostic{};
	std::array<FAttentionCue, CandidateCount> Duplicate = Reverse;
	Duplicate[1] = Duplicate.back();
	const std::uint64_t Before = Descending.GetStateDigest();
	if (!F::Check(
			Descending.Submit({Snapshot, Duplicate, DescendingDiagnostic}).Status == EAttentionStatus::DuplicateCue
				&& Descending.GetStateDigest() == Before && DescendingDiagnostic == AscendingDiagnostic,
			"non-adjacent duplicate keys on unordered input preserve diagnostics and state"))
	{
		return false;
	}
	const FAttentionResult A = Ascending.Submit({Snapshot, Early, AscendingDiagnostic});
	const FAttentionResult B = Descending.Submit({Snapshot, Reverse, DescendingDiagnostic});
	std::array<FAttentionReflex, 1> Left{};
	std::array<FAttentionReflex, 1> Right{};
	const FAttentionResult LeftRelease = Ascending.Release({F::Binding, F::ReflexUs, true, false, Left});
	const FAttentionResult RightRelease = Descending.Release({F::Binding, F::ReflexUs, true, false, Right});
	return F::Check(A.Status == EAttentionStatus::Ok && A == B && A.InboxDropped == CandidateCount - 2
						&& AscendingDiagnostic == DescendingDiagnostic && LeftRelease == RightRelease
						&& LeftRelease.Reflex.Released == 1 && Left == Right && Left.front().Cue.Ordinal == 2
						&& Ascending.GetStateDigest() == Descending.GetStateDigest(),
		"top-K excludes inactive cues and retains lowest eligible tie independently of traversal");
}

bool FAttentionStateTest::TestTinyInboxSelection(const std::size_t Capacity)
{
	using F = FAttentionFixture;
	using EStatus = EAttentionStatus;
	constexpr std::size_t LaneCapacity = 2;
	constexpr std::size_t Eligible = 6;
	FAttention Attention;
	FAttentionListener Listener;
	const std::array<FAttentionCategory, 3> Categories = F::Categories();
	FAttentionProfile Profile = F::Profile(Categories);
	Profile.NearInboxSlots = Capacity;
	Profile.FarInboxSlots = Capacity;
	if (Attention.Prepare(Profile) != EStatus::Ok
		|| Listener.Prepare(Attention, {F::Binding.Listener, Eligible + 1U, LaneCapacity, LaneCapacity}).Status
			   != EStatus::Ok)
	{
		return false;
	}
	// Three max-priority cues, including an exact strength/time tie at keys 3 and 5.
	constexpr std::array<std::uint64_t, Eligible + 1U> Ordinals{8, 5, 6, 3, 4, 2, 7};
	constexpr std::array<double, Ordinals.size()> Explanation{0.8, 1.0, 0.2, 1.0, 0.9, 0.8, 1.0};
	constexpr std::array<FAttentionTimeUs, Ordinals.size()> Arrivals{1, 2, 0, 2, 0, 1, 3};
	std::array<FAttentionCue, Ordinals.size()> Cues{};
	for (std::size_t Index = 0; Index < Cues.size(); ++Index)
	{
		Cues[Index] = F::Cue(Ordinals[Index]);
		Cues[Index].ExplanationFactor = Explanation[Index];
		Cues[Index].ArrivalUs = Arrivals[Index];
		Cues[Index].Direction.reset();
	}

	const FAttentionResult Submitted = Listener.Submit({F::Snapshot(Arrivals.back()), Cues});
	const std::size_t Kept = (std::min)(Capacity, LaneCapacity);
	const std::size_t LaneDrops = Capacity - Kept;
	std::array<FAttentionReflex, LaneCapacity> Reflex{};
	std::array<FAttentionCognitive, LaneCapacity> Cognitive{};
	const FAttentionResult Drained =
		Listener.Release({F::Binding, F::CognitiveUs + Arrivals.back(), true, true, Reflex, Cognitive});
	const bool bHasFirst = Kept == 0 || (Reflex[0].Cue.Ordinal == 3 && Cognitive[0].Cue.Ordinal == 3);
	const bool bHasSecond = Kept < LaneCapacity || (Reflex[1].Cue.Ordinal == 5 && Cognitive[1].Cue.Ordinal == 5);
	return F::Check(Submitted.Status == EStatus::Ok && Submitted.InboxDropped == Eligible - Capacity
						&& Submitted.Reflex.Dropped == LaneDrops && Submitted.Cognitive.Dropped == LaneDrops
						&& Submitted.Reflex.Replaced == 0 && Submitted.Cognitive.Replaced == 0
						&& Drained.Status == EStatus::Ok && Drained.Reflex.Released == Kept
						&& Drained.Cognitive.Released == Kept && bHasFirst && bHasSecond,
		"tiny inbox counts only eligible cues and offers retained ties to lanes in priority order");
}

bool FAttentionStateTest::TestAdmissionOrderFailures()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Ordered;
	FAttentionListener Reordered;
	if (!F::Prepare(Attention, Ordered)
		|| Reordered.Prepare(Attention, {F::Binding.Listener}).Status != EAttentionStatus::Ok)
	{
		return false;
	}

	const FAttentionSnapshot Snapshot = F::Snapshot(0);
	const std::array<FAttentionCue, 4> Canonical{F::Cue(1), F::Cue(2), F::Cue(3), F::Cue(4)};
	std::array<FAttentionDiagnostic, Canonical.size()> Observed{};
	Observed.front().Key.Ordinal = Canonical.back().Key.Ordinal + 1U;
	const std::array<FAttentionDiagnostic, Canonical.size()> Sentinel = Observed;
	const std::uint64_t Before = Reordered.GetStateDigest();
	std::array<FAttentionCue, Canonical.size()> PrefixDuplicate{Canonical[1], Canonical[1], Canonical[0], Canonical[3]};
	std::array<FAttentionCue, Canonical.size()> UnorderedDuplicate{
		Canonical[2], Canonical[0], Canonical[3], Canonical[2]};
	PrefixDuplicate[1].ArrivalUs = Snapshot.SampleUs + 1U;
	UnorderedDuplicate[1].ArrivalUs = Snapshot.SampleUs + 1U;
	if (!F::Check(
			Reordered.Submit({Snapshot, PrefixDuplicate, Observed}).Status == EAttentionStatus::DuplicateCue
				&& Reordered.Submit({Snapshot, UnorderedDuplicate, Observed}).Status == EAttentionStatus::DuplicateCue
				&& Reordered.GetStateDigest() == Before && Observed == Sentinel,
			"duplicates in the ordered prefix or after inversion take precedence over malformed cues"))
	{
		return false;
	}

	std::array<FAttentionCue, Canonical.size()> MostlyOrdered = Canonical;
	std::swap(MostlyOrdered[2], MostlyOrdered[3]);
	std::array<FAttentionDiagnostic, Canonical.size()> Expected{};
	const FAttentionResult OrderedResult = Ordered.Submit({Snapshot, Canonical, Expected});
	const FAttentionResult Retry = Reordered.Submit({Snapshot, MostlyOrdered, Observed});
	return F::Check(OrderedResult.Status == EAttentionStatus::Ok && Retry == OrderedResult && Observed == Expected
						&& Reordered.GetStateDigest() == Ordered.GetStateDigest(),
		"retry after duplicate rejection matches the canonical submit for a mostly ordered batch");
}

bool FAttentionStateTest::TestDirectionalScoring()
{
	using F = FAttentionFixture;
	FAttention Attention;
	FAttentionListener Listener;
	const std::array<FAttentionCategory, 3> Categories = F::Categories();
	FAttentionProfile Profile = F::Profile(Categories);
	Profile.FocusConeCosine = 0.6;
	if (!F::Check(Attention.Prepare(Profile) == EAttentionStatus::Ok, "prepare directional profile")
		|| !F::Check(Listener.Prepare(Attention, {F::Binding.Listener}).Status == EAttentionStatus::Ok,
			"prepare directional listener"))
	{
		return false;
	}
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	Snapshot.FocusDirection = FAttentionDirection{0.6, 0.0, 0.8};
	Snapshot.FocusStrength = 1.0;
	constexpr double Diagonal = 0.7071067811865475244;
	const std::array<FAttentionDirection, 7> Directions{
		{{Diagonal, -Diagonal, 0.0}, F::Right, F::Front, {0.6, 0.0, 0.8}, F::Rear, {0.0, 0.0, 1.0}, F::Left}};
	std::array<FAttentionCue, Directions.size()> Cues{};
	for (std::size_t Index = 0; Index < Cues.size(); ++Index)
	{
		Cues[Index] = F::Cue(Index);
		Cues[Index].Direction = Directions[Index];
	}
	std::array<FAttentionDiagnostic, Cues.size()> Output{};
	const FAttentionResult Result = Listener.Submit({Snapshot, Cues, Output});
	if (!F::Check(Result.Status == EAttentionStatus::Ok, "submit mixed direction batch including a vertical cue"))
	{
		return false;
	}
	constexpr std::array<EAttentionQuadrant, Directions.size()> Quadrants{EAttentionQuadrant::Front,
		EAttentionQuadrant::Right, EAttentionQuadrant::Front, EAttentionQuadrant::Front, EAttentionQuadrant::Rear,
		EAttentionQuadrant::Unknown, EAttentionQuadrant::Left};
	for (std::size_t Index = 0; Index < Cues.size(); ++Index)
	{
		const FAttentionScore Expected = Attention.Evaluate({Snapshot, Cues[Index], 0});
		if (!F::Check(Output[Index].Score == Expected && Output[Index].Score.Quadrant == Quadrants[Index],
				"submit matches standalone evaluation and expected quadrant"))
		{
			return false;
		}
	}
	return F::Check(Output[0].Score.Quadrant == EAttentionQuadrant::Front
						&& Output[2].Score.FocusGain == 1.0 + Profile.FocusInsideBonus
						&& Output[5].Score.Quadrant == EAttentionQuadrant::Unknown,
		"exact quadrant and cone ties, plus a vertical bearing");
}

bool FAttentionStateTest::Run()
{
	return TestSameTick() && TestRecovery() && TestAlternatingRecoveryAfterFailure() && TestInvalidRequests()
		&& TestRebind() && TestProfileRevision() && TestInboxPermutation() && TestAdmissionOrderFailures()
		&& TestTinyInboxSelection(0) && TestTinyInboxSelection(1) && TestTinyInboxSelection(2)
		&& TestTinyInboxSelection(3) && TestTinyInboxSelection(4) && TestDirectionalScoring();
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionStateTest::Run() ? 0 : 1;
}
