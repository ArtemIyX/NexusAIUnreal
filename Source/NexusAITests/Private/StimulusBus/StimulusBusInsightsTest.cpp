#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && defined(NEXUSSTIMULUSBUS_INSIGHTS) && NEXUSSTIMULUSBUS_INSIGHTS

#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "ProfilingDebugging/MiscTrace.h"

#include <array>
#include <random>

namespace Nexus::StimulusBus::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStimulusBusInsightsTest, "NexusAI.StimulusBus.Insights.Overflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

class FStimulusBusInsightsWorkload
{
public:
	[[nodiscard]] bool Run(bool bHasBytePressure);

private:
	using EStatus = EStimulusStatus;
	static constexpr FStimulusFrameId Frames = 256;
	static constexpr FStimulusCount CandidateCount = 2'048;
	static constexpr FStimulusCount MaxPayload = 128;
	static constexpr FStimulusCount PressureBytes = 8 * 1'024;
	static constexpr FStimulusTime FrameDurationUs = 16'000;
	static constexpr std::uint32_t Seed = 0x7E1A5;
	static constexpr std::array<FStimulusCategory, 2> Categories{
		{{1, EStimulusKind::Sound, 0, 0, 0}, {2, EStimulusKind::Sound, 0, 0, 1}}};

	[[nodiscard]] bool Emit(FStimulusBus& Bus, const FStimulusBusConfig& Config, FStimulusTime Time);
	[[nodiscard]] static bool Verify(
		FStimulusConsumer& Consumer, const FStimulusBusConfig& Config, FStimulusFrameId Frame, bool bHasBytePressure);

	std::mt19937 Random{Seed};
	std::array<std::byte, MaxPayload> Payload{};
};

bool FStimulusBusInsightsWorkload::Emit(FStimulusBus& Bus, const FStimulusBusConfig& Config, const FStimulusTime Time)
{
	for (FStimulusSequence Index = 0; Index < Config.CandidateEvents; ++Index)
	{
		FStimulusInput Input;
		Input.Key = {Time - Random() % FrameDurationUs, {static_cast<std::uint32_t>(Random() & 0xFFU), 1U},
			static_cast<FStimulusCategoryId>(1U + Random() % Categories.size()), Index, 1U};
		Input.Strength = static_cast<float>(Random() & 0xFFU);
		const std::size_t Length = Random() % (MaxPayload + 1U);
		if (Bus.TryEmit(Index % Config.WriterLanes, Input, std::span<const std::byte>(Payload).first(Length))
			!= EStatus::Ok)
		{
			return false;
		}
	}
	return true;
}

bool FStimulusBusInsightsWorkload::Verify(FStimulusConsumer& Consumer, const FStimulusBusConfig& Config,
	const FStimulusFrameId Frame, const bool bHasBytePressure)
{
	FStimulusLease Lease;
	if (Consumer.TryAcquireNext(Lease) != EStatus::Ok)
	{
		return false;
	}
	const FStimulusFrameInfo& Info = *Lease.GetFrame();
	const FStimulusFrameStats& Stats = Info.Stats;
	return Info.Id == Frame && Stats.Candidates == Config.CandidateEvents
		&& Stats.DroppedForByteCap + Stats.DroppedForEventCap + Lease.GetEvents().size() == Config.CandidateEvents
		&& (Stats.DroppedForByteCap > 0) == bHasBytePressure && Lease.GetEvents().size() <= Config.OutputEvents
		&& Lease.GetPayload().size() <= Config.OutputBytes;
}

bool FStimulusBusInsightsWorkload::Run(const bool bHasBytePressure)
{
	FStimulusBusConfig Config;
	Config.CandidateEvents = CandidateCount;
	if (bHasBytePressure)
	{
		Config.OutputBytes = PressureBytes;
	}

	FStimulusBus Bus;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}
	FStimulusConsumer Consumer = Bus.GetConsumer();
	for (FStimulusFrameId Frame = 0; Frame < Frames; ++Frame)
	{
		const FStimulusTime Time = (Frame + 1) * FrameDurationUs;
		if (Bus.BeginFrame(Frame, Time) != EStatus::Ok || !Emit(Bus, Config, Time) || Bus.SealFrame() != EStatus::Ok
			|| Bus.TryPublish() != EStatus::Ok || !Verify(Consumer, Config, Frame, bHasBytePressure))
		{
			return false;
		}
	}
	return true;
}

bool FStimulusBusInsightsTest::RunTest(const FString&)
{
	FStimulusBusInsightsWorkload EventOnly;
	TRACE_BEGIN_REGION(TEXT("NexusStimulusBus_EventPressure"));
	const bool bHasEventPressurePassed = EventOnly.Run(false);
	TRACE_END_REGION(TEXT("NexusStimulusBus_EventPressure"));

	FStimulusBusInsightsWorkload EventAndByte;
	TRACE_BEGIN_REGION(TEXT("NexusStimulusBus_EventAndBytePressure"));
	const bool bHasBytePressurePassed = EventAndByte.Run(true);
	TRACE_END_REGION(TEXT("NexusStimulusBus_EventAndBytePressure"));

	const bool bHasEventResult = TestTrue(TEXT("2,048 mixed candidates with event pressure"), bHasEventPressurePassed);
	const bool bHasByteResult =
		TestTrue(TEXT("2,048 mixed candidates with event and byte pressure"), bHasBytePressurePassed);
	return bHasEventResult && bHasByteResult;
}
}

#endif
