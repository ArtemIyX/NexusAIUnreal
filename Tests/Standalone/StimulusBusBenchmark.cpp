#include "StimulusBus/Frame/StimulusBusState.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace Nexus::StimulusBus::Tests
{
class FStimulusBusBenchmark
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EStimulusStatus;
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t Samples = 257;
	static constexpr FStimulusFrameId WarmupFrames = 16;
	static constexpr FStimulusCount LargePayload = 64;
	static constexpr FStimulusCount MaxMixedPayload = 128;
	static constexpr FStimulusTime MixedFrameUs = 16'000;
	static constexpr FStimulusCount MixedCandidates = 2'048;
	static constexpr FStimulusCount MixedOutputBytes = 32 * 1'024;
	static constexpr FStimulusCount MixedPressureBytes = 8 * 1'024;
	static constexpr FStimulusCount SmallPayload = 4;
	static constexpr std::uint32_t Seed = 0x7E1A5;
	static constexpr std::string_view Steady = "steady";
	static constexpr std::string_view Burst = "burst";
	static constexpr std::string_view Heavy = "payload-heavy";
	static constexpr std::string_view Overflow = "overflow";
	static constexpr std::string_view Stalled = "stalled-reader";
	static constexpr std::string_view Mixed = "mixed";
	static constexpr std::string_view MixedOverflow = "mixed-overflow";
	static constexpr std::string_view MixedByteOverflow = "mixed-byte-overflow";
	static constexpr std::array<std::string_view, 8> Histories{
		Steady, Burst, Heavy, Overflow, Stalled, Mixed, MixedOverflow, MixedByteOverflow};
	static constexpr std::array<const char*, 6> Stages{"emit", "seal", "publish", "acquire", "release", "full-check"};
	static constexpr std::array<FStimulusCategory, 2> Categories{
		{{1, EStimulusKind::Sound, 0, 0, 0}, {2, EStimulusKind::Sound, 0, 0, 1}}};
	using FStageTimes = std::array<double, Stages.size()>;
	using FSampleSet = std::array<FStageTimes, Samples>;

	explicit FStimulusBusBenchmark(FStimulusCount Cap, FStimulusLaneId Lanes, std::string_view History);
	[[nodiscard]] bool RunCase();
	[[nodiscard]] bool Sample(FStageTimes& Times);
	[[nodiscard]] bool Gather(FStageTimes& Times);
	[[nodiscard]] bool EmitFrame();
	void PrepareFrame();
	void Report(FSampleSet& Timings) const;
	[[nodiscard]] std::size_t GetConfiguredBytes() const;
	[[nodiscard]] static double Elapsed(FClock::time_point Start);
	[[nodiscard]] static double Percentile(const std::array<double, Samples>& Sorted, std::size_t Percent);

	FStimulusBus Bus;
	FStimulusConsumer Consumer;
	FStimulusBusConfig Config;
	std::string_view History;
	std::mt19937 Random{Seed};
	std::vector<FStimulusInput> Inputs;
	std::array<std::byte, MaxMixedPayload> Payload{};
	std::vector<FStimulusCount> PayloadLengths;
	FStimulusTime PublicationTimeUs = 0;
	bool bIsMixed = false;
	FStimulusFrameId NextFrame = 0;
	FStimulusFrameId NextRead = 0;
	FStimulusCount QueueDepth = 0;
	FStimulusCount PeakDepth = 0;
	std::uint64_t Delivered = 0;
	std::uint64_t DroppedEvents = 0;
	std::uint64_t DroppedBytes = 0;
	std::uint64_t Checksum = 0;
};

FStimulusBusBenchmark::FStimulusBusBenchmark(
	const FStimulusCount Cap, const FStimulusLaneId Lanes, const std::string_view InHistory)
	: Consumer(Bus.GetConsumer())
	, History(InHistory)
{
	Config.WriterLanes = Lanes;
	bIsMixed = History == Mixed || History == MixedOverflow || History == MixedByteOverflow;
	Config.CandidateEvents = bIsMixed ? MixedCandidates : Cap * 2U;
	Config.EventsPerLane = Config.CandidateEvents / Lanes;
	Config.BytesPerLane = Config.EventsPerLane * (bIsMixed ? MaxMixedPayload : LargePayload);
	Config.OutputEvents = Cap;
	Config.OutputBytes = bIsMixed ? MixedOutputBytes : Cap * SmallPayload;
	if (History == MixedByteOverflow)
	{
		Config.OutputBytes = MixedPressureBytes;
	}
	Inputs.reserve(Config.CandidateEvents);
	PayloadLengths.reserve(Config.CandidateEvents);
}

double FStimulusBusBenchmark::Elapsed(const FClock::time_point Start)
{
	return std::chrono::duration<double, std::micro>(FClock::now() - Start).count();
}

