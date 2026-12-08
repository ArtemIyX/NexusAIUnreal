#include "StimulusBus/Frame/StimulusBatch.h"
#include "StimulusBus/Transport/StimulusRing.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <array>
#include <cstdio>
#include <limits>
#include <utility>

namespace Nexus::StimulusBus::Tests
{
class FStimulusBusTransportTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EStimulusStatus;
	static constexpr FStimulusCategory Category{1, EStimulusKind::Sound};
	static constexpr std::array<std::byte, 2> Payload{std::byte{0xAC}, std::byte{0x15}};

	[[nodiscard]] static bool CheckLeasedRetry(FStimulusCount SlotCount);
	[[nodiscard]] static bool CheckWraparound(FStimulusCount SlotCount);
	[[nodiscard]] static bool Stage(FStimulusBus& Bus, FStimulusFrameId Frame);
	[[nodiscard]] static bool IsFrame(const FStimulusLease& Lease, FStimulusFrameId Expected);
};

bool FStimulusBusTransportTest::Stage(FStimulusBus& Bus, const FStimulusFrameId Frame)
{
	FStimulusInput Input;
	Input.Key.Category = Category.Id;
	Input.Key.Emitter = 1;
	Input.Key.SimTimeUs = Frame;
	return Bus.BeginFrame(Frame, Frame) == EStatus::Ok && Bus.TryEmit(0, Input, Payload) == EStatus::Ok
		&& Bus.SealFrame() == EStatus::Ok;
}

bool FStimulusBusTransportTest::IsFrame(const FStimulusLease& Lease, const FStimulusFrameId Expected)
{
	const FStimulusFrameInfo* const Frame = Lease.GetFrame();
	const std::span<const FStimulusEvent> Events = Lease.GetEvents();
	const std::span<const std::byte> Bytes = Lease.GetPayload();
	return Frame != nullptr && Frame->Id == Expected && Frame->PublicationTimeUs == Expected && Events.size() == 1
		&& Events.front().Input.Key.SimTimeUs == Expected && Events.front().PayloadOffset == 0
		&& Events.front().PayloadLength == Payload.size() && Bytes.size() == Payload.size()
		&& Bytes.front() == Payload.front() && Bytes.back() == Payload.back();
}

bool FStimulusBusTransportTest::CheckLeasedRetry(const FStimulusCount SlotCount)
{
	FStimulusBus Bus;
	FStimulusBusConfig Config;
	Config.RingSlots = SlotCount;
	const std::span<const FStimulusCategory> Categories(&Category, 1);
	if (Bus.Initialize(Config, Categories) != EStatus::Ok || !Stage(Bus, 0) || Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}
	FStimulusConsumer Consumer = Bus.GetConsumer();
	FStimulusLease Lease;
	if (Consumer.TryAcquireNext(Lease) != EStatus::Ok || !IsFrame(Lease, 0))
	{
		return false;
	}
	for (FStimulusFrameId Frame = 1; Frame < SlotCount; ++Frame)
	{
		if (!Stage(Bus, Frame) || Bus.TryPublish() != EStatus::Ok)
		{
			return false;
		}
	}

	FStimulusLease Moved(std::move(Lease));
	if (!Stage(Bus, SlotCount) || Bus.TryPublish() != EStatus::RingFull || Bus.TryPublish() != EStatus::RingFull
		|| Bus.BeginFrame(SlotCount + 1U, SlotCount + 1U) != EStatus::WrongState
		|| Bus.Initialize(Config, Categories) != EStatus::WrongState
		|| Consumer.TryAcquireNext(Lease) != EStatus::LeaseActive || Lease.GetFrame() != nullptr || !IsFrame(Moved, 0))
	{
		return false;
	}
	Moved.Release();
	if (Bus.TryPublish() != EStatus::Ok || Bus.TryPublish() != EStatus::WrongState)
	{
		return false;
	}

	for (FStimulusFrameId Frame = 1; Frame <= SlotCount; ++Frame)
	{
		if (Consumer.TryAcquireNext(Lease) != EStatus::Ok || !IsFrame(Lease, Frame)
			|| Bus.Initialize(Config, Categories) != EStatus::WrongState)
		{
			return false;
		}
		Lease.Release();
	}
	return Consumer.TryAcquireNext(Lease) == EStatus::Empty && Bus.Initialize(Config, Categories) == EStatus::Ok
		&& Stage(Bus, 0) && Bus.TryPublish() == EStatus::Ok;
}

bool FStimulusBusTransportTest::CheckWraparound(const FStimulusCount SlotCount)
{
	constexpr FStimulusRing::FCursor Start = (std::numeric_limits<FStimulusRing::FCursor>::max)() - 1U;
	FStimulusRing Ring;
	FStimulusBusConfig Config;
	Config.RingSlots = SlotCount;
	FStimulusBatch Batch;
	FStimulusLease Lease;
	if (Ring.Prepare(Config, Start) != EStatus::Ok || Ring.TryAcquireNext(Lease) != EStatus::Empty)
	{
		return false;
	}
	for (FStimulusFrameId Id = 0; Id < SlotCount; ++Id)
	{
		Batch.Frame.Id = Id;
		if (Ring.TryPublish(Batch) != EStatus::Ok)
		{
			return false;
		}
	}

	Batch.Frame.Id = SlotCount;
	if (Ring.TryPublish(Batch) != EStatus::RingFull || Ring.TryAcquireNext(Lease) != EStatus::Ok
		|| Lease.GetFrame()->Id != 0 || Ring.TryPublish(Batch) != EStatus::RingFull)
	{
		return false;
	}
	Lease.Release();
	if (Ring.TryPublish(Batch) != EStatus::Ok)
	{
		return false;
	}

	for (FStimulusFrameId Id = 1; Id <= SlotCount; ++Id)
	{
		if (Ring.TryAcquireNext(Lease) != EStatus::Ok || Lease.GetFrame()->Id != Id)
		{
			return false;
		}
		Lease.Release();
	}
	return Ring.IsQuiescentAndEmpty() && Ring.TryAcquireNext(Lease) == EStatus::Empty;
}

bool FStimulusBusTransportTest::Run()
{
	constexpr std::array<FStimulusCount, 3> Sizes{2, 4, 8};
	for (const FStimulusCount Size : Sizes)
	{
		if (!CheckLeasedRetry(Size) || !CheckWraparound(Size))
		{
			std::fprintf(stderr, "Stimulus transport failed for %u slots\n", Size);
			return false;
		}
	}
	return true;
}
} // namespace Nexus::StimulusBus::Tests

int main()
{
	return Nexus::StimulusBus::Tests::FStimulusBusTransportTest::Run() ? 0 : 1;
}
