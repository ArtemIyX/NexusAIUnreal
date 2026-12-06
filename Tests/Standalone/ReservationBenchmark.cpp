#include "ReservationBenchmark.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <thread>

namespace Nexus::Reservations::Tests
{
FReservationKey FReservationBenchmark::Key(const std::size_t Index) noexcept
{
	return {ResourceKind, static_cast<std::uint64_t>(Index) + 1};
}

FReservationOwner FReservationBenchmark::Owner(const std::size_t Index) noexcept
{
	return {static_cast<std::uint64_t>(Index) + 1, 1};
}

FReservationConfig FReservationBenchmark::Config(
	const std::uint32_t Resources, const std::uint32_t SlotsPerResource) noexcept
{
	FReservationConfig Result{};
	Result.Incarnation = 1;
	Result.MaxResources = Resources;
	Result.MaxSlotsPerResource = SlotsPerResource;
	Result.MaxTotalSlots = Resources * SlotsPerResource;
	Result.MaxLeaseTicks = MaintenanceJump;
	return Result;
}

double FReservationBenchmark::Elapsed(const FClock::time_point Start, const std::size_t Operations) noexcept
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count() / static_cast<double>(Operations);
}

void FReservationBenchmark::Print(FReservationBenchmarkRow& Row) noexcept
{
	std::sort(Row.NanosecondsPerOperation.begin(), Row.NanosecondsPerOperation.end());
	constexpr std::size_t Median = FReservationBenchmarkRow::SampleCount / 2;
	constexpr std::size_t P95 = (95 * FReservationBenchmarkRow::SampleCount + 99) / 100 - 1;
	const double MedianNs = Row.NanosecondsPerOperation[Median];
	const double OperationsPerSecond = MedianNs > 0.0 ? 1'000'000'000.0 / MedianNs : 0.0;
	std::printf("%s,%zu,%zu,%zu,%.3f,%.3f,%.2f,%zu,%zu,%zu,%llu,%llu,%llu\n", Row.Workload, Row.ResourceCount,
		Row.WorkerCount, Row.OperationsPerSample, MedianNs, Row.NanosecondsPerOperation[P95], OperationsPerSecond,
		Row.StorageBytes, Row.ScratchSlotsPerWorker, Row.ScratchHighWaterSlots,
		static_cast<unsigned long long>(Row.PublicationRetries),
		static_cast<unsigned long long>(Row.ContentionFailures), static_cast<unsigned long long>(Row.ScratchFailures));
}

bool FReservationBenchmark::RunSerial()
{
	constexpr std::array<const char*, 4> Workloads{
		"claim_uncontended", "renew_uncontended", "query_uncontended", "release_uncontended"};
	std::array<FReservationBenchmarkRow, Workloads.size()> Rows{};
	std::array<FReservationResourceDefinition, SerialSlots> Resources{};
	std::array<FReservationHandle, SerialSlots> Handles{};
	for (std::size_t Index = 0; Index < Resources.size(); ++Index)
	{
		Resources[Index] = {Key(Index), 1};
	}
	FReservationTable Table;
	if (Table.Initialize(Config(SerialSlots, 1), Resources) != EReservationStatus::Success)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Rows.size(); ++Index)
	{
		Rows[Index].Workload = Workloads[Index];
		Rows[Index].ResourceCount = Resources.size();
		Rows[Index].WorkerCount = 1;
		Rows[Index].OperationsPerSample = Resources.size();
		Rows[Index].StorageBytes = Table.GetEstimatedStorageBytes();
	}
	for (std::size_t Sample = 0; Sample < FReservationBenchmarkRow::SampleCount; ++Sample)
	{
		if (Table.BeginTick(Sample + 1) != EReservationStatus::Success)
		{
			return false;
		}
		FClock::time_point Start = FClock::now();
		for (std::size_t Index = 0; Index < Resources.size(); ++Index)
		{
			if (Table.TryClaim({Resources[Index].Key, Owner(Index), ShortLease}, Handles[Index])
				!= EReservationStatus::Acquired)
			{
				return false;
			}
		}
		Rows[0].NanosecondsPerOperation[Sample] = Elapsed(Start, Resources.size());

		Start = FClock::now();
		for (std::size_t Index = 0; Index < Resources.size(); ++Index)
		{
			if (Table.Renew({Handles[Index], Owner(Index), LongLease}) != EReservationStatus::Success)
			{
				return false;
			}
		}
		Rows[1].NanosecondsPerOperation[Sample] = Elapsed(Start, Resources.size());

		Start = FClock::now();
		for (const FReservationResourceDefinition& Resource : Resources)
		{
			FReservationResourceState State{};
			if (Table.GetResourceState(Resource.Key, State) != EReservationStatus::Success || State.Occupied != 1)
			{
				return false;
			}
		}
		Rows[2].NanosecondsPerOperation[Sample] = Elapsed(Start, Resources.size());

		Start = FClock::now();
		for (std::size_t Index = 0; Index < Resources.size(); ++Index)
		{
			if (Table.Release({Handles[Index], Owner(Index)}) != EReservationStatus::Success)
			{
				return false;
			}
		}
		Rows[3].NanosecondsPerOperation[Sample] = Elapsed(Start, Resources.size());
	}
	for (FReservationBenchmarkRow& Row : Rows)
	{
		Print(Row);
	}
	return true;
}

