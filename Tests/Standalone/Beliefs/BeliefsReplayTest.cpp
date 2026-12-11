#include "Beliefs/Beliefs.h"

#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefCoverageSample.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefMode.h"
#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefReappearance.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefUpdate.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <utility>
#include <vector>

namespace Nexus::Beliefs::Tests
{
class FReplayNavigation final : public IBeliefNavigation
{
public:
	explicit FReplayNavigation(std::uint64_t InRevision) noexcept
		: CurrentRevision(InRevision)
	{
	}
	[[nodiscard]] std::uint64_t Revision() const noexcept override { return CurrentRevision; }
	[[nodiscard]] EBeliefNavigationStatus Project(
		const FBeliefVector& PositionM, double RadiusM, FBeliefNavLocation& Out) const noexcept override;
	[[nodiscard]] FBeliefNavNeighbours Neighbours(
		const FBeliefNavLocation& From, std::span<FBeliefNavLocation> Out) const noexcept override;
	[[nodiscard]] EBeliefNavigationStatus Step(const FBeliefNavLocation& From, const FBeliefNavLocation& Toward,
		double MaxDistanceM, FBeliefNavLocation& Out) const noexcept override;

private:
	std::uint64_t CurrentRevision;
};

EBeliefNavigationStatus FReplayNavigation::Project(
	const FBeliefVector& PositionM, const double RadiusM, FBeliefNavLocation& Out) const noexcept
{
	const bool bIsLeft = PositionM.X < 0.0;
	const bool bIsBelow = PositionM.Y < 0.0;
	const double Target = bIsLeft ? -1.0 : 1.0;
	const double Offset = bIsBelow ? -0.1 : 0.1;
	const double Distance = std::hypot(PositionM.X - Target, PositionM.Y - Offset, PositionM.Z);
	if (Distance > RadiusM)
	{
		return EBeliefNavigationStatus::Unknown;
	}
	const std::uint64_t Region = bIsLeft ? 1 : 2;
	const std::uint64_t Node = (Region - 1) * 2 + (bIsBelow ? 1 : 2);
	Out = {{Target, Offset, 0.0}, Node, Region};
	return EBeliefNavigationStatus::Available;
}

FBeliefNavNeighbours FReplayNavigation::Neighbours(
	const FBeliefNavLocation& /*From*/, const std::span<FBeliefNavLocation> /*Out*/) const noexcept
{
	return {EBeliefNavigationStatus::Available, 0};
}

EBeliefNavigationStatus FReplayNavigation::Step(const FBeliefNavLocation& /*From*/,
	const FBeliefNavLocation& /*Toward*/, const double /*MaxDistanceM*/, FBeliefNavLocation& /*Out*/) const noexcept
{
	return EBeliefNavigationStatus::Blocked;
}

class FBeliefsReplayTest final
{
public:
	[[nodiscard]] static bool Run(const char* Capture);

private:
	using FBytes = std::vector<std::uint8_t>;
	static constexpr FBeliefAudienceId Audience = 10;
	static constexpr FBeliefTimeUs StepUs = 100'000;
	static constexpr FBeliefTimeUs Frames = 30;
	static constexpr FBeliefTimeUs CoverageFrame = 16;
	static constexpr FBeliefTimeUs HeardFrame = 17;
	static constexpr std::uint64_t CoveredNode = 1;

