#include "HearingFixtureCategories.h"

#include "HearingBusIntake.h"
#include "HearingFixtureHost.h"
#include "HearingListenerSnapshot.h"
#include "HearingReadyQueue.h"
#include "HearingTerrainGrid.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/Data/Structs/HearingReceptionSnapshot.h"
#include "Hearing/Hearing.h"
#include "Hearing/Reception/HearingReception.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Data/Enums/EStimulusFlag.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include "StimulusBus/StimulusBus.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>

namespace Nexus::Hearing::Tests
{
class FHearingIntegrationTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EHearingFixtureStatus;
	using EBus = StimulusBus::EStimulusStatus;
	static constexpr FHearingCount MaxWorkers = 8;
	static constexpr FHearingCount ExpectedPairs = 8;
	static constexpr FHearingTerrainConfig GridConfig{{-200.0, -200.0, 0.0}, 100.0, 100.0, 4, 4, 1, true};
	static constexpr std::array<FHearingTerrainProfile, 16> Cells{};
	static constexpr FHearingTimeUs Emission = 17;
	static constexpr FHearingTimeUs PublicationUs = 5'000;
	static constexpr FHearingTimeUs DispatchNowUs = 6'000;
	static constexpr std::uint64_t Frame = 12;
	static constexpr FHearingCategoryId High = FHearingFixtureCategories::High.Id;
	static constexpr std::array<FHearingCategoryId, 1> Supported{High};
	static constexpr std::array<StimulusBus::FStimulusCategory, 3> BusCategories{
		{{High, StimulusBus::EStimulusKind::Sound,
			 static_cast<StimulusBus::FStimulusFlags>(StimulusBus::EStimulusFlag::Indoor)},
			{8, StimulusBus::EStimulusKind::Light}, {9, StimulusBus::EStimulusKind::Sound}}};

	[[nodiscard]] static bool PublishFixture(StimulusBus::FStimulusBus& Bus);
	[[nodiscard]] static bool CheckCopiedBatch(const FHearingBusIntake& Intake, const FHearingIntakeStats& Stats);
	[[nodiscard]] static bool CheckFanOut(std::span<const FHearingOwnedSound> Sounds);
	[[nodiscard]] static bool CheckReadyQueue();
	[[nodiscard]] static bool CheckSoundCap();
	[[nodiscard]] static bool CheckPartitions(const FHearingFixtureHost& Host, const FHearingTerrainGrid& Terrain,
		std::span<const FHearingPropagationResult> Scalar, const FHearingListenerSnapshot& Snapshot);
	[[nodiscard]] static bool CheckPropagatedArrivals(std::span<const FHearingWork> Work,
		std::span<const FHearingPropagationResult> Results, const FHearingListenerSnapshot& Snapshot);
	[[nodiscard]] static bool CheckArrivalReception(const FHearingArrival& Near, const FHearingArrival& Far);
	[[nodiscard]] static bool CheckTerrainBinding(FHearingTerrainGrid& Terrain, const FHearingFixtureHost& Host);
	[[nodiscard]] static bool SamePropagation(const FHearingPropagationResult& Left, FHearingPropagationResult Right);
	[[nodiscard]] static bool CheckPairCap(const FHearingQueryRequest& Request);
	static void RunWorker(const FHearingFixtureHost* Host, const FHearingTerrainGrid* Terrain, std::size_t Begin,
		std::span<FHearingPropagationResult> Output, std::atomic<bool>* Failure);
};

