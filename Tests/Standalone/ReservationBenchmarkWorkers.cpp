#include "ReservationBenchmark.h"

#include <algorithm>
#include <array>
#include <thread>

namespace Nexus::Reservations::Tests
{
void FReservationBenchmarkWorker::Run() noexcept
{
	Ready->count_down();
	Start->wait();
	Execute();
	Done->count_down();
}

void FReservationBenchmarkWorker::Execute() noexcept
{
	constexpr std::uint16_t ResourceKind = 1;
	constexpr std::uint64_t LeaseTicks = 16;
	const FReservationOwner Owner{static_cast<std::uint64_t>(Token.Index) + 1, 1};
	for (std::size_t Index = 0; Index < Iterations; ++Index)
	{
		const std::uint64_t Id = static_cast<std::uint64_t>((FirstResource + Index) % ResourceCount) + 1;
		FReservationHandle Handle{};
		const EReservationStatus Claim = Table->TryClaim({{ResourceKind, Id}, Owner, LeaseTicks, 0, Token}, Handle);
		if (Claim == EReservationStatus::Acquired || Claim == EReservationStatus::AlreadyOwned)
		{
			const EReservationStatus Release = Table->Release({Handle, Owner, Token});
			if (Release != EReservationStatus::Success && Release != EReservationStatus::Contention
				&& Release != EReservationStatus::ScratchExhausted)
			{
				bIsSuccessful = false;
				return;
			}
		}
		else if (Claim != EReservationStatus::Full && Claim != EReservationStatus::Contention
				 && Claim != EReservationStatus::ScratchExhausted)
		{
			bIsSuccessful = false;
			return;
		}
	}
}

bool FReservationBenchmark::RunParallelSample(FReservationTable& Table, FReservationBenchmarkRow& Row,
	FReservationBenchmarkRow& Reconcile, const std::size_t Sample)
{
	const std::uint64_t Tick = static_cast<std::uint64_t>(Sample + 1) * (LongLease + ShortLease);
	std::array<FReservationWorker, MaximumWorkers> Tokens{};
	if (Table.BeginTick(Tick) != EReservationStatus::Success
		|| Table.BeginWorkerPhase(std::span{Tokens}.first(Row.WorkerCount)) != EReservationStatus::Success)
	{
		return false;
	}
	std::array<FReservationBenchmarkWorker, MaximumWorkers> Workers{};
	std::array<std::jthread, MaximumWorkers> Threads{};
	const std::ptrdiff_t WorkerCount = static_cast<std::ptrdiff_t>(Row.WorkerCount);
	std::latch Ready(WorkerCount);
	std::latch Start(1);
	std::latch Done(WorkerCount);
	try
	{
		for (std::size_t Index = 0; Index < Row.WorkerCount; ++Index)
		{
			Workers[Index] = {&Table, Tokens[Index], &Ready, &Start, &Done, Index % Row.ResourceCount,
				Row.ResourceCount, ParallelIterations, true};
			Threads[Index] = std::jthread(&FReservationBenchmarkWorker::Run, &Workers[Index]);
		}
	}
	catch (...)
	{
		// Release the threads already created before waiting for them to exit.
		Start.count_down();
		for (std::jthread& Thread : Threads)
		{
			if (Thread.joinable())
			{
				Thread.join();
			}
		}
		const EReservationStatus Closed = Table.EndWorkerPhase();
		static_cast<void>(Closed);
		return false;
	}
	Ready.wait();
	const FClock::time_point StartWork = FClock::now();
	Start.count_down();
	Done.wait();
	Row.NanosecondsPerOperation[Sample] = Elapsed(StartWork, Row.OperationsPerSample);
	for (std::size_t Index = 0; Index < Row.WorkerCount; ++Index)
	{
		Threads[Index].join();
	}
	const FClock::time_point StartReconcile = FClock::now();
	const EReservationStatus Closed = Table.EndWorkerPhase();
	Reconcile.NanosecondsPerOperation[Sample] = Elapsed(StartReconcile, 1);
	if (Closed != EReservationStatus::Success)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Row.WorkerCount; ++Index)
	{
		FReservationWorkerStats Stats{};
		if (!Workers[Index].bIsSuccessful
			|| Table.GetWorkerStats(static_cast<std::uint32_t>(Index), Stats) != EReservationStatus::Success)
		{
			return false;
		}
		Row.PublicationRetries += Stats.PublicationRetries;
		Row.ContentionFailures += Stats.ContentionFailures;
		Row.ScratchFailures += Stats.ScratchFailures;
		Row.ScratchHighWaterSlots =
			std::max(Row.ScratchHighWaterSlots, static_cast<std::size_t>(Stats.ScratchHighWaterSlots));
	}
	return true;
}

bool FReservationBenchmark::RunParallel(const std::uint32_t WorkerCount, const bool bIsMixed)
{
	const std::uint32_t ResourceCount = bIsMixed ? MixedResources : 1;
	const std::uint32_t SlotsPerResource = bIsMixed ? MaximumCapacity : 1;
	std::array<FReservationResourceDefinition, MixedResources> Resources{};
	for (std::uint32_t Index = 0; Index < ResourceCount; ++Index)
	{
		const std::uint32_t Capacity = bIsMixed ? 1U << (Index % 4) : 1U;
		Resources[Index] = {Key(Index), Capacity};
	}
	FReservationConfig Settings = Config(ResourceCount, SlotsPerResource);
	Settings.Mode = EReservationMode::Parallel;
	Settings.WorkerCount = WorkerCount;
	// Each timed iteration can publish one claim and one release of a full record.
	Settings.ScratchSlotsPerWorker = 2 * ParallelIterations * SlotsPerResource;
	FReservationTable Table;
	if (Table.Initialize(Settings, std::span{Resources}.first(ResourceCount)) != EReservationStatus::Success)
	{
		return false;
	}
	FReservationBenchmarkRow Claim{};
	Claim.Workload = bIsMixed ? "mixed_capacity_workers" : "hot_resource_workers";
	Claim.ResourceCount = ResourceCount;
	Claim.WorkerCount = WorkerCount;
	Claim.OperationsPerSample = WorkerCount * ParallelIterations;
	Claim.ScratchSlotsPerWorker = Settings.ScratchSlotsPerWorker;
	Claim.StorageBytes = Table.GetEstimatedStorageBytes();
	FReservationBenchmarkRow Reconcile{};
	Reconcile.Workload = bIsMixed ? "mixed_capacity_reconcile" : "hot_resource_reconcile";
	Reconcile.ResourceCount = ResourceCount;
	Reconcile.WorkerCount = WorkerCount;
	Reconcile.OperationsPerSample = 1;
	Reconcile.ScratchSlotsPerWorker = Settings.ScratchSlotsPerWorker;
	Reconcile.StorageBytes = Claim.StorageBytes;
	for (std::size_t Sample = 0; Sample < FReservationBenchmarkRow::SampleCount; ++Sample)
	{
		if (!RunParallelSample(Table, Claim, Reconcile, Sample))
		{
			return false;
		}
	}
	Print(Claim);
	Print(Reconcile);
	return true;
}
}
