#include "Beliefs/Beliefs.h"

#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefSettings.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "Beliefs/BeliefUpdate.h"

#include <array>
#include <bit>
#include <fstream>
#include <iostream>
#include <utility>
#include <vector>

namespace Nexus::Beliefs::Tests
{
class FBeliefsReplayTest final
{
public:
	[[nodiscard]] static bool Run(const char* Capture);

private:
	using FBytes = std::vector<std::uint8_t>;
	static constexpr FBeliefAudienceId Audience = 10;
	static constexpr FBeliefTimeUs StepUs = 100'000;
	static constexpr FBeliefTimeUs Frames = 30;

	[[nodiscard]] static bool Replay(FBytes& Tape, bool bIsReversed);
	static void AppendFrame(FBytes& Tape, const FBeliefs& Runtime);
	static void AppendTrack(FBytes& Tape, const FBeliefTrack& Track);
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
	FBeliefs Runtime;
	if (Runtime.Prepare(Audience, Settings) != EBeliefStatus::Ok)
	{
		return false;
	}
	AppendInteger(Tape, Settings.FreshVisionUs);
	AppendInteger(Tape, Settings.Filter.LostAfterUs);
	for (FBeliefTimeUs Frame = 0; Frame < Frames; ++Frame)
	{
		const FBeliefTimeUs Now = Frame * StepUs;
		const double Distance = 1.0 - static_cast<double>(Frame) * 0.1;
		std::array<FBeliefEvidence, 2> Rows{
			Sight(Now, Frame * 2 + 1, 1, -Distance), Sight(Now, Frame * 2 + 2, 2, Distance)};
		if (bIsReversed)
		{
			std::swap(Rows[0], Rows[1]);
		}
		const bool bIsGap = Frame >= 8 && Frame < 19;
		const std::span<const FBeliefEvidence> Batch =
			bIsGap ? std::span<const FBeliefEvidence>{} : std::span<const FBeliefEvidence>{Rows};
		if (Runtime.Update({Now, Batch}) != EBeliefStatus::Ok)
		{
			return false;
		}
		AppendInteger(Tape, Now);
		AppendFrame(Tape, Runtime);
	}
	return true;
}

void FBeliefsReplayTest::AppendFrame(FBytes& Tape, const FBeliefs& Runtime)
{
	AppendInteger(Tape, Runtime.GetTracks().size());
	for (const FBeliefTrack& Track : Runtime.GetTracks())
	{
		AppendTrack(Tape, Track);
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
	const FBytes Header{'N', 'B', 'E', 'L', 'G', '0', '0', '1'};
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