bool FHearingIntegrationTest::PublishFixture(StimulusBus::FStimulusBus& Bus)
{
	constexpr StimulusBus::FStimulusBusConfig Config{1, 8, 24, 8, 8, 24, 2, 0};
	if (Bus.Initialize(Config, BusCategories) != EBus::Ok || Bus.BeginFrame(Frame, PublicationUs) != EBus::Ok)
	{
		return false;
	}
	constexpr std::array<std::byte, 3> Payload{std::byte{1}, std::byte{2}, std::byte{3}};
	StimulusBus::FStimulusInput Row;
	Row.Key = {Emission, {1, 1}, High, 0, 1};
	Row.Position = {100.0F, 0.0F, 100.0F};
	Row.Strength = 90.0F;
	Row.Count = 3;
	if (Bus.TryEmit(0, Row, Payload) != EBus::Ok)
	{
		return false;
	}
	++Row.Key.Sequence;
	Row.Strength = 91.0F;
	if (Bus.TryEmit(0, Row, Payload) != EBus::Ok)
	{
		return false;
	}
	++Row.Key.Sequence;
	Row.Flags = static_cast<StimulusBus::FStimulusFlags>(StimulusBus::EStimulusFlag::Indoor);
	if (Bus.TryEmit(0, Row) != EBus::Ok)
	{
		return false;
	}
	++Row.Key.Sequence;
	Row.RoomId = 1;
	Row.Flags = 0;
	if (Bus.TryEmit(0, Row) != EBus::Ok)
	{
		return false;
	}
	Row.RoomId = 0;
	Row.Key.Category = 8;
	Row.Kind = StimulusBus::EStimulusKind::Light;
	if (Bus.TryEmit(0, Row) != EBus::Ok)
	{
		return false;
	}
	Row.Key.Category = 9;
	Row.Kind = StimulusBus::EStimulusKind::Sound;
	return Bus.TryEmit(0, Row) == EBus::Ok && Bus.SealFrame() == EBus::Ok && Bus.TryPublish() == EBus::Ok;
}

bool FHearingIntegrationTest::CheckCopiedBatch(const FHearingBusIntake& Intake, const FHearingIntakeStats& Stats)
{
	const std::span<const FHearingOwnedSound> Sounds = Intake.GetSounds();
	return Stats.Rows == 6 && Stats.Supported == 2 && Stats.Filtered == 4 && Stats.CapacityDropped == 0
		&& Sounds.size() == 2 && Sounds[0].Key == FHearingSoundKey{Frame, 0}
		&& Sounds[1].Key == FHearingSoundKey{Frame, 1} && Sounds[0].Sound.EmissionUs == Emission
		&& Sounds[1].Sound.EmissionUs == Emission && Sounds[0].Sound.Category == High && Sounds[0].Sound.Source.X == 1.0
		&& Sounds[0].Sound.Source.Z == 1.0 && Sounds[0].Sound.SourceDbAtReference == 90.0
		&& Sounds[1].Sound.SourceDbAtReference == 91.0;
}

bool FHearingIntegrationTest::SamePropagation(const FHearingPropagationResult& Left, FHearingPropagationResult Right)
{
	if (Right.TerrainUse == EHearingTerrainUse::CertifiedClear)
	{
		Right.TerrainUse = EHearingTerrainUse::HorizonClear;
	}
	return Left == Right;
}

void FHearingIntegrationTest::RunWorker(const FHearingFixtureHost* const Host, const FHearingTerrainGrid* const Terrain,
	const std::size_t Begin, const std::span<FHearingPropagationResult> Output, std::atomic<bool>* const Failure)
{
	FHearingEvaluationStats Stats;
	if (!Host->EvaluateRange(*Terrain, Begin, Output, Stats))
	{
		Failure->store(true, std::memory_order_relaxed);
	}
}

bool FHearingIntegrationTest::CheckPartitions(const FHearingFixtureHost& Host, const FHearingTerrainGrid& Terrain,
	const std::span<const FHearingPropagationResult> Scalar, const FHearingListenerSnapshot& Snapshot)
{
	constexpr std::array<FHearingCount, 4> Workers{1, 2, 4, MaxWorkers};
	std::array<FHearingPropagationResult, ExpectedPairs> Parallel{};
	for (const FHearingCount Parts : Workers)
	{
		Parallel.fill({});
		std::array<FHearingPropagationResult, ExpectedPairs> Shuffled{};
		std::span<FHearingPropagationResult> ParallelView(Parallel);
		std::span<FHearingPropagationResult> ShuffledView(Shuffled);
		std::atomic<bool> Failure{false};
		std::array<std::jthread, MaxWorkers> Threads;
		for (std::size_t Index = 0; Index < Parts; ++Index)
		{
			// A fixed permutation exercises out-of-order completion independent
			// of the OS schedule in the separate real-thread pass.
			const std::size_t Chunk = (Index * 3U + 1U) % Parts;
			const std::size_t Begin = Scalar.size() * Chunk / Parts;
			const std::size_t End = Scalar.size() * (Chunk + 1U) / Parts;
			FHearingEvaluationStats Stats;
			if (!Host.EvaluateRange(Terrain, Begin, ShuffledView.subspan(Begin, End - Begin), Stats))
			{
				return false;
			}
			Threads[Index] =
				std::jthread(RunWorker, &Host, &Terrain, Begin, ParallelView.subspan(Begin, End - Begin), &Failure);
		}
		for (std::size_t Index = 0; Index < Parts; ++Index)
		{
			Threads[Index].join();
		}
		if (Failure.load(std::memory_order_relaxed) || Parallel != Shuffled
			|| !std::equal(Scalar.begin(), Scalar.end(), Parallel.begin(), SamePropagation))
		{
			return false;
		}
	}
	return CheckPropagatedArrivals(Host.GetWork(), Parallel, Snapshot);
}

