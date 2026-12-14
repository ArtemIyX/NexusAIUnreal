#include "Reservations/ReservationTable.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
#include <chrono>
#include <thread>
#endif
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::Reservations::Tests
{
class FReservationAllocationTest
{
public:
	[[nodiscard]] static bool Run();
	static std::atomic_size_t AllocationCount;

private:
	using EStatus = EReservationStatus;
	static constexpr std::size_t Iterations = 256;
	static constexpr std::size_t AlignedCalibrationBytes = 64;
	static constexpr std::uint64_t Lease = 3;
	static constexpr std::uint64_t LongLease = 6;
	static constexpr std::uint64_t TickStride = 8;
	static constexpr FReservationKey Key{1, 21};
	static constexpr FReservationOwner First{91, 1};
	static constexpr FReservationOwner Second{92, 1};
	static constexpr std::uint32_t WorkerCount = 2;

	[[nodiscard]] static bool Calibrate();
	[[nodiscard]] static bool CheckOwnerLookupAllocations();
	[[nodiscard]] static FReservationConfig MakeConfig(
		EReservationMode Mode, std::uint32_t Capacity, std::uint64_t Incarnation);
	[[nodiscard]] static bool CheckResource(const FReservationTable& Table, std::uint32_t Occupied);
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool CheckSerial(std::uint64_t Tick);
	[[nodiscard]] bool CheckParallel(std::uint64_t Tick);
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	[[nodiscard]] bool CheckRetry(std::size_t& OutAllocations);
	void ClaimOnRetry();
	FReservationPublicationPause Pause;
	std::atomic<bool> RetryStarted{false};
	FReservationHandle Retried;
	EReservationStatus RetryStatus = EReservationStatus::NotInitialized;
	FReservationTable Retry;
#endif

	FReservationTable Serial;
	FReservationTable Parallel;
	std::array<FReservationWorker, WorkerCount> Workers{};
};

std::atomic_size_t FReservationAllocationTest::AllocationCount{0};

bool FReservationAllocationTest::Calibrate()
{
	const std::size_t Before = AllocationCount.load(std::memory_order_relaxed);
	void* const Plain = ::operator new(sizeof(std::uint32_t));
	::operator delete(Plain);
	constexpr std::align_val_t Alignment{AlignedCalibrationBytes};
	void* const Aligned = ::operator new[](AlignedCalibrationBytes, Alignment);
	::operator delete[](Aligned, Alignment);
	return AllocationCount.load(std::memory_order_relaxed) == Before + 2;
}

FReservationConfig FReservationAllocationTest::MakeConfig(
	const EReservationMode Mode, const std::uint32_t Capacity, const std::uint64_t Incarnation)
{
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.Mode = Mode;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity;
	Config.MaxLeaseTicks = LongLease;
	Config.ExpiryWheelSize = 8;
	Config.WorkerCount = WorkerCount;
	Config.PublicationAttempts = 2;
	Config.ScratchSlotsPerWorker = 24;
	return Config;
}

bool FReservationAllocationTest::CheckResource(const FReservationTable& Table, const std::uint32_t Occupied)
{
	FReservationResourceState State{};
	return Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == Occupied
		&& State.Free + State.Occupied + State.Retired == State.Capacity;
}

bool FReservationAllocationTest::Prepare()
{
	constexpr std::array<FReservationResourceDefinition, 1> Exclusive{{{Key, 1}}};
	if (Serial.Initialize(MakeConfig(EReservationMode::Serial, 1, 131), Exclusive) != EStatus::Success
		|| Parallel.Initialize(MakeConfig(EReservationMode::Parallel, 1, 132), Exclusive) != EStatus::Success)
	{
		return false;
	}
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	constexpr std::array<FReservationResourceDefinition, 1> Shared{{{Key, 2}}};
	return Retry.Initialize(MakeConfig(EReservationMode::Parallel, 2, 133), Shared) == EStatus::Success
		&& Retry.SetPublicationPauseForTest(0, &Pause) == EStatus::Success;
#else
	return true;
#endif
}

bool FReservationAllocationTest::CheckSerial(const std::uint64_t Tick)
{
	FReservationHandle Held;
	FReservationHandle Other;
	const std::array<FReservationOwner, 1> Removed{Second};
	return Serial.BeginTick(Tick) == EStatus::Success && Serial.TryClaim({Key, First, Lease}, Held) == EStatus::Acquired
		&& Serial.TryClaim({Key, First, LongLease}, Other) == EStatus::AlreadyOwned && Other == Held
		&& Serial.TryClaim({Key, Second, Lease}, Other) == EStatus::Full && Other == Held
		&& Serial.Renew({Held, First, LongLease}) == EStatus::Success && CheckResource(Serial, 1)
		&& Serial.Release({Held, First}) == EStatus::Success && Serial.Release({Held, First}) == EStatus::StaleHandle
		&& Serial.TryClaim({Key, Second, Lease}, Other) == EStatus::Acquired
		&& Serial.BeginTick(Tick, Removed) == EStatus::Success && CheckResource(Serial, 0)
		&& Serial.TryClaim({Key, First, Lease}, Held) == EStatus::Acquired
		&& Serial.BeginTick(Tick + Lease) == EStatus::Success && CheckResource(Serial, 0);
}

bool FReservationAllocationTest::CheckParallel(const std::uint64_t Tick)
{
	FReservationHandle Held;
	FReservationHandle Other;
	if (Parallel.BeginTick(Tick) != EStatus::Success || Parallel.BeginWorkerPhase(Workers) != EStatus::Success)
	{
		return false;
	}
	const bool bHasTransitions =
		Parallel.TryClaim({Key, First, Lease, 0, Workers[0]}, Held) == EStatus::Acquired
		&& Parallel.TryClaim({Key, Second, Lease, 0, Workers[1]}, Other) == EStatus::Full
		&& Other == FReservationHandle{} && Parallel.Renew({Held, First, LongLease, Workers[0]}) == EStatus::Success
		&& CheckResource(Parallel, 1) && Parallel.Release({Held, First, Workers[0]}) == EStatus::Success
		&& Parallel.TryClaim({Key, Second, Lease, 0, Workers[1]}, Other) == EStatus::Acquired;
	return Parallel.EndWorkerPhase() == EStatus::Success && bHasTransitions
		&& Parallel.BeginTick(Tick + Lease) == EStatus::Success && CheckResource(Parallel, 0);
}

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS

void FReservationAllocationTest::ClaimOnRetry()
{
	while (!RetryStarted.load(std::memory_order_acquire))
	{
		std::this_thread::yield();
	}
	RetryStatus = Retry.TryClaim({Key, First, Lease, 0, Workers[0]}, Retried);
}

bool FReservationAllocationTest::CheckRetry(std::size_t& OutAllocations)
{
	using EPause = EReservationPublicationPauseState;
	if (Retry.BeginWorkerPhase(Workers) != EStatus::Success)
	{
		return false;
	}
	std::thread Parked(&FReservationAllocationTest::ClaimOnRetry, this);
	const std::size_t Before = AllocationCount.load(std::memory_order_relaxed);
	RetryStarted.store(true, std::memory_order_release);
	const std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (Pause.State.load(std::memory_order_acquire) == EPause::Armed && std::chrono::steady_clock::now() < Deadline)
	{
		std::this_thread::yield();
	}
	const bool bIsPaused = Pause.State.load(std::memory_order_acquire) == EPause::Paused;
	FReservationHandle Competitor;
	const EStatus Result =
		bIsPaused ? Retry.TryClaim({Key, Second, Lease, 0, Workers[1]}, Competitor) : EStatus::NotInitialized;
	Pause.State.store(EPause::Released, std::memory_order_release);
	Pause.State.notify_all();
	Parked.join();
	const EStatus Close = Retry.EndWorkerPhase();
	FReservationWorkerStats Stats{};
	const EStatus StatResult = Retry.GetWorkerStats(0, Stats);
	OutAllocations = AllocationCount.load(std::memory_order_relaxed) - Before;
	return bIsPaused && Result == EStatus::Acquired && RetryStatus == EStatus::Acquired && Close == EStatus::Success
		&& Competitor.SlotIndex == 0 && Retried.SlotIndex == 1 && StatResult == EStatus::Success
		&& Stats.PublicationRetries == 1 && Stats.ContentionFailures == 0 && CheckResource(Retry, 2);
}

#endif

bool FReservationAllocationTest::CheckOwnerLookupAllocations()
{
	constexpr FReservationSlotIndex Slots = 64;
	constexpr std::array Modes{EReservationOwnerLookup::Auto, EReservationOwnerLookup::IndexedScalar,
		EReservationOwnerLookup::Avx2, EReservationOwnerLookup::Avx512};
	constexpr std::array Resources{FReservationResourceDefinition{Key, Slots}};
	FReservationIncarnation Incarnation = 200;
	for (const EReservationOwnerLookup Mode : Modes)
	{
		FReservationTable Table;
		FReservationConfig Config = MakeConfig(EReservationMode::Serial, Slots, Incarnation++);
		Config.OwnerLookup = Mode;
		const EStatus Result = Table.Initialize(Config, Resources);
		if (Result == EStatus::UnsupportedConfiguration
			&& (Mode == EReservationOwnerLookup::Avx2 || Mode == EReservationOwnerLookup::Avx512))
		{
			continue;
		}
		if (Result != EStatus::Success)
		{
			return false;
		}
		std::array<FReservationOwner, Slots / 2> Owners{};
		for (FReservationSlotIndex Slot = 0; Slot < Slots; ++Slot)
		{
			const FReservationOwner Owner{static_cast<FReservationOwnerId>(Slot) + 1, 1};
			FReservationHandle Handle{};
			if (Table.TryClaim({Key, Owner, Lease}, Handle) != EStatus::Acquired)
			{
				return false;
			}
			if (Slot < Owners.size())
			{
				Owners[Slot] = Owner;
			}
		}
		const std::size_t Before = AllocationCount.load(std::memory_order_relaxed);
		if (Table.BeginTick(1, Owners) != EStatus::Success || !CheckResource(Table, Slots / 2)
			|| Table.AuditOwners(Owners) != EStatus::Success || !CheckResource(Table, 0)
			|| AllocationCount.load(std::memory_order_relaxed) != Before)
		{
			return false;
		}
	}
	std::puts("Reservation bulk owner invalidation and audit: zero allocations in all supported indexed modes");
	return true;
}

bool FReservationAllocationTest::Run()
{
	FReservationAllocationTest Test;
	if (!Calibrate() || !Test.Prepare())
	{
		std::fputs("Reservation allocation probe calibration or preparation failed\n", stderr);
		return false;
	}
	const std::size_t Before = AllocationCount.load(std::memory_order_relaxed);
	for (std::size_t Index = 0; Index < Iterations; ++Index)
	{
		const std::uint64_t Tick = static_cast<std::uint64_t>(Index) * TickStride;
		if (!Test.CheckSerial(Tick) || !Test.CheckParallel(Tick))
		{
			std::fprintf(stderr, "Reservation allocation behavior check failed at iteration %zu\n", Index);
			return false;
		}
	}
	const std::size_t Observed = AllocationCount.load(std::memory_order_relaxed) - Before;
	if (!CheckOwnerLookupAllocations())
	{
		return false;
	}
	std::printf("Reservation allocation probe: %zu serial and %zu parallel cycles, %zu post-provisioning allocations\n",
		Iterations, Iterations, Observed);
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	std::size_t RetryAllocations = 0;
	if (!Test.CheckRetry(RetryAllocations))
	{
		std::fprintf(
			stderr, "Reservation allocation retry scenario failed (observed %zu allocations)\n", RetryAllocations);
		return false;
	}
	std::printf("Reservation forced publication retry: one failed CAS followed by acquisition, %zu allocations\n",
		RetryAllocations);
	return Observed == 0 && RetryAllocations == 0;
#else
	return Observed == 0;
#endif
}
}

