#pragma once

#include "ReservationHistoryEntry.h"

#include <array>
#include <atomic>
#include <barrier>

namespace Nexus::Reservations::Tests
{
class FReservationConcurrencyTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EAction = EReservationHistoryAction;
	using EStatus = EReservationStatus;
	using EState = EReservationSlotState;
	using FEntry = FReservationHistoryEntry;
	static constexpr std::size_t WorkerCount = 3;
	static constexpr std::size_t HistoryPerWorker = 2;
	static constexpr std::size_t HistoryCount = WorkerCount * HistoryPerWorker;
	static constexpr std::size_t TrialCount = 192;
	static constexpr std::size_t ScenarioCount = 3;
	static constexpr std::size_t ExclusiveScenario = 0;
	static constexpr std::size_t DuplicateScenario = 1;
	static constexpr std::size_t StressRounds = 24;
	static constexpr std::size_t StressOperationsPerWorker = 128;
	static constexpr std::size_t HostReleaseAttempts = 64;
	static constexpr std::uint32_t SharedCapacity = 2;
	static constexpr std::uint32_t SeparateCapacity = 5;
	static constexpr std::uint64_t Incarnation = 117;
	static constexpr std::uint64_t LeaseTicks = 5;
	static constexpr std::uint64_t RenewalTicks = 13;
	static constexpr std::int32_t Priority = 29;
	static constexpr FReservationKey SharedKey{1, 21};
	static constexpr FReservationOwner FirstOwner{81, 1};
	static constexpr FReservationOwner SecondOwner{82, 1};
	static constexpr FReservationOwner ThirdOwner{83, 1};

	using FModel = std::array<FReservationSlotSnapshot, SharedCapacity>;

	[[nodiscard]] static FReservationConfig MakeConfig() noexcept;
	[[nodiscard]] bool RunHistory(std::size_t Scenario);
	[[nodiscard]] bool ConfigureHistory(std::size_t Scenario, FModel& OutModel);
	[[nodiscard]] bool FindLinearization(const FModel& Model, std::uint32_t Used) const;
	[[nodiscard]] bool MatchClaim(const FEntry& Entry, FModel& Model) const;
	[[nodiscard]] bool MatchChange(const FEntry& Entry, FModel& Model) const;
	[[nodiscard]] bool MatchQuery(const FEntry& Entry, std::span<const FReservationSlotSnapshot> Model) const;
	[[nodiscard]] bool CanOrder(std::size_t Index, std::uint32_t Used) const;
	[[nodiscard]] bool MatchFinalState(std::span<const FReservationSlotSnapshot> Model) const;
	[[nodiscard]] static std::uint32_t GetMask(std::size_t Index) noexcept;
	void ExecuteHistory(std::size_t WorkerIndex);
	void ExecuteEntry(FEntry& Entry, const FReservationWorker& Worker);
	void PrintHistory(std::size_t Trial) const;
	void LaunchWorkers(void (FReservationConcurrencyTest::*Job)(std::size_t));
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	[[nodiscard]] bool RunPause();
#endif
	[[nodiscard]] bool RunStress();
	[[nodiscard]] bool CheckResource(const FReservationKey& Key, std::uint32_t Capacity, bool bIsEmpty) const;
	[[nodiscard]] bool StressOperation(
		const FReservationWorker& Worker, const FReservationKey& Key, std::uint32_t Capacity);
	[[nodiscard]] bool ReleaseWithRetry(
		const FReservationHandle& Handle, const FReservationOwner& Owner, const FReservationWorker& Worker);
	void ExecuteStress(std::size_t WorkerIndex);

	FReservationTable Table;
	std::array<FReservationWorker, WorkerCount> Workers{};
	std::array<FEntry, HistoryCount> History{};
	std::barrier<> Gate{WorkerCount};
	std::atomic<std::uint32_t> Clock{0};
	std::atomic<bool> StressFailed{false};
	std::uint32_t ModelCapacity = 0;
};
}