bool FHearingIntegrationTest::CheckPropagatedArrivals(const std::span<const FHearingWork> Work,
	const std::span<const FHearingPropagationResult> Results, const FHearingListenerSnapshot& Snapshot)
{
	FHearingReadyQueue Queue;
	Queue.Prepare(ExpectedPairs);
	constexpr FHearingTimeUs NearArrival = Emission + 2'916;
	constexpr FHearingTimeUs NextArrival = Emission + 5'831;
	std::array<FHearingArrival, ExpectedPairs> Output{};
	FHearingArrivalStats Stats;
	return Queue.Push(Work, Results) == EStatus::Ok && Queue.GetSize() == ExpectedPairs
		&& Queue.Release(NearArrival - 1U, Snapshot, Output, Stats) == EStatus::Ok && Stats.Released == 0
		&& Queue.Release(DispatchNowUs, Snapshot, Output, Stats) == EStatus::Ok && Stats.Released == 4
		&& Stats.Stale == 0 && Output[0].Key.Sound == FHearingSoundKey{Frame, 0}
		&& Output[1].Key.Sound == FHearingSoundKey{Frame, 1} && Output[0].Key.Listener == FHearingListenerKey{5, 1}
		&& Output[1].Key.Listener == FHearingListenerKey{5, 1} && Output[0].Result.ArrivalUs == NearArrival
		&& Output[1].Result.ArrivalUs == NearArrival && Output[2].Key.Listener == FHearingListenerKey{9, 1}
		&& Output[3].Key.Listener == FHearingListenerKey{9, 1} && Output[2].Result.ArrivalUs == NextArrival
		&& Output[3].Result.ArrivalUs == NextArrival && Queue.GetSize() == ExpectedPairs - 4U
		&& CheckArrivalReception(Output[0], Output[2]);
}

bool FHearingIntegrationTest::CheckArrivalReception(const FHearingArrival& Near, const FHearingArrival& Far)
{
	constexpr double QuietDb = 40.0;
	constexpr double NearbyNoiseDb = 80.0;
	constexpr double EquipmentLossDb = 10.0;
	constexpr double HearingThresholdDb = 3.0;
	constexpr std::size_t HighBand = static_cast<std::size_t>(EHearingBand::High);
	FHearingReceptionSnapshot Quiet;
	Quiet.SampleTimeUs = Near.Result.ArrivalUs;
	Quiet.EnvironmentDb = QuietDb;
	Quiet.ThresholdDb = HearingThresholdDb;

	// Both slots were released at the first processing tick. The near
	// listener's floor and modifier have changed since physical arrival.
	FHearingReceptionSnapshot NearNow = Quiet;
	NearNow.SampleTimeUs = DispatchNowUs;
	NearNow.RecentSoundsDb = NearbyNoiseDb;
	NearNow.BandModifierDb[HighBand] = EquipmentLossDb;
	FHearingReceptionSnapshot FarNow = Quiet;
	FarNow.SampleTimeUs = DispatchNowUs;
	const std::array<FHearingReceptionSnapshot, 2> ReplayInputs{NearNow, FarNow};
	const FHearingReceptionResult NearResult = FHearingReception::Evaluate(Near.Result, NearNow);
	const FHearingReceptionResult FarResult = FHearingReception::Evaluate(Far.Result, FarNow);
	NearNow = Quiet;

	return Near.Key.Sound == Far.Key.Sound
		&& FHearingReception::Evaluate(Near.Result, NearNow).Status == EHearingReceptionStatus::Heard
		&& NearResult.Status == EHearingReceptionStatus::Masked && NearResult.EffectiveFloorDb == NearbyNoiseDb
		&& FarResult.Status == EHearingReceptionStatus::Heard && FarResult.EffectiveFloorDb == QuietDb
		&& FHearingReception::Evaluate(Near.Result, ReplayInputs.front()) == NearResult
		&& FHearingReception::Evaluate(Far.Result, ReplayInputs.back()) == FarResult;
}

