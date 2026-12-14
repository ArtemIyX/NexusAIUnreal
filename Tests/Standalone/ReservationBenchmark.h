#pragma once

#include "Reservations/ReservationTable.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <latch>

namespace Nexus::Reservations::Tests
{
class FReservationBenchmarkRow
{
public:
	static constexpr std::size_t SampleCount = 31;
	using FSamples = std::array<double, SampleCount>;

	const char* Workload = nullptr;
	std::size_t ResourceCount = 0;
	std::size_t WorkerCount = 0;
	std::size_t OperationsPerSample = 0;
	std::size_t StorageBytes = 0;
	std::size_t ScratchSlotsPerWorker = 0;
	std::uint64_t PublicationRetries = 0;
	std::uint64_t ContentionFailures = 0;
	std::uint64_t ScratchFailures = 0;
	std::size_t ScratchHighWaterSlots = 0;
	FSamples NanosecondsPerOperation{};
};

class FReservationBenchmarkWorker
{
public:
	FReservationTable* Table = nullptr;
	FReservationWorker Token;
	std::latch* Ready = nullptr;
	std::latch* Start = nullptr;
	std::latch* Done = nullptr;
	std::size_t FirstResource = 0;
	std::size_t ResourceCount = 0;
	std::size_t Iterations = 0;
	bool bIsSuccessful = true;

	void Run() noexcept;

private:
	void Execute() noexcept;
};

class FReservationBenchmark
{
public:
	[[nodiscard]] static bool Run();

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::uint16_t ResourceKind = 1;
	static constexpr std::uint32_t SerialSlots = 256;
	static constexpr std::uint32_t MaintenanceSlots = 2048;
	static constexpr std::uint32_t MaximumWorkers = 8;
	static constexpr std::uint32_t ParallelIterations = 128;
	static constexpr std::uint32_t MixedResources = 32;
	static constexpr std::uint32_t MaximumCapacity = 8;
	static constexpr std::uint64_t ShortLease = 16;
	static constexpr std::uint64_t LongLease = 64;
	static constexpr std::uint64_t MaintenanceJump = 4096;

	[[nodiscard]] static FReservationKey Key(std::size_t Index) noexcept;
	[[nodiscard]] static FReservationOwner Owner(std::size_t Index) noexcept;
	[[nodiscard]] static FReservationConfig Config(std::uint32_t Resources, std::uint32_t SlotsPerResource) noexcept;
	[[nodiscard]] static double Elapsed(FClock::time_point Start, std::size_t Operations) noexcept;
	static void Print(FReservationBenchmarkRow& Row) noexcept;
	[[nodiscard]] static bool RunSerial();
	[[nodiscard]] static bool RunParallel(std::uint32_t WorkerCount, bool bIsMixed);
	[[nodiscard]] static bool RunParallelSample(FReservationTable& Table, FReservationBenchmarkRow& Row,
		FReservationBenchmarkRow& Reconcile, std::size_t Sample);
	[[nodiscard]] static bool RunMaintenance(
		const char* Workload, std::uint64_t Step, bool bIsSparse, bool bInvalidatesOwners);
};
}
