#include "HfsmParkingHost.h"

#include "Hfsm/HfsmRuntime.h"

#if defined(NEXUSHFSM_BENCH_BATCH)
#include "Hfsm/HfsmReadyFilter.h"
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace Nexus::HFSM::Tests
{
class FHfsmParkingBenchmark
{
public:
	static bool Run();

private:
	static constexpr std::size_t Samples = 31;
	static constexpr std::size_t SlotsPerSample = 131072;
	static constexpr std::size_t LargeAgentCount = 1024;
	static constexpr std::size_t WakeStride = 16;
	static constexpr FHfsmEventMask Wake = 1;
	static constexpr FHfsmEventMask Unrelated = 2;
	static constexpr std::size_t MaskWidth = 64;
	using FClock = std::chrono::steady_clock;

	static bool Measure(const char* Label, std::size_t Count, bool bIsWaiting, bool bHasSparseWakes);
	static void Enter(void*, const FHfsmTaskArgs&) noexcept {}
	static void Exit(void*, const FHfsmTaskArgs&, EHfsmExitReason) noexcept {}
	static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs&) noexcept;
	bool Initialize(const FHfsmProgram& Program, bool bIsWaiting, bool bHasSparseWakes);
	void RunSweep() noexcept;
	bool Finish(std::size_t ExpectedTicks) noexcept;

	explicit FHfsmParkingBenchmark(std::size_t Count);
	std::vector<FHfsmParkingHost> Hosts;
	std::vector<std::unique_ptr<FHfsmInstance>> Instances;
	std::vector<FHfsmEventMask> Events;
#if defined(NEXUSHFSM_BENCH_BATCH)
	std::vector<FHfsmEventMask> Interests;
	std::vector<FHfsmReadyMask> MustStep;
#endif
};

FHfsmParkingBenchmark::FHfsmParkingBenchmark(const std::size_t Count)
	: Hosts(Count)
	, Events(Count)
#if defined(NEXUSHFSM_BENCH_BATCH)
	, Interests(Count)
	, MustStep((Count + MaskWidth - 1) / MaskWidth)
#endif
{
	Instances.reserve(Count);
}

FHfsmTaskResult FHfsmParkingBenchmark::Tick(void* Context, const FHfsmTaskArgs&) noexcept
{
	FHfsmParkingHost& Host = *static_cast<FHfsmParkingHost*>(Context);
	++Host.Ticks;
	return Host.TickResult;
}

bool FHfsmParkingBenchmark::Initialize(const FHfsmProgram& Program, const bool bIsWaiting, const bool bHasSparseWakes)
{
	for (std::size_t Index = 0; Index < Events.size(); ++Index)
	{
		FHfsmParkingHost& Host = Hosts[Index];
		Host.TickResult = bIsWaiting ? FHfsmTaskResult{EHfsmTaskStatus::Waiting, Wake} : FHfsmTaskResult{};
		Events[Index] = bHasSparseWakes && Index % WakeStride == 0 ? Wake : Unrelated;
		Instances.push_back(std::make_unique<FHfsmInstance>(Program.GetRequiredBindingCount()));
		FHfsmInstance& Instance = *Instances.back();
		const FHfsmResult Started = FHfsmRuntime::Start(Program, Instance, &Host);
		const FHfsmResult Warmed = FHfsmRuntime::Step(Instance, 0);
		const EHfsmStatus Expected = bIsWaiting ? EHfsmStatus::Waiting : EHfsmStatus::Running;
		if (Started.ActiveLeaf != 0 || Warmed.Status != Expected || Host.Ticks != 1)
		{
			return false;
		}
#if defined(NEXUSHFSM_BENCH_BATCH)
		if (bIsWaiting)
		{
			Interests[Index] = Instance.GetParkedEventMask().value();
		}
		else
		{
			MustStep[Index / MaskWidth] |= FHfsmReadyMask{1} << (Index % MaskWidth);
		}
#endif
	}
	return true;
}

