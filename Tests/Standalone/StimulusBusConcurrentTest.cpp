#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace Nexus::StimulusBus::Tests
{
class FStimulusBusConcurrentTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EStimulusStatus;
	using FClock = std::chrono::steady_clock;
	static constexpr FStimulusFrameId StressFrames = 20'000;
	static constexpr FStimulusFrameId StallInterval = 17;
	static constexpr std::chrono::seconds Deadline{15};
	static constexpr std::array<FStimulusCategory, 1> Categories{{{1, EStimulusKind::Sound}}};

	[[nodiscard]] static FStimulusInput MakeEvent(FStimulusFrameId Id, FStimulusLaneId Lane);
	void Produce(FStimulusFrameId Id);
	void Consume();
	void FillLane(FStimulusLaneId Lane);
	[[nodiscard]] bool WaitForPeer() noexcept;
	[[nodiscard]] static std::byte ByteForFrame(FStimulusFrameId Id) noexcept;
	[[nodiscard]] bool Validate(const FStimulusLease& Lease, FStimulusFrameId Id) const;
	[[nodiscard]] bool CheckParallelLanes();

	FStimulusBus Bus;
	FClock::time_point Expires;
	std::atomic<bool> Failed{false};
};

FStimulusInput FStimulusBusConcurrentTest::MakeEvent(const FStimulusFrameId Id, const FStimulusLaneId Lane)
{
	FStimulusInput Input;
	Input.Key = {Id, {Lane, 1}, Categories.front().Id, 0, Lane + 1U};
	return Input;
}

std::byte FStimulusBusConcurrentTest::ByteForFrame(const FStimulusFrameId Id) noexcept
{
	return static_cast<std::byte>(Id & 0xFFU);
}

bool FStimulusBusConcurrentTest::WaitForPeer() noexcept
{
	if (FClock::now() >= Expires)
	{
		Failed.store(true, std::memory_order_relaxed);
	}
	std::this_thread::yield();
	return !Failed.load(std::memory_order_relaxed);
}

void FStimulusBusConcurrentTest::Produce(const FStimulusFrameId Id)
{
	const std::byte Byte = ByteForFrame(Id);
	if (Bus.BeginFrame(Id, Id) != EStatus::Ok
		|| Bus.TryEmit(0, MakeEvent(Id, 0), std::span<const std::byte>(&Byte, 1)) != EStatus::Ok
		|| Bus.SealFrame() != EStatus::Ok)
	{
		Failed.store(true, std::memory_order_relaxed);
		return;
	}

	for (EStatus Status = Bus.TryPublish(); Status != EStatus::Ok; Status = Bus.TryPublish())
	{
		if (Status != EStatus::RingFull || !WaitForPeer())
		{
			Failed.store(true, std::memory_order_relaxed);
			return;
		}
	}
}

bool FStimulusBusConcurrentTest::Validate(const FStimulusLease& Lease, const FStimulusFrameId Id) const
{
	const std::span<const FStimulusEvent> Rows = Lease.GetEvents();
	const std::span<const std::byte> Bytes = Lease.GetPayload();
	return Lease.GetFrame() != nullptr && Lease.GetFrame()->Id == Id && Rows.size() == 1
		&& Rows.front().Input == MakeEvent(Id, 0) && Rows.front().PayloadOffset == 0 && Rows.front().PayloadLength == 1
		&& Bytes.size() == 1 && Bytes.front() == ByteForFrame(Id);
}

void FStimulusBusConcurrentTest::Consume()
{
	FStimulusConsumer Consumer = Bus.GetConsumer();
	FStimulusFrameId Id = 0;
	while (Id < StressFrames && !Failed.load(std::memory_order_relaxed))
	{
		FStimulusLease Lease;
		const EStatus Status = Consumer.TryAcquireNext(Lease);
		if (Status == EStatus::Empty && WaitForPeer())
		{
			continue;
		}
		if (Status != EStatus::Ok || !Validate(Lease, Id))
		{
			Failed.store(true, std::memory_order_relaxed);
			return;
		}
		if (Id % StallInterval == 0)
		{
			std::this_thread::yield();
			if (!Validate(Lease, Id))
			{
				Failed.store(true, std::memory_order_relaxed);
				return;
			}
		}
		++Id;
	}
}

void FStimulusBusConcurrentTest::FillLane(const FStimulusLaneId Lane)
{
	if (Bus.TryEmit(Lane, MakeEvent(0, Lane)) != EStatus::Ok)
	{
		Failed.store(true, std::memory_order_relaxed);
	}
}

bool FStimulusBusConcurrentTest::CheckParallelLanes()
{
	constexpr FStimulusBusConfig Config{2, 1, 0, 2, 2, 0, 2};
	if (Bus.Initialize(Config, Categories) != EStatus::Ok || Bus.BeginFrame(0, 0) != EStatus::Ok)
	{
		return false;
	}
	std::thread First(&FStimulusBusConcurrentTest::FillLane, this, 0);
	std::thread Second(&FStimulusBusConcurrentTest::FillLane, this, 1);
	First.join();
	Second.join();
	if (Failed.load(std::memory_order_relaxed) || Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}
	FStimulusConsumer Consumer = Bus.GetConsumer();
	FStimulusLease Lease;
	return Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetEvents().size() == 2
		&& Lease.GetEvents()[0].Input == MakeEvent(0, 0) && Lease.GetEvents()[1].Input == MakeEvent(0, 1);
}

bool FStimulusBusConcurrentTest::Run()
{
	FStimulusBusConcurrentTest Test;
	constexpr FStimulusBusConfig Config{1, 1, 1, 1, 1, 1, 4};
	if (!Test.CheckParallelLanes() || Test.Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}
	Test.Expires = FClock::now() + Deadline;
	std::thread Consumer(&FStimulusBusConcurrentTest::Consume, &Test);
	for (FStimulusFrameId Id = 0; Id < StressFrames && !Test.Failed.load(std::memory_order_relaxed); ++Id)
	{
		Test.Produce(Id);
	}
	Consumer.join();
	return !Test.Failed.load(std::memory_order_relaxed);
}
} // namespace Nexus::StimulusBus::Tests

int main()
{
	const bool bIsPass = Nexus::StimulusBus::Tests::FStimulusBusConcurrentTest::Run();
	if (!bIsPass)
	{
		std::fputs("Concurrent stimulus fixture failed\n", stderr);
	}
	return bIsPass ? 0 : 1;
}