void* operator new(const std::size_t Size)
{
	void* const Allocation = std::malloc(Size == 0 ? 1 : Size);
	if (Allocation == nullptr)
	{
		std::_Exit(EXIT_FAILURE);
	}
	Nexus::Reservations::Tests::FReservationAllocationTest::AllocationCount.fetch_add(1, std::memory_order_relaxed);
	return Allocation;
}

void* operator new[](const std::size_t Size)
{
	return ::operator new(Size);
}

void operator delete(void* const Allocation) noexcept
{
	std::free(Allocation);
}

void operator delete[](void* const Allocation) noexcept
{
	::operator delete(Allocation);
}

void operator delete(void* const Allocation, std::size_t) noexcept
{
	::operator delete(Allocation);
}

void operator delete[](void* const Allocation, std::size_t) noexcept
{
	::operator delete(Allocation);
}

void* operator new(const std::size_t Size, const std::align_val_t Alignment)
{
	const std::size_t Align = static_cast<std::size_t>(Alignment);
	const std::size_t Bytes = Size == 0 ? 1 : Size;
#if defined(_WIN32)
	void* const Allocation = _aligned_malloc(Bytes, Align);
#else
	if (Bytes > std::numeric_limits<std::size_t>::max() - (Align - 1))
	{
		std::_Exit(EXIT_FAILURE);
	}
	void* const Allocation = std::aligned_alloc(Align, (Bytes + Align - 1) & ~(Align - 1));
#endif
	if (Allocation == nullptr)
	{
		std::_Exit(EXIT_FAILURE);
	}
	Nexus::Reservations::Tests::FReservationAllocationTest::AllocationCount.fetch_add(1, std::memory_order_relaxed);
	return Allocation;
}

void* operator new[](const std::size_t Size, const std::align_val_t Alignment)
{
	return ::operator new(Size, Alignment);
}

void operator delete(void* const Allocation, std::align_val_t) noexcept
{
#if defined(_WIN32)
	_aligned_free(Allocation);
#else
	std::free(Allocation);
#endif
}

void operator delete[](void* const Allocation, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

void operator delete(void* const Allocation, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

void operator delete[](void* const Allocation, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Allocation, Alignment);
}

int main()
{
	return Nexus::Reservations::Tests::FReservationAllocationTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
