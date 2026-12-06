#include "ReservationConcurrencyTest.h"

#include <cstdio>

namespace Nexus::Reservations::Tests
{
bool FReservationConcurrencyTest::CheckResource(
	const FReservationKey& Key, const std::uint32_t Capacity, const bool bIsEmpty) const
{
	FReservationResourceState State{};
	return Table.GetResourceState(Key, State) == EStatus::Success && State.Capacity == Capacity
		&& State.Occupied <= Capacity && State.Retired == 0 && State.Free == Capacity - State.Occupied
		&& (!bIsEmpty || State.Occupied == 0);
}

bool FReservationConcurrencyTest::ReleaseWithRetry(
	const FReservationHandle& Handle, const FReservationOwner& Owner, const FReservationWorker& Worker)
{
	for (std::size_t Attempt = 0; Attempt < HostReleaseAttempts; ++Attempt)
	{
		const EStatus Result = Table.Release({Handle, Owner, Worker});
		if (Result != EStatus::Contention)
		{
			return Result == EStatus::Success;
		}
	}
	return false;
}

bool FReservationConcurrencyTest::StressOperation(
	const FReservationWorker& Worker, const FReservationKey& Key, const std::uint32_t Capacity)
{
	const FReservationOwner Owner{static_cast<std::uint64_t>(Worker.Index) + 1, 1};
	FReservationHandle Handle;
	const EStatus Result = Table.TryClaim({Key, Owner, LeaseTicks, Priority, Worker}, Handle);
	if (!CheckResource(Key, Capacity, false))
	{
		return false;
	}
	if (Result == EStatus::Full || Result == EStatus::Contention)
	{
		return Handle == FReservationHandle{};
	}
	if (Result != EStatus::Acquired)
	{
		return false;
	}
	const EStatus Renewed = Table.Renew({Handle, Owner, RenewalTicks, Worker});
	return (Renewed == EStatus::Success || Renewed == EStatus::Contention) && ReleaseWithRetry(Handle, Owner, Worker)
		&& Table.Renew({Handle, Owner, LeaseTicks, Worker}) == EStatus::StaleHandle;
}

void FReservationConcurrencyTest::ExecuteStress(const std::size_t WorkerIndex)
{
	const FReservationWorker& Worker = Workers[WorkerIndex];
	const FReservationKey OwnKey{SharedKey.Kind, SharedKey.Id + WorkerIndex + 1};
	Gate.arrive_and_wait();
	for (std::size_t Index = 0; Index < StressOperationsPerWorker; ++Index)
	{
		if (!StressOperation(Worker, SharedKey, SharedCapacity) || !StressOperation(Worker, OwnKey, SeparateCapacity))
		{
			StressFailed.store(true, std::memory_order_relaxed);
			return;
		}
	}
}

bool FReservationConcurrencyTest::RunStress()
{
	std::array<FReservationResourceDefinition, WorkerCount + 1> Resources{};
	Resources[0] = {SharedKey, SharedCapacity};
	for (std::size_t Index = 0; Index < WorkerCount; ++Index)
	{
		Resources[Index + 1] = {{SharedKey.Kind, SharedKey.Id + Index + 1}, SeparateCapacity};
	}
	if (Table.Initialize(MakeConfig(), Resources) != EStatus::Success)
	{
		return false;
	}
	for (std::size_t Round = 0; Round < StressRounds; ++Round)
	{
		if (Table.BeginWorkerPhase(Workers) != EStatus::Success)
		{
			return false;
		}
		LaunchWorkers(&FReservationConcurrencyTest::ExecuteStress);
		if (Table.EndWorkerPhase() != EStatus::Success || StressFailed.load(std::memory_order_relaxed))
		{
			std::fprintf(stderr, "Reservation stress failed on phase %zu\n", Round);
			return false;
		}
		for (const FReservationResourceDefinition& Resource : Resources)
		{
			if (!CheckResource(Resource.Key, Resource.Capacity, true))
			{
				return false;
			}
		}
	}
	return true;
}
}
