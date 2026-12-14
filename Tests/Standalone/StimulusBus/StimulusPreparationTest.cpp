#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <array>
#include <cstdio>

namespace
{
using namespace Nexus::StimulusBus;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
constexpr std::array<FStimulusCategory, 2> Categories{{{1, EStimulusKind::Sound}, {2, EStimulusKind::Light}}};
bool Exercise(FStimulusBus& Bus, std::uint64_t Tick)
{
	FStimulusInput Input; Input.Key = {Tick, {1, 1}, 1, 1, 1};
	Input.Position = {1, 2, 3};
	if (Bus.BeginFrame(Tick, Tick) != EStimulusStatus::Ok || Bus.TryEmit(0, Input) != EStimulusStatus::Ok
		|| Bus.SealFrame() != EStimulusStatus::Ok || Bus.TryPublish() != EStimulusStatus::Ok) { return false; }
	FStimulusLease Lease;
	const auto Status = Bus.GetConsumer().TryAcquireNext(Lease);
	const bool bValid = Status == EStimulusStatus::Ok && Lease.GetEvents().size() == 1
		&& Lease.GetEvents()[0].Input.Position == Input.Position;
	Lease.Release(); return bValid;
}
bool Run()
{
	FStimulusBusConfig Config{2, 3, 17, 6, 4, 31, 2, 5};
	FStimulusPreparationCapacity Capacity;
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FStimulusBus::MeasurePreparation(Config, Categories, Capacity) == EStimulusStatus::Ok
		&& Capacity.RetainedBytes > 0 && Capacity.PeakBytes == Capacity.RetainedBytes
		&& Capacity.AllocationCount > 0 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	auto Duplicate = Categories; Duplicate[1].Id = Duplicate[0].Id;
	auto Unchanged = Capacity; Unchanged.RetainedBytes = 17;
	REQUIRE(FStimulusBus::MeasurePreparation(Config, Duplicate, Unchanged) == EStimulusStatus::InvalidConfig && Unchanged.RetainedBytes == 17);
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		FStimulusBus Bus;
		REQUIRE(Bus.Initialize(Config, Categories) == EStimulusStatus::Ok);
		const auto Preserved = Bus.GetPreparedStorageBytes();
		{
			const Nexus::RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Bus.Initialize(Config, Categories) == EStimulusStatus::AllocationFailure);
		}
		REQUIRE(Bus.GetPreparedStorageBytes() == Preserved && Exercise(Bus, 1));
	}
	FStimulusBus Bus;
	const auto Start = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Bus.Initialize(Config, Categories) == EStimulusStatus::Ok
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start == Capacity.AllocationCount
		&& Bus.GetPreparedStorageBytes() == Capacity.RetainedBytes);
	FStimulusInput Invalid; Invalid.Key = {0, {0, 1}, 1, 1, 1}; Invalid.Count = 0;
	REQUIRE(FStimulusBus::ValidateInput(Invalid, 1, Categories) == EStimulusStatus::InvalidInput && Exercise(Bus, 1));
	REQUIRE(Nexus::AITransport::Tests::AllocationProbe::Calibrate());
	const auto Attempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Nexus::AITransport::Tests::AllocationProbe::Begin();
	bool Passed = true;
	for (std::uint64_t Tick = 2; Tick < 100; ++Tick) { Passed = Passed && Exercise(Bus, Tick) && Bus.GetPreparedStorageBytes() == Capacity.RetainedBytes; }
	const auto Allocated = Nexus::AITransport::Tests::AllocationProbe::End();
	REQUIRE(Passed && Allocated == 0 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	std::printf("stimulus preparation: bytes=%llu allocations=%llu; all cold faults and ordinary/aligned/fallible hot0\n",
		static_cast<unsigned long long>(Capacity.RetainedBytes), static_cast<unsigned long long>(Capacity.AllocationCount));
	return true;
}
}
int main() { return Run() ? 0 : 1; }
