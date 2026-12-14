#include "ReservationConcurrencyTest.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

namespace Nexus::Reservations::Tests
{
FReservationConfig FReservationConcurrencyTest::MakeConfig() noexcept
{
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.Mode = EReservationMode::Parallel;
	Config.MaxResources = static_cast<std::uint32_t>(WorkerCount + 1);
	Config.MaxSlotsPerResource = SeparateCapacity;
	Config.MaxTotalSlots = SharedCapacity + static_cast<std::uint32_t>(WorkerCount) * SeparateCapacity;
	Config.MaxLeaseTicks = RenewalTicks;
	Config.WorkerCount = static_cast<std::uint32_t>(WorkerCount);
	Config.PublicationAttempts = 16;
	Config.ScratchSlotsPerWorker = 4096;
	return Config;
}

bool FReservationConcurrencyTest::ConfigureHistory(const std::size_t Scenario, FModel& OutModel)
{
	ModelCapacity = Scenario == ExclusiveScenario ? 1 : SharedCapacity;
	const std::array<FReservationResourceDefinition, 1> Resources{{{SharedKey, ModelCapacity}}};
	if (Table.Initialize(MakeConfig(), Resources) != EStatus::Success)
	{
		return false;
	}
	if (Scenario == ExclusiveScenario || Scenario == DuplicateScenario)
	{
		const FReservationOwner Competitor = Scenario == DuplicateScenario ? FirstOwner : SecondOwner;
		History[0] = {EAction::Claim, FirstOwner};
		History[2] = {EAction::Claim, Competitor};
		History[5] = {EAction::Claim, ThirdOwner};
		return true;
	}

	FReservationHandle Seed;
	if (Table.TryClaim({SharedKey, FirstOwner, LeaseTicks, Priority}, Seed) != EStatus::Acquired)
	{
		return false;
	}
	OutModel[0].State = EState::Occupied;
	OutModel[0].Generation = Seed.Generation;
	OutModel[0].Owner = FirstOwner;
	OutModel[0].ExpiryTick = LeaseTicks;
	OutModel[0].Priority = Priority;
	History[0] = {EAction::Renew, FirstOwner, Seed};
	History[2] = {EAction::Release, FirstOwner, Seed};
	History[3] = {EAction::Claim, SecondOwner};
	History[5] = {EAction::Renew, ThirdOwner, Seed};
	return true;
}

void FReservationConcurrencyTest::LaunchWorkers(void (FReservationConcurrencyTest::*Job)(std::size_t))
{
	std::array<std::thread, WorkerCount> Threads{};
	for (std::size_t Index = 0; Index < Threads.size(); ++Index)
	{
		Threads[Index] = std::thread(Job, this, Index);
	}
	for (std::thread& Thread : Threads)
	{
		Thread.join();
	}
}

void FReservationConcurrencyTest::ExecuteEntry(FEntry& Entry, const FReservationWorker& Worker)
{
	Entry.Started = Clock.fetch_add(1, std::memory_order_seq_cst);
	switch (Entry.Action)
	{
		case EAction::Claim:
			Entry.Status = Table.TryClaim({SharedKey, Entry.Owner, LeaseTicks, Priority, Worker}, Entry.Handle);
			break;
		case EAction::Renew:
			Entry.Status = Table.Renew({Entry.Handle, Entry.Owner, RenewalTicks, Worker});
			break;
		case EAction::Release:
			Entry.Status = Table.Release({Entry.Handle, Entry.Owner, Worker});
			break;
		case EAction::Query:
			Entry.Status = Table.GetResourceState(SharedKey, Entry.State);
			break;
	}
	Entry.Finished = Clock.fetch_add(1, std::memory_order_seq_cst);
}

void FReservationConcurrencyTest::ExecuteHistory(const std::size_t WorkerIndex)
{
	const std::size_t First = WorkerIndex * HistoryPerWorker;
	Gate.arrive_and_wait();
	for (std::size_t Index = First; Index < First + HistoryPerWorker; ++Index)
	{
		ExecuteEntry(History[Index], Workers[WorkerIndex]);
	}
}

bool FReservationConcurrencyTest::RunHistory(const std::size_t Scenario)
{
	FModel Model{};
	if (!ConfigureHistory(Scenario, Model) || Table.BeginWorkerPhase(Workers) != EStatus::Success)
	{
		return false;
	}
	LaunchWorkers(&FReservationConcurrencyTest::ExecuteHistory);
	return Table.EndWorkerPhase() == EStatus::Success && FindLinearization(Model, 0);
}

void FReservationConcurrencyTest::PrintHistory(const std::size_t Trial) const
{
	std::fprintf(stderr, "Reservation history %zu has no matching serial order:\n", Trial);
	for (const FEntry& Entry : History)
	{
		std::fprintf(stderr, "[%u,%u] action=%u owner=%llu:%u status=%u slot=%u generation=%u occupied=%u\n",
			Entry.Started, Entry.Finished, static_cast<unsigned>(Entry.Action),
			static_cast<unsigned long long>(Entry.Owner.Id), Entry.Owner.Generation,
			static_cast<unsigned>(Entry.Status), Entry.Handle.SlotIndex, Entry.Handle.Generation, Entry.State.Occupied);
	}
}

bool FReservationConcurrencyTest::Run()
{
	for (std::size_t Trial = 0; Trial < TrialCount; ++Trial)
	{
		FReservationConcurrencyTest Test;
		if (!Test.RunHistory(Trial % ScenarioCount))
		{
			Test.PrintHistory(Trial);
			return false;
		}
	}
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	FReservationConcurrencyTest Paused;
	if (!Paused.RunPause())
	{
		return false;
	}
#endif
	FReservationConcurrencyTest Stress;
	if (!Stress.RunStress())
	{
		return false;
	}
	std::printf("Reservation concurrency passed: %zu histories of %zu recorded operations, "
				"%zu reclamation phases, %zu shared and %zu separate-key claim attempts\n",
		TrialCount, HistoryCount, StressRounds, StressRounds * WorkerCount * StressOperationsPerWorker,
		StressRounds * WorkerCount * StressOperationsPerWorker);
	return true;
}
}

int main()
{
	return Nexus::Reservations::Tests::FReservationConcurrencyTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