bool FReservationBenchmark::RunMaintenance(
	const char* const Workload, const std::uint64_t Step, const bool bIsSparse, const bool bInvalidatesOwners)
{
	std::array<FReservationResourceDefinition, MaintenanceSlots> Resources{};
	std::array<FReservationOwner, MaintenanceSlots / 2> Invalidated{};
	for (std::size_t Index = 0; Index < Resources.size(); ++Index)
	{
		Resources[Index] = {Key(Index), 1};
	}
	for (std::size_t Index = 0; Index < Invalidated.size(); ++Index)
	{
		Invalidated[Index] = Owner(Index);
	}
	FReservationTable Table;
	if (Table.Initialize(Config(MaintenanceSlots, 1), Resources) != EReservationStatus::Success)
	{
		return false;
	}

	FReservationBenchmarkRow Row{};
	Row.Workload = Workload;
	Row.ResourceCount = Resources.size();
	Row.WorkerCount = 1;
	Row.OperationsPerSample = 1;
	Row.StorageBytes = Table.GetEstimatedStorageBytes();
	for (std::size_t Sample = 0; Sample < FReservationBenchmarkRow::SampleCount; ++Sample)
	{
		const std::uint64_t Tick = static_cast<std::uint64_t>(Sample + 1) * (MaintenanceJump + LongLease);
		if (Table.BeginTick(Tick) != EReservationStatus::Success)
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Resources.size(); ++Index)
		{
			FReservationHandle Handle{};
			const std::uint64_t Lease = bInvalidatesOwners || (bIsSparse && Index != 0) ? LongLease : 1;
			if (Table.TryClaim({Resources[Index].Key, Owner(Index), Lease}, Handle) != EReservationStatus::Acquired)
			{
				return false;
			}
		}
		const std::span<const FReservationOwner> Owners =
			bInvalidatesOwners ? std::span<const FReservationOwner>{Invalidated} : std::span<const FReservationOwner>{};
		const FClock::time_point Start = FClock::now();
		const EReservationStatus Status = Table.BeginTick(Tick + Step, Owners);
		Row.NanosecondsPerOperation[Sample] = Elapsed(Start, 1);
		FReservationResourceState First{}, Last{};
		if (Status != EReservationStatus::Success
			|| Table.GetResourceState(Resources.front().Key, First) != EReservationStatus::Success
			|| Table.GetResourceState(Resources.back().Key, Last) != EReservationStatus::Success || First.Occupied != 0
			|| Last.Occupied != ((bIsSparse || bInvalidatesOwners) ? 1U : 0U))
		{
			return false;
		}
	}
	Print(Row);
	return true;
}

bool FReservationBenchmark::Run()
{
	std::puts("workload,resources,workers,operations_per_sample,median_ns,p95_ns,operations_per_second,"
			  "storage_bytes,scratch_slots_per_worker,scratch_high_water_slots,publication_retries,contention_failures,"
			  "scratch_failures");
	if (!RunSerial())
	{
		return false;
	}
	constexpr std::array<std::uint32_t, 3> WorkerCounts{2, 4, MaximumWorkers};
	for (const std::uint32_t WorkerCount : WorkerCounts)
	{
		if (!RunParallel(WorkerCount, false) || !RunParallel(WorkerCount, true))
		{
			return false;
		}
	}
	return RunMaintenance("expiry_burst", 1, false, false) && RunMaintenance("expiry_sparse", 1, true, false)
		&& RunMaintenance("owner_invalidation", 1, false, true)
		&& RunMaintenance("large_tick_jump", MaintenanceJump, false, false);
}
}

int main()
{
	return Nexus::Reservations::Tests::FReservationBenchmark::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