	[[nodiscard]] static bool Replay(FBytes& Tape, bool bIsReversed);
	[[nodiscard]] static double MassAt(const FBeliefs& Runtime, FBeliefTrackHandle Handle) noexcept;
	static void AppendFrame(FBytes& Tape, const FBeliefs& Runtime);
	static void AppendTrack(FBytes& Tape, const FBeliefTrack& Track);
	static void AppendSettings(FBytes& Tape, const FBeliefSettings& Settings);
	static void AppendInputs(
		FBytes& Tape, std::span<const FBeliefEvidence> Rows, std::span<const FBeliefCoverageSample> Coverage);
	static void AppendKey(FBytes& Tape, const FBeliefEvidenceKey& Key);
	static void AppendVector(FBytes& Tape, const FBeliefVector& Vector);
	static void AppendFloat(FBytes& Tape, double Value);
	static void AppendInteger(FBytes& Tape, std::uint64_t Value);
	[[nodiscard]] static FBeliefEvidence Sight(
		FBeliefTimeUs Time, std::uint64_t Sequence, std::uint64_t Observation, double X) noexcept;
};

FBeliefEvidence FBeliefsReplayTest::Sight(
	const FBeliefTimeUs Time, const std::uint64_t Sequence, const std::uint64_t Observation, const double X) noexcept
{
	FBeliefEvidence Evidence{
		Audience, {1, 1, Sequence}, Time, Time, EBeliefEvidenceKind::Identified, FBeliefPosition{{X, 0.0, 0.0}, 0.15}};
	Evidence.VisualSample = {Observation, Sequence};
	return Evidence;
}

bool FBeliefsReplayTest::Replay(FBytes& Tape, const bool bIsReversed)
{
	FBeliefSettings Settings;
	Settings.FreshVisionUs = 2 * StepUs;
	Settings.Filter.LostAfterUs = 6 * StepUs;
	Settings.Particles.IntervalUs = StepUs;
	Settings.Particles.ProjectionRadiusM = 5.0;
	Settings.Particles.ResampleFraction = 0.1;
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok)
	{
		return false;
	}
	const FReplayNavigation FirstRevision(1);
	const FReplayNavigation SecondRevision(2);
	AppendSettings(Tape, Settings);
	bool bChangedParticleMass = false;
	bool bAdmittedHearing = false;
	for (FBeliefTimeUs Frame = 0; Frame < Frames; ++Frame)
	{
		const FBeliefTimeUs Now = Frame * StepUs;
		const double Distance = 1.0 - static_cast<double>(Frame) * 0.1;
		std::array<FBeliefEvidence, 2> Rows{
			Sight(Now, Frame * 2 + 1, 1, -Distance), Sight(Now, Frame * 2 + 2, 2, Distance)};
		const bool bIsGap = Frame >= 8 && Frame < 19;
		const FBeliefEvidence Heard{Audience, {3, 1, Frame}, Now - (std::min)(Now, 2 * StepUs), Now,
			EBeliefEvidenceKind::Hearing, FBeliefWedge{{-5.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, 0.3, 2.0, 6.0}, 0.6};
		const std::span<const FBeliefEvidence> Batch =
			Frame == HeardFrame
				? std::span<const FBeliefEvidence>{&Heard, 1}
				: (bIsGap ? std::span<const FBeliefEvidence>{} : std::span<const FBeliefEvidence>{Rows});
		const FReplayNavigation& Navigation = Frame < 20 ? FirstRevision : SecondRevision;
		std::array<FBeliefCoverageSample, 2> Samples{
			FBeliefCoverageSample{Audience, {2, 1, 1}, Navigation.Revision(), CoveredNode, 1, Now, {-1.0, -0.1, 0.0},
				0.05, 0.4, EBeliefCoverageKind::ConfirmedEmpty},
			FBeliefCoverageSample{Audience, {2, 1, 2}, Navigation.Revision(), 3, 2, Now, {1.0, -0.1, 0.0}, 0.05, 0.2,
				EBeliefCoverageKind::ConfirmedEmpty}};
		const std::span<const FBeliefCoverageSample> Coverage = Frame == CoverageFrame
																  ? std::span<const FBeliefCoverageSample>{Samples}
																  : std::span<const FBeliefCoverageSample>{};
		FBeliefTrackHandle CoveredTrack{};
		double PreviousMass = 0.0;
		if (!Coverage.empty())
		{
			for (const FBeliefTrack& Track : Runtime.GetTracks())
			{
				const double Mass = MassAt(Runtime, Track.Handle);
				if (Mass > 0.0 && Mass < 1.0)
				{
					CoveredTrack = Track.Handle;
					PreviousMass = Mass;
					break;
				}
			}
		}
		AppendInteger(Tape, Now);
		AppendInteger(Tape, Navigation.Revision());
		AppendInputs(Tape, Batch, Coverage);
		if (bIsReversed)
		{
			std::swap(Rows[0], Rows[1]);
			std::swap(Samples[0], Samples[1]);
		}
		if (Runtime.Update({Now, Batch, &Navigation, Coverage}) != EBeliefStatus::Ok)
		{
			return false;
		}
		if (!Coverage.empty())
		{
			const double Mass = MassAt(Runtime, CoveredTrack);
			bChangedParticleMass = Mass > 0.0 && Mass < PreviousMass && Runtime.GetCounters().CoverageApplied == 2;
		}
		if (Frame == HeardFrame)
		{
			for (const FBeliefTrack& Track : Runtime.GetTracks())
			{
				bAdmittedHearing |= Track.LatestSource == Heard.Key && Track.Identity == 0;
			}
		}
		AppendFrame(Tape, Runtime);
	}
	return bChangedParticleMass && bAdmittedHearing;
}

double FBeliefsReplayTest::MassAt(const FBeliefs& Runtime, const FBeliefTrackHandle Handle) noexcept
{
	for (const FBeliefMode& Mode : Runtime.GetModes(Handle))
	{
		if (Mode.Node == CoveredNode)
		{
			return Mode.Weight;
		}
	}
	return 0.0;
}

void FBeliefsReplayTest::AppendFrame(FBytes& Tape, const FBeliefs& Runtime)
{
	AppendInteger(Tape, Runtime.GetTracks().size());
	for (const FBeliefTrack& Track : Runtime.GetTracks())
	{
		AppendTrack(Tape, Track);
		const std::span<const FBeliefMode> Modes = Runtime.GetModes(Track.Handle);
		AppendInteger(Tape, Modes.size());
		for (const FBeliefMode& Mode : Modes)
		{
			AppendVector(Tape, Mode.PositionM);
			AppendFloat(Tape, Mode.SigmaM);
			AppendFloat(Tape, Mode.Weight);
			AppendInteger(Tape, Mode.Node);
			AppendInteger(Tape, Mode.Region);
		}
		const std::span<const FBeliefReappearance> Reappearance = Runtime.GetReappearance(Track.Handle);
		AppendInteger(Tape, Reappearance.size());
		for (const FBeliefReappearance& Point : Reappearance)
		{
			AppendVector(Tape, Point.PositionM);
			AppendFloat(Tape, Point.Weight);
			AppendInteger(Tape, Point.Node);
		}
	}
	AppendInteger(Tape, Runtime.GetTransitions().size());
	for (const FBeliefTransition& Transition : Runtime.GetTransitions())
	{
		AppendInteger(Tape, Transition.Handle.Slot);
		AppendInteger(Tape, Transition.Handle.Generation);
		AppendInteger(Tape, static_cast<std::uint8_t>(Transition.Previous));
		AppendInteger(Tape, static_cast<std::uint8_t>(Transition.Current));
		AppendInteger(Tape, static_cast<std::uint8_t>(Transition.Reason));
		AppendInteger(Tape, Transition.AtUs);
	}
}

void FBeliefsReplayTest::AppendTrack(FBytes& Tape, const FBeliefTrack& Track)
{
	AppendInteger(Tape, Track.Handle.Slot);
	AppendInteger(Tape, Track.Handle.Generation);
	AppendInteger(Tape, static_cast<std::uint8_t>(Track.State));
	AppendVector(Tape, Track.Position.MeanM);
	AppendFloat(Tape, Track.Position.SigmaM);
	AppendFloat(Tape, Track.Confidence);
	AppendInteger(Tape, Track.LatestSampleUs);
	AppendInteger(Tape, Track.LatestSource.Stream);
	AppendInteger(Tape, Track.LatestSource.Epoch);
	AppendInteger(Tape, Track.LatestSource.Sequence);
	AppendInteger(Tape, Track.Identity);
	AppendInteger(Tape, Track.Descriptor);
	AppendVector(Tape, Track.VelocityMps);
	AppendInteger(Tape, static_cast<std::uint8_t>(Track.Provenance));
}

void FBeliefsReplayTest::AppendSettings(FBytes& Tape, const FBeliefSettings& Settings)
{
	const FBeliefFilterSettings& Filter = Settings.Filter;
	const FBeliefParticleSettings& Particles = Settings.Particles;
	const FBeliefCoverageSettings& Coverage = Settings.Coverage;
	const std::array<std::uint64_t, 22> Integers{Audience, Frames, Settings.MaxTracks, Settings.MaxEvidencePerUpdate,
		Settings.MaxRetainedEvidence, Settings.MaxTransitions, Settings.MaxPreparedBytes, Settings.MaxLatenessUs,
		Settings.FreshVisionUs, Filter.LostAfterUs, Filter.StaleAfterUs, Filter.RetireAfterUs, Particles.MaxParticles,
		Particles.PerTrack, Particles.MaxNavQueries, Particles.MaxParticleWork, Particles.MaxCatchupSteps,
		Particles.IntervalUs, Particles.Seed, Coverage.MaxSamplesPerUpdate, Coverage.MaxRetainedSamples,
		Coverage.MaxParticleChecks};
	for (const std::uint64_t Field : Integers)
	{
		AppendInteger(Tape, Field);
	}
	AppendInteger(Tape, Coverage.MaxReinjections);
	const std::array<double, 15> Reals{Filter.MaxSpeedMps, Filter.SigmaGrowthMps, Filter.LostSigmaM,
		Filter.ConfidenceDecaySeconds, Filter.TravelSigmas, Filter.MinimumLogLikelihood, Filter.AmbiguityMargin,
		Filter.IdentityBonus, Filter.DescriptorBonus, Filter.VisualContinuityBonus, Filter.RecognizedMergeDistanceM,
		Particles.ProjectionRadiusM, Particles.StayProbability, Particles.ResampleFraction, Coverage.CollapseThreshold};
	for (const double Field : Reals)
	{
		AppendFloat(Tape, Field);
	}
}

void FBeliefsReplayTest::AppendInputs(
	FBytes& Tape, const std::span<const FBeliefEvidence> Rows, const std::span<const FBeliefCoverageSample> Coverage)
{
	AppendInteger(Tape, Rows.size());
	for (const FBeliefEvidence& Row : Rows)
	{
		AppendInteger(Tape, Row.Audience);
		AppendKey(Tape, Row.Key);
		AppendInteger(Tape, Row.SampleUs);
		AppendInteger(Tape, Row.DeliveryUs);
		AppendInteger(Tape, static_cast<std::uint8_t>(Row.Kind));
		const FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Row.Estimate);
		AppendInteger(Tape, Position != nullptr ? 0 : 1);
		if (Position != nullptr)
		{
			AppendVector(Tape, Position->MeanM);
			AppendFloat(Tape, Position->SigmaM);
		}
		else
		{
			const FBeliefWedge& Wedge = std::get<FBeliefWedge>(Row.Estimate);
			AppendVector(Tape, Wedge.OriginM);
			AppendVector(Tape, Wedge.Direction);
			AppendFloat(Tape, Wedge.AngularSigmaRad);
			AppendFloat(Tape, Wedge.MinRangeM);
			AppendFloat(Tape, Wedge.MaxRangeM);
		}
		AppendFloat(Tape, Row.Confidence);
		AppendInteger(Tape, Row.AuthorizedIdentity);
		AppendInteger(Tape, Row.Descriptor);
		AppendInteger(Tape, Row.VisualSample.Observation);
		AppendInteger(Tape, Row.VisualSample.RaySequence);
	}
	AppendInteger(Tape, Coverage.size());
	for (const FBeliefCoverageSample& Sample : Coverage)
	{
		AppendInteger(Tape, Sample.Audience);
		AppendKey(Tape, Sample.Key);
		AppendInteger(Tape, Sample.NavigationRevision);
		AppendInteger(Tape, Sample.NavNode);
		AppendInteger(Tape, Sample.NavRegion);
		AppendInteger(Tape, Sample.SampleUs);
		AppendVector(Tape, Sample.CentreM);
		AppendFloat(Tape, Sample.RadiusM);
		AppendFloat(Tape, Sample.Strength);
		AppendInteger(Tape, static_cast<std::uint8_t>(Sample.Kind));
	}
}