double FStimulusBusBenchmark::Percentile(const std::array<double, Samples>& Sorted, const std::size_t Percent)
{
	constexpr std::size_t FullPercent = 100;
	return Sorted[(Samples * Percent + FullPercent - 1) / FullPercent - 1];
}

void FStimulusBusBenchmark::PrepareFrame()
{
	const FStimulusCount Cap = Config.OutputEvents;
	FStimulusCount Rows = Cap;
	if (History == Steady)
	{
		Rows = Cap / 2;
	}
	if (History == Burst || History == Overflow)
	{
		constexpr FStimulusFrameId BurstEvery = 8;
		Rows = History == Overflow || NextFrame % BurstEvery == 0 ? Config.CandidateEvents : Cap / 2;
	}
	if (History == MixedOverflow || History == MixedByteOverflow)
	{
		Rows = Config.CandidateEvents;
	}
	PublicationTimeUs = bIsMixed ? (NextFrame + 1U) * MixedFrameUs : NextFrame;
	const std::size_t PayloadCapacity = bIsMixed ? MaxMixedPayload : LargePayload;
	for (std::byte& Byte : std::span<std::byte>(Payload).first(PayloadCapacity))
	{
		Byte = static_cast<std::byte>(Random() & 0xFFU);
	}

	Inputs.resize(Rows);
	PayloadLengths.resize(Rows);
	for (FStimulusSequence Index = 0; Index < Rows; ++Index)
	{
		FStimulusInput& Input = Inputs[Index];
		Input.Key = {NextFrame, {static_cast<std::uint32_t>(Random() & 0xFFU), 1U},
			static_cast<FStimulusCategoryId>(1U + Random() % Categories.size()), Index, 1U};
		Input.Strength = static_cast<float>(Random() & 0xFFU);
		PayloadLengths[Index] = History == Heavy ? LargePayload : SmallPayload;
		if (bIsMixed)
		{
			Input.Key.SimTimeUs = PublicationTimeUs - Random() % MixedFrameUs;
			PayloadLengths[Index] = static_cast<FStimulusCount>(Random() % (MaxMixedPayload + 1U));
		}
	}
}

bool FStimulusBusBenchmark::EmitFrame()
{
	for (FStimulusLaneId Index = 0; Index < Inputs.size(); ++Index)
	{
		const std::span<const std::byte> Bytes(Payload.data(), PayloadLengths[Index]);
		if (Bus.TryEmit(Index % Config.WriterLanes, Inputs[Index], Bytes) != EStatus::Ok)
		{
			return false;
		}
	}
	return true;
}

bool FStimulusBusBenchmark::Gather(FStageTimes& Times)
{
	FStimulusLease Lease;
	const FClock::time_point Acquire = FClock::now();
	const EStatus Result = Consumer.TryAcquireNext(Lease);
	Times[3] = Elapsed(Acquire);
	if (Result != EStatus::Ok || Lease.GetFrame()->Id != NextRead)
	{
		return false;
	}

	// Stalled delivery lags publication, so account by frame ID.
	if (NextRead >= WarmupFrames)
	{
		const std::span<const FStimulusEvent> Rows = Lease.GetEvents();
		const std::span<const std::byte> Bytes = Lease.GetPayload();
		const FStimulusFrameStats& Stats = Lease.GetFrame()->Stats;
		Delivered += Rows.size();
		DroppedEvents += Stats.DroppedForEventCap;
		DroppedBytes += Stats.DroppedForByteCap;
		Checksum += NextRead + Rows.size() + Bytes.size();
		for (const FStimulusEvent& Row : Rows)
		{
			Checksum = Checksum * 31U + Row.Input.Key.Sequence + Row.PayloadOffset;
		}
		if (!Bytes.empty())
		{
			Checksum += std::to_integer<std::uint64_t>(Bytes.front()) + std::to_integer<std::uint64_t>(Bytes.back());
		}
	}

	const FClock::time_point Release = FClock::now();
	Lease.Release();
	Times[4] = Elapsed(Release);
	--QueueDepth;
	++NextRead;
	return true;
}