bool FHearingIntegrationTest::CheckPairCap(const FHearingQueryRequest& Request)
{
	FHearingFixtureHost Small;
	FHearingQueryStats Stats;
	Small.Prepare(2, ExpectedPairs - 1U);
	const FHearingQueryRequest First{Request.Hearing, Request.Listeners, Request.Sounds.first(1), true, true};
	return Small.Build(First, Stats) == EStatus::Ok && Small.GetWork().size() == ExpectedPairs / 2U
		&& Small.Build(Request, Stats) == EStatus::PairCap && Stats.EligiblePairs == ExpectedPairs
		&& Stats.BudgetRejectedPairs == ExpectedPairs && Small.GetWork().size() == ExpectedPairs / 2U;
}

bool FHearingIntegrationTest::CheckFanOut(const std::span<const FHearingOwnedSound> Sounds)
{
	const double JustOutside = std::nextafter(81.0, (std::numeric_limits<double>::infinity)());
	const std::array<FHearingListener, 6> Listeners{
		{{{12, 1}, {JustOutside, 0.0, 1.0}}, {{2, 1}, {-79.0, 0.0, 1.0}}, {{7, 1}, {81.0, 0.0, 1.0}},
			{{5, 1}, {1.0, 1.0, 1.0}}, {{8, 1}, {-125.0, 0.0, 1.0}}, {{9, 1}, {1.0, -2.0, 1.0}}}};
	FHearingTerrainGrid Terrain;
	FHearingListenerSnapshot Snapshot;
	FHearing Hearing;
	FHearingConfig Config;
	Config.TerrainPolicy = EHearingTerrainPolicy::RequireComplete;
	if (!Terrain.Prepare(GridConfig, Cells, true) || !Snapshot.Prepare({6, 25.0}, Listeners, Terrain)
		|| Hearing.Initialize(Config, FHearingFixtureCategories::Mixed) != EHearingStatus::Ok)
	{
		return false;
	}

	FHearingFixtureHost Linear;
	FHearingFixtureHost Buckets;
	Linear.Prepare(2, ExpectedPairs);
	Buckets.Prepare(2, ExpectedPairs);
	FHearingQueryStats LS;
	FHearingQueryStats BS;
	const FHearingQueryRequest Request{Hearing, Snapshot, Sounds, true, true};
	if (Linear.Build({Hearing, Snapshot, Sounds, false, false}, LS) != EStatus::Ok
		|| Buckets.Build(Request, BS) != EStatus::Ok || LS.EligiblePairs != ExpectedPairs
		|| BS.EligiblePairs != ExpectedPairs || BS.OutOfRangePairs != LS.OutOfRangePairs
		|| BS.ExactRangeChecks >= LS.ExactRangeChecks || BS.BucketsCulled == 0 || !CheckPairCap(Request))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < ExpectedPairs; ++Index)
	{
		if (Linear.GetWork()[Index].Key != Buckets.GetWork()[Index].Key)
		{
			return false;
		}
	}
	std::array<FHearingPropagationResult, ExpectedPairs> Baseline{};
	FHearingEvaluationStats Eval;
	return Linear.EvaluateRange(Terrain, 0, Baseline, Eval) && Eval.TerrainLookups == ExpectedPairs
		&& Eval.Produced == ExpectedPairs && Baseline[1].ArrivalUs == Emission + 2'916
		&& CheckPartitions(Buckets, Terrain, Baseline, Snapshot) && CheckTerrainBinding(Terrain, Buckets);
}

bool FHearingIntegrationTest::CheckTerrainBinding(FHearingTerrainGrid& Terrain, const FHearingFixtureHost& Host)
{
	FHearingTerrainGrid Other;
	FHearingEvaluationStats Eval;
	constexpr FHearingPosition Listener{1.0, 1.0, 1.0};
	constexpr FHearingPosition Source{0.0, 0.0, 1.0};
	const FHearingTerrainCell Token = Terrain.Lookup(Listener);
	std::array<FHearingPropagationResult, 1> Output{};
	return Other.Prepare(GridConfig, Cells, true) && !Host.EvaluateRange(Other, 0, Output, Eval)
		&& Other.Sample(Token, Source, Listener, false).Terrain.Quality == EHearingTerrainQuality::Missing
		&& Terrain.Prepare(GridConfig, Cells, true) && !Host.EvaluateRange(Terrain, 0, Output, Eval)
		&& Terrain.Sample(Token, Source, Listener, false).Terrain.Quality == EHearingTerrainQuality::Missing
		&& Output.front().Status == EHearingStatus::Uninitialized;
}

