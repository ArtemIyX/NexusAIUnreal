#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::StimulusBus::Tests
{
class FStimulusAutomationFixtures
{
public:
	using EStatus = EStimulusStatus;
	static constexpr std::array<FStimulusCategory, 1> Categories{{{1, EStimulusKind::Sound}}};
	static constexpr std::array<std::byte, 2> Payload{std::byte{1}, std::byte{2}};

	[[nodiscard]] static FStimulusInput MakeInput(FStimulusSequence Sequence);
	[[nodiscard]] static bool StageCappedFrame(FStimulusBus& Bus, bool bIsPartitioned);
	[[nodiscard]] static bool StageFrame(FStimulusBus& Bus, FStimulusFrameId Frame);
};

FStimulusInput FStimulusAutomationFixtures::MakeInput(const FStimulusSequence Sequence)
{
	FStimulusInput Input;
	Input.Key.Category = Categories.front().Id;
	Input.Key.Emitter = 1;
	Input.Key.Sequence = Sequence;
	return Input;
}

bool FStimulusAutomationFixtures::StageCappedFrame(FStimulusBus& Bus, const bool bIsPartitioned)
{
	constexpr FStimulusBusConfig Config{2, 3, 5, 3, 1, 2, 2};
	constexpr std::array<std::byte, 3> Oversize{std::byte{4}, std::byte{5}, std::byte{6}};
	const FStimulusLaneId SecondLane = bIsPartitioned ? 1 : 0;
	return Bus.Initialize(Config, Categories) == EStatus::Ok && Bus.BeginFrame(0, 0) == EStatus::Ok
		&& Bus.TryEmit(SecondLane, MakeInput(2)) == EStatus::Ok && Bus.TryEmit(0, MakeInput(0), Oversize) == EStatus::Ok
		&& Bus.TryEmit(SecondLane, MakeInput(1), Payload) == EStatus::Ok && Bus.SealFrame() == EStatus::Ok
		&& Bus.TryPublish() == EStatus::Ok;
}

bool FStimulusAutomationFixtures::StageFrame(FStimulusBus& Bus, const FStimulusFrameId Frame)
{
	FStimulusInput Input = MakeInput(0);
	Input.Key.SimTimeUs = Frame;
	return Bus.BeginFrame(Frame, Frame) == EStatus::Ok && Bus.TryEmit(0, Input, Payload) == EStatus::Ok
		&& Bus.SealFrame() == EStatus::Ok;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStimulusBusDeterministicCapsTest, "NexusAI.StimulusBus.DeterministicCaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStimulusBusDeterministicCapsTest::RunTest(const FString&)
{
	using FFixtures = FStimulusAutomationFixtures;
	using EStatus = EStimulusStatus;
	FStimulusBus Left;
	FStimulusBus Right;
	if (!TestTrue(TEXT("Seal both lane partitions"),
			FFixtures::StageCappedFrame(Left, false) && FFixtures::StageCappedFrame(Right, true)))
	{
		return false;
	}

	FStimulusLease A;
	FStimulusLease B;
	FStimulusConsumer LeftConsumer = Left.GetConsumer();
	FStimulusConsumer RightConsumer = Right.GetConsumer();
	if (!TestTrue(TEXT("Acquire both sealed batches"),
			LeftConsumer.TryAcquireNext(A) == EStatus::Ok && RightConsumer.TryAcquireNext(B) == EStatus::Ok))
	{
		return false;
	}

	const std::span<const FStimulusEvent> Rows = A.GetEvents();
	const FStimulusFrameStats& Stats = A.GetFrame()->Stats;
	const bool bIsCapped = TestTrue(TEXT("Oversize row skipped and smaller row fills byte cap"),
		Rows.size() == 1 && Rows[0].Input.Key.Sequence == 1 && Rows[0].PayloadOffset == 0
			&& Rows[0].PayloadLength == FFixtures::Payload.size() && Stats.DroppedForByteCap == 1
			&& Stats.DroppedForEventCap == 1);
	const bool bIsIdentical = TestTrue(TEXT("Lane repartition preserves events, stats and payload"),
		Stats == B.GetFrame()->Stats && std::ranges::equal(Rows, B.GetEvents())
			&& std::ranges::equal(A.GetPayload(), B.GetPayload())
			&& std::ranges::equal(A.GetPayload(), FFixtures::Payload));
	return bIsCapped && bIsIdentical;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStimulusBusPublicationTest, "NexusAI.StimulusBus.Publication.HeldLeaseRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStimulusBusPublicationTest::RunTest(const FString&)
{
	using FFixtures = FStimulusAutomationFixtures;
	using EStatus = EStimulusStatus;
	constexpr FStimulusBusConfig Config{1, 1, 2, 1, 1, 2, 2};
	FStimulusBus Bus;
	FStimulusLease Lease;
	FStimulusConsumer Consumer = Bus.GetConsumer();
	if (!TestTrue(TEXT("Publish and acquire the oldest frame"),
			Bus.Initialize(Config, FFixtures::Categories) == EStatus::Ok && FFixtures::StageFrame(Bus, 0)
				&& Bus.TryPublish() == EStatus::Ok && Consumer.TryAcquireNext(Lease) == EStatus::Ok))
	{
		return false;
	}
	if (!TestTrue(TEXT("Full ring preserves leased payload and blocks new frame"),
			FFixtures::StageFrame(Bus, 1) && Bus.TryPublish() == EStatus::Ok && FFixtures::StageFrame(Bus, 2)
				&& Bus.TryPublish() == EStatus::RingFull && Bus.BeginFrame(3, 3) == EStatus::WrongState
				&& Lease.GetFrame()->Id == 0 && std::ranges::equal(Lease.GetPayload(), FFixtures::Payload)))
	{
		return false;
	}

	Lease.Release();
	if (!TestTrue(TEXT("Retry publishes behind queued frame"), Bus.TryPublish() == EStatus::Ok
																   && Consumer.TryAcquireNext(Lease) == EStatus::Ok
																   && Lease.GetFrame()->Id == 1))
	{
		return false;
	}
	Lease.Release();
	const bool bIsRetried = TestTrue(TEXT("Retry delivers original staged row"),
		Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetFrame()->Id == 2 && Lease.GetEvents().size() == 1
			&& Lease.GetEvents()[0].Input.Key.SimTimeUs == 2
			&& std::ranges::equal(Lease.GetPayload(), FFixtures::Payload));
	Lease.Release();
	return TestTrue(TEXT("Retry publishes exactly once"), Consumer.TryAcquireNext(Lease) == EStatus::Empty)
		&& bIsRetried;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStimulusBusAmbientTest, "NexusAI.StimulusBus.Ambient.StartStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStimulusBusAmbientTest::RunTest(const FString&)
{
	using FFixtures = FStimulusAutomationFixtures;
	using EStatus = EStimulusStatus;
	constexpr FStimulusBusConfig Config{1, 1, 0, 1, 0, 0, 2, 1};
	constexpr FAmbientMessage Start{{0, {7, 1}, 1, 0, 1}, EAmbientOperation::Start, {}, 1.0F, 5.0F, 0};
	constexpr FAmbientMessage Stop{{1, {7, 1}, 1, 1, 1}, EAmbientOperation::Stop, {}, 0.0F, 0.0F, 0};
	FStimulusBus Bus;
	if (!TestTrue(TEXT("Publish ambient controls through ordinary overflow"),
			Bus.Initialize(Config, FFixtures::Categories) == EStatus::Ok && Bus.BeginFrame(0, 0) == EStatus::Ok
				&& Bus.TryEmit(0, FFixtures::MakeInput(0)) == EStatus::Ok && Bus.TryEmitAmbient(Start) == EStatus::Ok
				&& Bus.SealFrame() == EStatus::Ok && Bus.TryPublish() == EStatus::Ok
				&& Bus.BeginFrame(1, 1) == EStatus::Ok && Bus.TryEmitAmbient(Stop) == EStatus::Ok
				&& Bus.SealFrame() == EStatus::Ok && Bus.TryPublish() == EStatus::Ok))
	{
		return false;
	}

	FStimulusLease Lease;
	FStimulusConsumer Consumer = Bus.GetConsumer();
	if (!TestTrue(TEXT("Start arrives with ordinary row shed"),
			Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetFrame()->Stats.DroppedForEventCap == 1
				&& Lease.GetEvents().empty() && Lease.GetAmbient().size() == 1 && Lease.GetAmbient()[0] == Start))
	{
		return false;
	}
	Lease.Release();
	return TestTrue(TEXT("Stop arrives in the next frame"),
		Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetFrame()->Id == 1 && Lease.GetAmbient().size() == 1
			&& Lease.GetAmbient()[0] == Stop);
}

} // namespace Nexus::StimulusBus::Tests

#endif
