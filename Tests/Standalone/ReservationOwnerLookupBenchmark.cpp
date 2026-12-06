#include "Reservations/ReservationTable.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Nexus::Reservations::Tests
{
class FReservationOwnerLookupBenchmark
{
public:
	[[nodiscard]] static bool Run(const char* Name);

private:
	using FClock = std::chrono::steady_clock;
	static constexpr std::size_t Samples = 31;
	static constexpr FReservationTick Lease = 16;
	static constexpr FReservationTick Stride = 32;

	[[nodiscard]] static bool ParseMode(const char* Name, EReservationOwnerLookup& OutMode) noexcept;
	[[nodiscard]] static bool RunCase(const char* Name, EReservationOwnerLookup Mode,
		FReservationResourceIndex Resources, FReservationSlotIndex OwnerCount);
	[[nodiscard]] static bool Measure(FReservationTable& Table, std::span<const FReservationOwner> Owners,
		FReservationTick Tick, double& OutElapsedNs);
};

bool FReservationOwnerLookupBenchmark::ParseMode(const char* const Name, EReservationOwnerLookup& OutMode) noexcept
{
	if (std::strcmp(Name, "linear") == 0)
	{
		OutMode = EReservationOwnerLookup::Linear;
	}
	else if (std::strcmp(Name, "indexed_scalar") == 0)
	{
		OutMode = EReservationOwnerLookup::IndexedScalar;
	}
	else if (std::strcmp(Name, "avx2") == 0)
	{
		OutMode = EReservationOwnerLookup::Avx2;
	}
	else if (std::strcmp(Name, "avx512") == 0)
	{
		OutMode = EReservationOwnerLookup::Avx512;
	}
	else
	{
		return false;
	}
	return true;
}

bool FReservationOwnerLookupBenchmark::Measure(FReservationTable& Table,
	const std::span<const FReservationOwner> Owners, const FReservationTick Tick, double& OutElapsedNs)
{
	constexpr FReservationKind Kind = 1;
	if (Table.BeginTick(Tick) != EReservationStatus::Success)
	{
		return false;
	}
	FReservationMaintenanceStats Before{};
	if (Table.GetMaintenanceStats(Before) != EReservationStatus::Success)
	{
		return false;
	}
	for (FReservationResourceIndex Index = 0; Index < Table.GetResourceCount(); ++Index)
	{
		const FReservationId Id = Index + 1;
		FReservationHandle Handle{};
		if (Table.TryClaim({{Kind, Id}, {Id, 1}, Lease}, Handle) != EReservationStatus::Acquired)
		{
			return false;
		}
	}
	const FClock::time_point Start = FClock::now();
	const EReservationStatus Status = Table.BeginTick(Tick + 1, Owners);
	OutElapsedNs = std::chrono::duration<double, std::nano>(FClock::now() - Start).count();

	FReservationMaintenanceStats After{};
	return Status == EReservationStatus::Success && Table.GetMaintenanceStats(After) == EReservationStatus::Success
		&& After.InvalidatedClaims - Before.InvalidatedClaims == Owners.size()
		&& After.ExpiredClaims == Before.ExpiredClaims;
}

bool FReservationOwnerLookupBenchmark::RunCase(const char* const Name, const EReservationOwnerLookup Mode,
	const FReservationResourceIndex Resources, const FReservationSlotIndex OwnerCount)
{
	constexpr FReservationKind Kind = 1;
	std::vector<FReservationResourceDefinition> Definitions;
	Definitions.reserve(Resources);
	std::vector<FReservationOwner> Owners;
	Owners.reserve(OwnerCount);
	for (FReservationResourceIndex Index = 0; Index < Resources; ++Index)
	{
		Definitions.push_back({{Kind, Index + 1}, 1});
	}
	for (FReservationSlotIndex Index = 0; Index < OwnerCount; ++Index)
	{
		Owners.push_back({Index + 1, 1});
	}
	FReservationConfig Config;
	Config.Incarnation = 1;
	Config.MaxResources = Resources;
	Config.MaxTotalSlots = Resources;
	Config.OwnerLookup = Mode;
	FReservationTable Table;
	const EReservationStatus Provision = Table.Initialize(Config, Definitions);
	if (Provision != EReservationStatus::Success)
	{
		std::fprintf(
			stderr, "%s unavailable or provisioning failed with status %u\n", Name, static_cast<unsigned>(Provision));
		return false;
	}
	double Warmup = 0.0;
	if (!Measure(Table, Owners, Stride, Warmup))
	{
		return false;
	}
	std::array<double, Samples> Times{};
	for (std::size_t Sample = 0; Sample < Samples; ++Sample)
	{
		if (!Measure(Table, Owners, (Sample + 2) * Stride, Times[Sample]))
		{
			return false;
		}
	}
	std::sort(Times.begin(), Times.end());
	constexpr std::size_t P95Index = (95 * Samples + 99) / 100 - 1;
	std::printf("%s,%u,%u,%zu,%.3f,%.3f,%zu\n", Name, static_cast<unsigned>(Resources),
		static_cast<unsigned>(OwnerCount), Samples, Times[Samples / 2], Times[P95Index],
		Table.GetEstimatedStorageBytes());
	return true;
}

bool FReservationOwnerLookupBenchmark::Run(const char* const Name)
{
	EReservationOwnerLookup Mode = EReservationOwnerLookup::Linear;
	if (!ParseMode(Name, Mode))
	{
		std::fputs("Expected linear, indexed_scalar, avx2, or avx512\n", stderr);
		return false;
	}
	std::puts("mode,resources,invalidated_owners,samples,median_ns,p95_ns,storage_bytes");
	return RunCase(Name, Mode, 2048, 8) && RunCase(Name, Mode, 2048, 32) && RunCase(Name, Mode, 2048, 128)
		&& RunCase(Name, Mode, 2048, 1024) && RunCase(Name, Mode, 8192, 4096);
}
}

int main(const int Count, char** const Arguments)
{
	if (Count != 2)
	{
		std::fputs("Usage: ReservationOwnerLookupBenchmark <mode>\n", stderr);
		return EXIT_FAILURE;
	}
	return Nexus::Reservations::Tests::FReservationOwnerLookupBenchmark::Run(Arguments[1]) ? EXIT_SUCCESS
																						   : EXIT_FAILURE;
}