bool FHearingIntegrationTest::CheckReadyQueue()
{
	using FWork = FHearingWork;
	constexpr std::array<FWork, 4> Work{
		{{{{13, 0}, {5, 1}}, 0, 0}, {{{12, 1}, {9, 1}}, 0, 0}, {{{12, 1}, {2, 1}}, 0, 0}, {{{12, 0}, {7, 1}}, 0, 0}}};
	constexpr std::array<FHearingListener, 4> Current{{{{2, 2}, {}}, {{5, 1}, {}}, {{7, 1}, {}}, {{9, 1}, {}}}};
	constexpr FHearingTimeUs Arrival = 20;
	constexpr FHearingPropagationResult Result{
		EHearingStatus::Ok, EHearingTerrainUse::Flat, Arrival, 25.0, EHearingBand::High};
	constexpr std::array<FHearingPropagationResult, 4> Results{Result, Result, Result, Result};
	FHearingTerrainGrid Terrain;
	FHearingListenerSnapshot Snapshot;
	FHearingReadyQueue Queue;
	Queue.Prepare(4);
	std::array<FHearingArrival, 3> Output{};
	FHearingArrivalStats Stats;
	return Snapshot.Prepare({4, 1.0}, Current, Terrain) && Queue.Push(Work, Results) == EStatus::Ok
		&& Queue.Push(Work, Results) == EStatus::QueueCap && Queue.GetOverflowGroups() == 1 && Queue.GetSize() == 4
		&& Queue.Release(Arrival - 1, Snapshot, Output, Stats) == EStatus::Ok && Stats.Released == 0
		&& Queue.GetSize() == 4
		&& Queue.Release(Arrival, Snapshot, std::span<FHearingArrival>(Output).first(2), Stats)
			   == EStatus::OutputTooSmall
		&& Output[0].Result.Status == EHearingStatus::Uninitialized && Queue.GetSize() == 4
		&& Queue.Release(Arrival + 5, Snapshot, Output, Stats) == EStatus::Ok && Queue.GetSize() == 0
		&& Stats.Released == 3 && Stats.Stale == 1 && Output[0].Result.ArrivalUs == Arrival
		&& Output[0].Key == Work[3].Key && Output[1].Key == Work[1].Key && Output[2].Key == Work[0].Key;
}

bool FHearingIntegrationTest::CheckSoundCap()
{
	StimulusBus::FStimulusBus Bus;
	FHearingBusIntake Intake;
	if (!PublishFixture(Bus) || !Intake.Prepare(1, Supported))
	{
		return false;
	}
	StimulusBus::FStimulusConsumer Consumer = Bus.GetConsumer();
	FHearingIntakeStats Stats;
	return Intake.CopyNext(Consumer, Stats) == EStatus::SoundCap && Stats.CapacityDropped == 2
		&& Intake.GetSounds().empty() && Intake.CopyNext(Consumer, Stats) == EStatus::Empty;
}

bool FHearingIntegrationTest::Run()
{
	StimulusBus::FStimulusBus Bus;
	FHearingBusIntake Intake;
	if (!PublishFixture(Bus) || !Intake.Prepare(2, Supported))
	{
		return false;
	}
	StimulusBus::FStimulusConsumer Consumer = Bus.GetConsumer();
	FHearingIntakeStats Stats;
	if (Intake.CopyNext(Consumer, Stats) != EStatus::Ok || !CheckCopiedBatch(Intake, Stats))
	{
		return false;
	}
	// The second publish rotates back onto the leased slot before dispatch.
	for (std::uint64_t Id = Frame + 1; Id <= Frame + 2; ++Id)
	{
		if (Bus.BeginFrame(Id, DispatchNowUs) != EBus::Ok || Bus.SealFrame() != EBus::Ok
			|| Bus.TryPublish() != EBus::Ok)
		{
			return false;
		}
	}
	return CheckCopiedBatch(Intake, Stats) && CheckFanOut(Intake.GetSounds()) && CheckReadyQueue() && CheckSoundCap();
}
} // namespace Nexus::Hearing::Tests

int main()
{
	const bool bIsPass = Nexus::Hearing::Tests::FHearingIntegrationTest::Run();
	if (!bIsPass)
	{
		std::fputs("Hearing bus, partition or ready queue fixture failed\n", stderr);
	}
	return bIsPass ? 0 : 1;
}
