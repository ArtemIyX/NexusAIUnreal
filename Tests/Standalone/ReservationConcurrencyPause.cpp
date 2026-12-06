#include "ReservationConcurrencyTest.h"

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

namespace Nexus::Reservations::Tests
{
bool FReservationConcurrencyTest::RunPause()
{
	using EPause = EReservationPublicationPauseState;
	constexpr std::array<FReservationResourceDefinition, 1> Resources{{{SharedKey, SharedCapacity}}};
	FReservationConfig Config = MakeConfig();
	Config.Incarnation += 1;
	Config.PublicationAttempts = 1;
	FReservationPublicationPause Pause;
	constexpr std::uint32_t PausedWorker = 0;
	constexpr std::uint32_t AdvancingWorker = 1;
	if (Table.Initialize(Config, Resources) != EStatus::Success
		|| Table.SetPublicationPauseForTest(PausedWorker, &Pause) != EStatus::Success
		|| Table.BeginWorkerPhase(Workers) != EStatus::Success)
	{
		return false;
	}
	History[0] = {EAction::Claim, FirstOwner};
	History[1] = {EAction::Claim, SecondOwner};
	std::thread Parked(
		&FReservationConcurrencyTest::ExecuteEntry, this, std::ref(History[0]), std::cref(Workers[PausedWorker]));
	const std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (Pause.State.load(std::memory_order_acquire) == EPause::Armed && std::chrono::steady_clock::now() < Deadline)
	{
		std::this_thread::yield();
	}
	const bool bIsPaused = Pause.State.load(std::memory_order_acquire) == EPause::Paused;
	if (bIsPaused)
	{
		ExecuteEntry(History[1], Workers[AdvancingWorker]);
	}
	Pause.State.store(EPause::Released, std::memory_order_release);
	Pause.State.notify_all();
	Parked.join();

	FReservationWorkerStats Stats{};
	const EStatus CloseResult = Table.EndWorkerPhase();
	const EStatus StatResult = Table.GetWorkerStats(PausedWorker, Stats);
	FReservationResourceState State{};
	const bool bHasPassed = bIsPaused && History[1].Status == EStatus::Acquired
						 && History[0].Status == EStatus::Contention && History[0].Handle == FReservationHandle{}
						 && StatResult == EStatus::Success && Stats.PublicationRetries == 1
						 && Stats.ContentionFailures == 1 && CloseResult == EStatus::Success
						 && Table.GetResourceState(SharedKey, State) == EStatus::Success && State.Occupied == 1
						 && State.Free == SharedCapacity - 1;
	if (!bHasPassed)
	{
		std::fprintf(stderr,
			"Reservation paused publication failed: paused=%u advancing=%u parked=%u stats=%u retries=%llu contention=%llu close=%u\n",
			static_cast<unsigned>(bIsPaused), static_cast<unsigned>(History[1].Status),
			static_cast<unsigned>(History[0].Status), static_cast<unsigned>(StatResult),
			static_cast<unsigned long long>(Stats.PublicationRetries),
			static_cast<unsigned long long>(Stats.ContentionFailures), static_cast<unsigned>(CloseResult));
		return false;
	}
	std::puts(
		"Reservation paused worker: another worker published during the pause and the stale attempt returned contention");
	return true;
}
}
#endif