void FHfsmParkingBenchmark::RunSweep() noexcept
{
#if defined(NEXUSHFSM_BENCH_BATCH)
	for (std::size_t Offset = 0; Offset < Instances.size(); Offset += MaskWidth)
	{
		const std::size_t Count = std::min(MaskWidth, Instances.size() - Offset);
		const FHfsmReadinessBatch Batch{std::span{Interests}.subspan(Offset, Count),
			std::span{Events}.subspan(Offset, Count), MustStep[Offset / MaskWidth]};
		FHfsmReadyMask Ready = FHfsmReadyFilter::GetReadyMask(Batch).value();
		while (Ready != 0)
		{
			const std::size_t Lane = static_cast<std::size_t>(std::countr_zero(Ready));
			const std::size_t Index = Offset + Lane;
			FHfsmInstance& Instance = *Instances[Index];
			const FHfsmResult Result = FHfsmRuntime::Step(Instance, Events[Index]);
			const FHfsmReadyMask Bit = FHfsmReadyMask{1} << Lane;
			if (Result.Status == EHfsmStatus::Waiting)
			{
				Interests[Index] = Instance.GetParkedEventMask().value();
				MustStep[Offset / MaskWidth] &= ~Bit;
			}
			else
			{
				MustStep[Offset / MaskWidth] |= Bit;
			}
			Ready &= Ready - 1;
		}
	}
#else
	for (std::size_t Index = 0; Index < Instances.size(); ++Index)
	{
		static_cast<void>(FHfsmRuntime::Step(*Instances[Index], Events[Index]));
	}
#endif
}

bool FHfsmParkingBenchmark::Finish(const std::size_t ExpectedTicks) noexcept
{
	std::size_t ActualTicks = 0;
	bool bStopped = true;
	for (std::size_t Index = 0; Index < Instances.size(); ++Index)
	{
		ActualTicks += Hosts[Index].Ticks;
		bStopped &= FHfsmRuntime::Stop(*Instances[Index]).Status == EHfsmStatus::Idle;
	}
	return bStopped && ActualTicks == ExpectedTicks;
}

bool FHfsmParkingBenchmark::Measure(
	const char* Label, const std::size_t Count, const bool bIsWaiting, const bool bHasSparseWakes)
{
	constexpr std::array<FHfsmState, 1> States{{{FHfsmLimits::InvalidId, FHfsmLimits::InvalidId, 0, 1}}};
	constexpr std::array<FHfsmTaskBinding, 1> Bindings{{{0}}};
	constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
	FHfsmProgram Program;
	if (Program.Prepare({States, Bindings, Tasks, {}, {}}).Error != EHfsmValidationError::None)
	{
		return false;
	}

	FHfsmParkingBenchmark Benchmark{Count};
	if (!Benchmark.Initialize(Program, bIsWaiting, bHasSparseWakes))
	{
		return false;
	}

	const std::size_t Sweeps = SlotsPerSample / Count;
	std::array<double, Samples> Times{};
	for (double& Time : Times)
	{
		const FClock::time_point Start = FClock::now();
		for (std::size_t Sweep = 0; Sweep < Sweeps; ++Sweep)
		{
			Benchmark.RunSweep();
		}
		Time = std::chrono::duration<double, std::nano>(FClock::now() - Start).count()
			 / static_cast<double>(Sweeps * Count);
	}
	const std::size_t ReadyPerSweep = !bIsWaiting ? Count : bHasSparseWakes ? (Count + WakeStride - 1) / WakeStride : 0;
	if (!Benchmark.Finish(Count + ReadyPerSweep * Sweeps * Samples))
	{
		return false;
	}

	std::ranges::sort(Times);
	constexpr std::size_t P95Index = (Samples * 95 + 99) / 100 - 1;
	std::printf("%s agents=%zu median_ns=%.3f p95_ns=%.3f\n", Label, Count, Times[Samples / 2], Times[P95Index]);
	return true;
}

bool FHfsmParkingBenchmark::Run()
{
	for (const std::size_t Count : {std::size_t{1}, LargeAgentCount})
	{
		if (!Measure("runnable", Count, false, false) || !Measure("parked-miss", Count, true, false)
			|| !Measure("parked-wake", Count, true, true))
		{
			return false;
		}
	}
	return true;
}
}

int main()
{
	return Nexus::HFSM::Tests::FHfsmParkingBenchmark::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
