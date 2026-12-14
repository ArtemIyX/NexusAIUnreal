#include "AttentionFixture.h"

#include "Attention/Data/Structs/AttentionScore.h"
#include "Attention/Data/Structs/AttentionScoreRequest.h"

#include <array>
#include <cmath>
#include <limits>

namespace Nexus::Attention::Tests
{
class FAttentionScoreTest
{
public:
	[[nodiscard]] static bool Run();

private:
	[[nodiscard]] static bool TestGeometry(const FAttention& Attention);
	[[nodiscard]] static bool TestScoring(const FAttention& Attention);
	[[nodiscard]] static bool TestStrictBoundaries();
	[[nodiscard]] static bool TestValidation(FAttention& Attention);
	[[nodiscard]] static bool IsClose(double Actual, double Expected);
};

bool FAttentionScoreTest::IsClose(const double Actual, const double Expected)
{
	constexpr double Tolerance = 1.0e-12;
	return std::abs(Actual - Expected) < Tolerance;
}

bool FAttentionScoreTest::TestGeometry(const FAttention& Attention)
{
	using F = FAttentionFixture;
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	Snapshot.FocusDirection = F::Front;
	Snapshot.FocusStrength = 1.0;
	FAttentionCue Cue = F::Cue(1);
	const FAttentionScore Front = Attention.Evaluate({Snapshot, Cue});
	Cue.Direction = F::Rear;
	const FAttentionScore Rear = Attention.Evaluate({Snapshot, Cue});
	Cue.Direction = F::Left;
	const FAttentionScore Left = Attention.Evaluate({Snapshot, Cue});
	Cue.Direction = F::Right;
	const FAttentionScore Right = Attention.Evaluate({Snapshot, Cue});
	Cue.Direction = FAttentionDirection{0.0, 0.0, 1.0};
	const FAttentionScore Vertical = Attention.Evaluate({Snapshot, Cue});
	Cue.Direction.reset();
	const FAttentionScore Missing = Attention.Evaluate({Snapshot, Cue});
	constexpr double Diagonal = 0.7071067811865475244;
	Cue.Direction = FAttentionDirection{Diagonal, -Diagonal, 0.0};
	const FAttentionScore Tie = Attention.Evaluate({Snapshot, Cue});
	return F::Check(IsClose(Front.Effective, 0.9) && Front.Quadrant == EAttentionQuadrant::Front,
			   "inside focus boosts raw 0.6 to 0.9")
		&& F::Check(IsClose(Rear.Effective, 0.18) && Rear.Band == EAttentionBand::Notice
						&& Rear.Quadrant == EAttentionQuadrant::Rear,
			"rear orientation suppressed")
		&& F::Check(Left.Quadrant == EAttentionQuadrant::Left && Right.Quadrant == EAttentionQuadrant::Right,
			"right-handed headings use +Y as left for +X forward")
		&& F::Check(
			Vertical == Missing && Vertical.FocusGain == 1.0 && Vertical.Quadrant == EAttentionQuadrant::Unknown,
			"degenerate direction behaves as absent")
		&& F::Check(Tie.Quadrant == EAttentionQuadrant::Front, "cardinal tie chooses forward/rear axis");
}

bool FAttentionScoreTest::TestScoring(const FAttention& Attention)
{
	using F = FAttentionFixture;
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	FAttentionCue Cue = F::Cue(1);
	const FAttentionScore Diffuse = Attention.Evaluate({Snapshot, Cue});
	Cue.ExplanationFactor = 0.1;
	const FAttentionScore Explained = Attention.Evaluate({Snapshot, Cue});
	Cue.ExplanationFactor = 1.0;
	Cue.Category = F::CurveId;
	Cue.SnrDb = 5.0;
	Cue.Distance = FAttentionDistance{20.0, 50.0};
	const FAttentionScore Curves = Attention.Evaluate({Snapshot, Cue});
	Cue.Distance.reset();
	const FAttentionScore Missing = Attention.Evaluate({Snapshot, Cue});

	Snapshot.FocusDirection = F::Front;
	Snapshot.FocusStrength = 1.0;
	Snapshot.CognitiveLoad = 1.0;
	Cue.Category = F::StartleId;
	Cue.Direction = F::Rear;
	Cue.Distance = FAttentionDistance{5.0, 10.0};
	const FAttentionScore Startle = Attention.Evaluate({Snapshot, Cue});
	Cue.Distance->MaxMetres = 10.01;
	const FAttentionScore Wide = Attention.Evaluate({Snapshot, Cue});
	Cue.Distance->MaxMetres = 10.0;
	Snapshot.Tier = EAttentionTier::Far;
	const FAttentionScore Far = Attention.Evaluate({Snapshot, Cue});

	return F::Check(Diffuse.Band == EAttentionBand::Orient && Diffuse.bHasReflex && Diffuse.bHasCognitive,
			   "diffuse near listener orients and notices")
		&& F::Check(
			IsClose(Explained.Raw, 0.06) && Explained.Band == EAttentionBand::None, "explained cue scales by 0.1")
		&& F::Check(IsClose(Curves.Raw, 0.375) && Curves.SnrFactor == 0.5 && Curves.ProximityFactor == 0.75,
			"independently computed interpolated salience")
		&& F::Check(IsClose(Missing.Raw, 0.2), "missing interval uses the configured curve factor")
		&& F::Check(Startle.Band == EAttentionBand::Startle && Startle.Raw == 0.9 && Startle.Effective == 0.0
						&& Startle.bHasReflex && !Startle.bHasCognitive,
			"startle bypasses a clamped focus penalty")
		&& F::Check(Wide.Band == EAttentionBand::None, "upper distance must satisfy startle bound")
		&& F::Check(!Far.bHasReflex, "far tier suppresses an animated startle");
}

bool FAttentionScoreTest::TestStrictBoundaries()
{
	using F = FAttentionFixture;
	std::array<FAttentionCategory, 3> Cats = F::Categories();
	constexpr std::size_t CurveIndex = 0;
	constexpr std::size_t OrdinaryIndex = 1;
	constexpr std::size_t StartleIndex = 2;
	Cats[CurveIndex].Prior = 0.15;
	Cats[CurveIndex].Snr.Count = 0;
	Cats[OrdinaryIndex].Prior = 0.35;
	Cats[StartleIndex].Prior = 0.8;
	FAttentionProfile Profile = F::Profile(Cats);
	Profile.FocusConeCosine = 0.0;
	FAttention Attention;
	if (!F::Check(Attention.Prepare(Profile) == EAttentionStatus::Ok, "prepare equality profile"))
	{
		return false;
	}
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	FAttentionCue Cue = F::Cue(1);
	Cue.Category = F::CurveId;
	const FAttentionScore NoticeTie = Attention.Evaluate({Snapshot, Cue});
	Cue.Category = F::OrdinaryId;
	const FAttentionScore OrientTie = Attention.Evaluate({Snapshot, Cue});
	Cue.Category = F::StartleId;
	Cue.Distance = FAttentionDistance{1.0, 1.0};
	const FAttentionScore StartleTie = Attention.Evaluate({Snapshot, Cue});
	Cue.Category = F::OrdinaryId;
	Cue.Direction = F::Left;
	Snapshot.FocusDirection = F::Front;
	Snapshot.FocusStrength = 1.0;
	const FAttentionScore ConeTie = Attention.Evaluate({Snapshot, Cue});
	return F::Check(NoticeTie.Band == EAttentionBand::None, "exact notice equality")
		&& F::Check(OrientTie.Band == EAttentionBand::Notice, "exact orient equality")
		&& F::Check(StartleTie.Band == EAttentionBand::Orient, "exact startle equality")
		&& F::Check(ConeTie.FocusGain == 1.5, "cone membership equality is inclusive");
}

bool FAttentionScoreTest::TestValidation(FAttention& Attention)
{
	using F = FAttentionFixture;
	std::array<FAttentionCategory, 3> Cats = F::Categories();
	FAttentionProfile Profile = F::Profile(Cats);
	Profile.Revision = 2;
	Cats.back().Id = F::OrdinaryId;
	const EAttentionStatus Duplicate = Attention.Prepare(Profile);
	Cats = F::Categories();
	Cats.front().Snr.Points[1].Input = Cats.front().Snr.Points[0].Input;
	const EAttentionStatus Curve = Attention.Prepare(Profile);
	Cats = F::Categories();
	Profile.ReflexLatency.MaxUs = (std::numeric_limits<FAttentionTimeUs>::max)();
	const EAttentionStatus Latency = Attention.Prepare(Profile);
	FAttentionSnapshot Snapshot = F::Snapshot(0);
	FAttentionCue Cue = F::Cue(1);
	Cue.SnrDb = (std::numeric_limits<double>::quiet_NaN)();
	const EAttentionStatus BadCue = Attention.Evaluate({Snapshot, Cue}).Status;
	Snapshot.Arousal = 2.0;
	const EAttentionStatus BadSnapshot = Attention.Evaluate({Snapshot, F::Cue(1)}).Status;
	return F::Check(Duplicate == EAttentionStatus::InvalidProfile && Curve == EAttentionStatus::InvalidProfile
						&& Latency == EAttentionStatus::InvalidProfile
						&& Attention.GetRevision() == F::Binding.ProfileRevision,
			   "invalid new profiles preserve prepared revision")
		&& F::Check(BadCue == EAttentionStatus::InvalidCue && BadSnapshot == EAttentionStatus::InvalidSnapshot,
			"nonfinite or unbounded inputs fail explicitly");
}

bool FAttentionScoreTest::Run()
{
	using F = FAttentionFixture;
	FAttention Attention;
	const std::array<FAttentionCategory, 3> Cats = F::Categories();
	return F::Check(Attention.Prepare(F::Profile(Cats)) == EAttentionStatus::Ok, "prepare scalar profile")
		&& TestGeometry(Attention) && TestScoring(Attention) && TestStrictBoundaries() && TestValidation(Attention);
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionScoreTest::Run() ? 0 : 1;
}