bool FStimulusBusBenchmark::Sample(FStageTimes& Times)
{
	PrepareFrame();
	if (Bus.BeginFrame(NextFrame, PublicationTimeUs) != EStatus::Ok)
	{
		return false;
	}
	const FClock::time_point Emit = FClock::now();
	const bool bIsEmitted = EmitFrame();
	Times[0] = Elapsed(Emit);
	const FClock::time_point Seal = FClock::now();
	const EStatus Sealed = Bus.SealFrame();
	Times[1] = Elapsed(Seal);
	if (!bIsEmitted || Sealed != EStatus::Ok)
	{
		return false;
	}

	if (QueueDepth == Config.RingSlots)
	{
		const FClock::time_point Full = FClock::now();
		const EStatus Pressure = Bus.TryPublish();
		Times[5] = Elapsed(Full);
		if (Pressure != EStatus::RingFull || !Gather(Times))
		{
			return false;
		}
	}

	const FClock::time_point Publish = FClock::now();
	const EStatus Published = Bus.TryPublish();
	Times[2] = Elapsed(Publish);
	if (Published != EStatus::Ok)
	{
		return false;
	}

	++NextFrame;
	++QueueDepth;
	PeakDepth = (std::max)(PeakDepth, QueueDepth);
	return History == Stalled || Gather(Times);
}

std::size_t FStimulusBusBenchmark::GetConfiguredBytes() const
{
	const std::size_t LaneBytes =
		sizeof(FStimulusLane) + Config.EventsPerLane * sizeof(FStimulusLaneRow) + Config.BytesPerLane;
	const std::size_t ArenaBytes = Config.OutputEvents * sizeof(FStimulusEvent) + Config.OutputBytes
								 + Config.AmbientOperations * sizeof(FAmbientMessage);
	return sizeof(FStimulusBus) + sizeof(FStimulusBusState) + Config.WriterLanes * LaneBytes
		 + Config.CandidateEvents
			   * (sizeof(FStimulusCandidate) + sizeof(FStimulusRankedCandidate) + sizeof(std::uint8_t))
		 + sizeof(Categories) + (Config.RingSlots + 1U) * ArenaBytes + Config.RingSlots * sizeof(FStimulusBatch);
}

void FStimulusBusBenchmark::Report(FSampleSet& Timings) const
{
	const std::size_t Count = History == Stalled ? Stages.size() : Stages.size() - 1U;
	for (std::size_t Stage = 0; Stage < Count; ++Stage)
	{
		std::array<double, Samples> Ordered{};
		double Total = 0.0;
		for (std::size_t Index = 0; Index < Samples; ++Index)
		{
			Ordered[Index] = Timings[Index][Stage];
			Total += Ordered[Index];
		}
		std::sort(Ordered.begin(), Ordered.end());
		std::printf("%.*s,%u,%u,%s,%zu,%.4f,%.4f,%.4f,%.4f,%.4f,%zu,%u,%llu,%llu,%llu,%llu\n",
			static_cast<int>(History.size()), History.data(), Config.OutputEvents, Config.WriterLanes, Stages[Stage],
			Samples, Total / Samples, Percentile(Ordered, 50), Percentile(Ordered, 95), Percentile(Ordered, 99),
			Ordered.back(), GetConfiguredBytes(), PeakDepth, static_cast<unsigned long long>(Delivered),
			static_cast<unsigned long long>(DroppedEvents), static_cast<unsigned long long>(DroppedBytes),
			static_cast<unsigned long long>(Checksum));
	}
}

bool FStimulusBusBenchmark::RunCase()
{
	if (Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}
	for (FStimulusFrameId Index = 0; Index < WarmupFrames; ++Index)
	{
		FStageTimes Unmeasured{};
		if (!Sample(Unmeasured))
		{
			return false;
		}
	}

	FSampleSet Timings{};
	for (FStageTimes& SampleTimes : Timings)
	{
		if (!Sample(SampleTimes))
		{
			return false;
		}
	}
	while (QueueDepth != 0)
	{
		FStageTimes Unmeasured{};
		if (!Gather(Unmeasured))
		{
			return false;
		}
	}
	Report(Timings);
	return NextRead == NextFrame;
}

bool FStimulusBusBenchmark::Run()
{
	constexpr std::array<FStimulusCount, 3> Caps{128, 256, 512};
	constexpr std::array<FStimulusLaneId, 4> Lanes{1, 2, 4, 8};
	std::puts("history,event_cap,lanes,stage,samples,mean_us,p50_us,p95_us,p99_us,max_us,"
			  "configured_bytes,peak_queue_depth,delivered,event_drops,byte_drops,checksum");
	for (const std::string_view History : Histories)
	{
		for (const FStimulusCount Cap : Caps)
		{
			for (const FStimulusLaneId LaneCount : Lanes)
			{
				FStimulusBusBenchmark Benchmark(Cap, LaneCount, History);
				if (!Benchmark.RunCase())
				{
					std::fprintf(stderr, "Benchmark failed %.*s cap=%u lanes=%u\n", static_cast<int>(History.size()),
						History.data(), Cap, LaneCount);
					return false;
				}
			}
		}
	}
	return true;
}
} // namespace Nexus::StimulusBus::Tests

int main()
{
	return Nexus::StimulusBus::Tests::FStimulusBusBenchmark::Run() ? 0 : 1;
}