void FBeliefsReplayTest::AppendKey(FBytes& Tape, const FBeliefEvidenceKey& Key)
{
	AppendInteger(Tape, Key.Stream);
	AppendInteger(Tape, Key.Epoch);
	AppendInteger(Tape, Key.Sequence);
}

void FBeliefsReplayTest::AppendVector(FBytes& Tape, const FBeliefVector& Vector)
{
	AppendFloat(Tape, Vector.X);
	AppendFloat(Tape, Vector.Y);
	AppendFloat(Tape, Vector.Z);
}

void FBeliefsReplayTest::AppendFloat(FBytes& Tape, const double Value)
{
	AppendInteger(Tape, std::bit_cast<std::uint64_t>(Value));
}

void FBeliefsReplayTest::AppendInteger(FBytes& Tape, std::uint64_t Value)
{
	constexpr std::uint64_t ByteMask = 0xff;
	constexpr std::size_t BitsPerByte = 8;
	for (std::size_t Index = 0; Index < sizeof(Value); ++Index)
	{
		Tape.push_back(static_cast<std::uint8_t>(Value & ByteMask));
		Value >>= BitsPerByte;
	}
}

bool FBeliefsReplayTest::Run(const char* const Capture)
{
	const FBytes Header{'N', 'B', 'E', 'L', 'G', '0', '0', '3'};
	FBytes First = Header;
	FBytes Second = Header;
	if (!Replay(First, false) || !Replay(Second, true) || First != Second)
	{
		std::cerr << "Gaussian replay differs after reordering equivalent input batches\n";
		return false;
	}
	if (Capture == nullptr)
	{
		return true;
	}
	std::ofstream File(Capture, std::ios::binary);
	File.write(reinterpret_cast<const char*>(First.data()), static_cast<std::streamsize>(First.size()));
	return File.good();
}
}

int main(int argc, char** argv)
{
	return Nexus::Beliefs::Tests::FBeliefsReplayTest::Run(argc == 2 ? argv[1] : nullptr) ? 0 : 1;
}
