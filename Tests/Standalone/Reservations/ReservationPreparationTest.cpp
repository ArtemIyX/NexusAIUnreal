#include "Reservations/ReservationTable.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <barrier>
#include <cstdio>
#include <limits>
#include <optional>
#include <string_view>
#include <thread>

using namespace Nexus::Reservations;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
constexpr std::array<FReservationResourceDefinition, 2> Definitions{{{{1, 2}, 1}, {{1, 1}, 2}}};
FReservationConfig Config(EReservationMode Mode, std::uint64_t Incarnation = 1)
{
	FReservationConfig C;
	C.Incarnation = Incarnation;
	C.Mode = Mode;
	C.MaxResources = 2;
	C.MaxSlotsPerResource = 2;
	C.MaxTotalSlots = 3;
	C.MaxLeaseTicks = 10;
	C.WorkerCount = 2;
	C.ScratchSlotsPerWorker = 16;
	C.ExpiryWheelSize = 4;
	C.OwnerLookup = EReservationOwnerLookup::IndexedScalar;
	return C;
}
bool Equal(const FReservationSlotSnapshot& A, const FReservationSlotSnapshot& B)
{
	return A.Key == B.Key && A.ResourceIndex == B.ResourceIndex && A.SlotIndex == B.SlotIndex && A.Generation == B.Generation &&
		   A.Owner == B.Owner && A.ExpiryTick == B.ExpiryTick && A.Priority == B.Priority && A.State == B.State;
}
bool SameSnapshot(const FReservationTable& T, const std::array<FReservationSlotSnapshot, 3>& Expected)
{
	std::array<FReservationSlotSnapshot, 3> Actual;
	std::size_t Count = 999;
	if (T.GetSnapshot(Actual, Count) != EReservationStatus::Success || Count != Expected.size())
	{
		return false;
	}
	for (std::size_t I = 0; I < Count; ++I)
	{
		if (!Equal(Actual[I], Expected[I]))
		{
			return false;
		}
	}
	return true;
}
bool Preparation(EReservationMode Mode)
{
	const auto C = Config(Mode);
	FReservationPreparation Capacity;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FReservationTable::MeasurePreparation(C, Definitions, Capacity) == EReservationStatus::Success &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Capacity.ColdPeakBytes == Capacity.ReservedBytes - sizeof(FReservationTable) + sizeof(Definitions));
	FReservationTable T;
	REQUIRE(Probe::Calibrate());
	const auto Start = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	auto Input = Definitions;
	const auto Initialized = T.Initialize(C, Input);
	const auto OrdinaryAllocations = Probe::End();
	REQUIRE(Initialized == EReservationStatus::Success && OrdinaryAllocations == 0 &&
			Support::FFallibleAllocation::AllocationAttempts() - Start == Capacity.AllocationCount &&
			T.GetEstimatedStorageBytes() == Capacity.ReservedBytes);
	Input[0] = {{99, 99}, 99};
	Input[1] = {{99, 98}, 98};
	REQUIRE(T.BeginTick(5) == EReservationStatus::Success);
	FReservationHandle A, B;
	const FReservationOwner OwnerA{1, 1}, OwnerB{2, 1};
	REQUIRE(T.TryClaim({{1, 1}, OwnerA, 7, 3}, A) == EReservationStatus::Acquired &&
			T.TryClaim({{1, 2}, OwnerB, 5, 9}, B) == EReservationStatus::Acquired);
	std::array<FReservationSlotSnapshot, 3> Original;
	std::size_t Count = 0;
	REQUIRE(T.GetSnapshot(Original, Count) == EReservationStatus::Success && Count == 3);
	auto Next = C;
	Next.Incarnation = 2;
	for (std::size_t I = 0; I < Capacity.AllocationCount; ++I)
	{
		{
			Support::FAllocationFailureScope Fail(I);
			REQUIRE(T.Initialize(Next, Definitions) == EReservationStatus::AllocationFailure && T.GetCurrentTick() == 5 &&
					T.GetEstimatedStorageBytes() == Capacity.ReservedBytes && SameSnapshot(T, Original));
		}
		FReservationHandle Duplicate{};
		REQUIRE(T.TryClaim({{1, 1}, OwnerA, 10, 99}, Duplicate) == EReservationStatus::AlreadyOwned && Duplicate == A &&
				T.Renew({A, OwnerA, 7}) == EReservationStatus::Success && SameSnapshot(T, Original));
		if (Mode == EReservationMode::Parallel)
		{
			std::array<FReservationWorker, 2> Tokens;
			REQUIRE(T.BeginWorkerPhase(Tokens) == EReservationStatus::Success &&
					T.TryClaim({{1, 1}, OwnerA, 10, 99, Tokens[0]}, Duplicate) == EReservationStatus::AlreadyOwned && Duplicate == A &&
					T.EndWorkerPhase() == EReservationStatus::Success && SameSnapshot(T, Original));
		}
	}
	auto Small = Next;
	Small.MaxReservedBytes = Capacity.ReservedBytes - 1;
	const FReservationPreparation SentinelValue{777, 888, 999};
	auto Sentinel = SentinelValue;
	const auto NoAlloc = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FReservationTable::MeasurePreparation(Small, Definitions, Sentinel) == EReservationStatus::ByteCapacity &&
			Sentinel == SentinelValue && T.Initialize(Small, Definitions) == EReservationStatus::ByteCapacity &&
			Support::FFallibleAllocation::AllocationAttempts() == NoAlloc && SameSnapshot(T, Original));
	REQUIRE(T.Initialize(C, Definitions) == EReservationStatus::InvalidInput && SameSnapshot(T, Original));
	if (Mode == EReservationMode::Parallel)
	{
		std::array<FReservationWorker, 2> Workers;
		REQUIRE(T.BeginWorkerPhase(Workers) == EReservationStatus::Success);
		const auto PhaseAttempts = Support::FFallibleAllocation::AllocationAttempts();
		auto Invalid = Next;
		Invalid.Incarnation = 0;
		REQUIRE(T.Initialize(Invalid, {}) == EReservationStatus::WrongPhase &&
				Support::FFallibleAllocation::AllocationAttempts() == PhaseAttempts && T.EndWorkerPhase() == EReservationStatus::Success);
		REQUIRE(SameSnapshot(T, Original));
	}
	Next.MaxReservedBytes = Capacity.ReservedBytes;
	REQUIRE(T.Initialize(Next, Definitions) == EReservationStatus::Success && T.GetCurrentTick() == 0 &&
			T.Release({A, OwnerA}) == EReservationStatus::StaleHandle);
	REQUIRE(T.GetSnapshot(Original, Count) == EReservationStatus::Success && Count == 3);
	for (const auto& S : Original)
	{
		REQUIRE(S.State == EReservationSlotState::Free);
	}
	FReservationTable Empty;
	auto EmptyConfig = Config(Mode, 3);
	FReservationPreparation EmptyCapacity;
	REQUIRE(FReservationTable::MeasurePreparation(EmptyConfig, {}, EmptyCapacity) == EReservationStatus::Success);
	const auto EmptyStart = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Empty.Initialize(EmptyConfig, {}) == EReservationStatus::Success &&
			Support::FFallibleAllocation::AllocationAttempts() - EmptyStart == EmptyCapacity.AllocationCount &&
			Empty.GetEstimatedStorageBytes() == EmptyCapacity.ReservedBytes && Empty.BeginTick(1) == EReservationStatus::Success);
	std::size_t EmptyCount = 999;
	REQUIRE(Empty.GetSnapshot({}, EmptyCount) == EReservationStatus::Success && EmptyCount == 0);
	std::printf("Reservations mode=%u reserved=%zu candidateHeapPeak=%zu allocations=%zu\n", unsigned(Mode), Capacity.ReservedBytes,
				Capacity.ColdPeakBytes, Capacity.AllocationCount);
	return true;
}
bool LargeLists(EReservationMode Mode)
{
	constexpr FReservationResourceIndex ResourceCount = 65536;
	Support::FBuffer<FReservationResourceDefinition> Large;
	REQUIRE(Large.TryResize(ResourceCount));
	for (FReservationResourceIndex I = 0; I < ResourceCount; ++I)
	{
		Large[I] = {{1, ResourceCount - I}, 1};
	}
	auto C = Config(Mode, 2);
	C.MaxResources = ResourceCount;
	C.MaxTotalSlots = ResourceCount;
	FReservationTable T;
	REQUIRE(T.Initialize(Config(Mode), Definitions) == EReservationStatus::Success && T.BeginTick(5) == EReservationStatus::Success);
	FReservationHandle OriginalHandle;
	const FReservationOwner Owner{1, 1};
	REQUIRE(T.TryClaim({{1, 1}, Owner, 7, 3}, OriginalHandle) == EReservationStatus::Acquired);
	std::array<FReservationSlotSnapshot, 3> Original;
	std::size_t Count = 0;
	REQUIRE(T.GetSnapshot(Original, Count) == EReservationStatus::Success && Count == Original.size());
	const FReservationPreparation Sentinel{777, 888, 999};
	auto Capacity = Sentinel;
	auto Rejected = C;
	Rejected.MaxReservedBytes = 1;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Probe::Calibrate());
	Probe::Begin();
	EReservationStatus Measured, Initialized, DuplicateMeasured, DuplicateInitialized;
	{
		Support::FAllocationFailureScope Fail(0);
		Measured = FReservationTable::MeasurePreparation(Rejected, Large, Capacity);
		Initialized = T.Initialize(Rejected, Large);
		Large[ResourceCount - 1] = Large[0];
		DuplicateMeasured = FReservationTable::MeasurePreparation(Rejected, Large, Capacity);
		DuplicateInitialized = T.Initialize(Rejected, Large);
	}
	const auto NewCalls = Probe::End();
	REQUIRE(Measured == EReservationStatus::ByteCapacity && Initialized == EReservationStatus::ByteCapacity &&
			DuplicateMeasured == EReservationStatus::ByteCapacity && DuplicateInitialized == EReservationStatus::ByteCapacity &&
			Capacity == Sentinel && !NewCalls && Support::FFallibleAllocation::AllocationAttempts() == Before && SameSnapshot(T, Original));
	const auto DuplicateStart = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FReservationTable::MeasurePreparation(C, Large, Capacity) == EReservationStatus::Success &&
			Support::FFallibleAllocation::AllocationAttempts() == DuplicateStart);
	REQUIRE(T.Initialize(C, Large) == EReservationStatus::InvalidInput &&
			Support::FFallibleAllocation::AllocationAttempts() == DuplicateStart + 2 && T.GetCurrentTick() == 5 &&
			SameSnapshot(T, Original));
	Large[ResourceCount - 1] = {{1, 1}, 1};
	C.MaxReservedBytes = Capacity.ReservedBytes;
	const auto Start = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(T.Initialize(C, Large) == EReservationStatus::Success &&
			Support::FFallibleAllocation::AllocationAttempts() - Start == Capacity.AllocationCount &&
			T.GetEstimatedStorageBytes() == Capacity.ReservedBytes && T.GetResourceCount() == ResourceCount &&
			T.GetSlotCount() == ResourceCount);
	for (const FReservationResourceIndex I : {FReservationResourceIndex{1}, ResourceCount / 2, ResourceCount})
	{
		FReservationHandle Handle;
		REQUIRE(T.TryClaim({{1, I}, Owner, 7, 3}, Handle) == EReservationStatus::Acquired && Handle.ResourceIndex == I - 1 &&
				T.Release({Handle, Owner}) == EReservationStatus::Success);
	}
	return true;
}
bool Limits()
{
	auto C = Config(EReservationMode::Serial);
	FReservationPreparation Capacity;
	Capacity.ReservedBytes = 777;
	auto Bad = C;
	Bad.MaxTotalSlots = 1;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FReservationTable::MeasurePreparation(Bad, Definitions, Capacity) == EReservationStatus::InvalidInput &&
			Capacity.ReservedBytes == 777);
	auto Duplicate = Definitions;
	Duplicate[1] = Duplicate[0];
	REQUIRE(FReservationTable::MeasurePreparation(C, Duplicate, Capacity) == EReservationStatus::Success);
	Capacity.ReservedBytes = 777;
	Bad = Config(EReservationMode::Parallel);
	Bad.ScratchSlotsPerWorker = std::numeric_limits<FReservationSlotIndex>::max() - 1;
	REQUIRE(FReservationTable::MeasurePreparation(Bad, Definitions, Capacity) == EReservationStatus::UnsupportedConfiguration &&
			Capacity.ReservedBytes == 777);
	Bad = C;
	Bad.Mode = static_cast<EReservationMode>(255);
	REQUIRE(FReservationTable::MeasurePreparation(Bad, Definitions, Capacity) == EReservationStatus::UnsupportedConfiguration);
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Before);
	FReservationTable T;
	REQUIRE(T.Initialize(C, Definitions) == EReservationStatus::Success && T.BeginTick(5) == EReservationStatus::Success);
	FReservationHandle A, B, Untouched{99, 99, 99, 99};
	const auto Sentinel = Untouched;
	const FReservationOwner O1{1, 1}, O2{2, 1}, O3{3, 1};
	REQUIRE(T.TryClaim({{1, 1}, O1, 3, 1}, A) == EReservationStatus::Acquired && A.SlotIndex == 0);
	REQUIRE(T.TryClaim({{1, 1}, O2, 3, 0}, B) == EReservationStatus::Acquired && B.SlotIndex == 1);
	REQUIRE(T.TryClaim({{1, 1}, O3, 3, 255}, Untouched) == EReservationStatus::Full && Untouched == Sentinel);
	REQUIRE(T.BeginTick(6) == EReservationStatus::Success &&
			T.TryClaim({{1, 1}, O1, 10, 255}, Untouched) == EReservationStatus::AlreadyOwned && Untouched == A);
	std::array<FReservationSlotSnapshot, 3> Slots;
	std::size_t Count = 0;
	REQUIRE(T.GetSnapshot(Slots, Count) == EReservationStatus::Success && Slots[0].ExpiryTick == 8 && Slots[0].Priority == 1);
	REQUIRE(T.Renew({A, O1, 4}) == EReservationStatus::Success && T.BeginTick(8) == EReservationStatus::Success);
	REQUIRE(T.Release({B, O2}) == EReservationStatus::StaleHandle && T.Release({A, O1}) == EReservationStatus::Success);
	REQUIRE(T.TryClaim({{1, 1}, O1, 1, 1}, A) == EReservationStatus::Acquired);
	FReservationMaintenanceStats BeforeInvalidation, AfterInvalidation;
	REQUIRE(T.GetMaintenanceStats(BeforeInvalidation) == EReservationStatus::Success);
	REQUIRE(T.BeginTick(9, std::span{&O1, 1}) == EReservationStatus::Success &&
			T.GetSnapshot(Slots, Count) == EReservationStatus::Success && Slots[0].State == EReservationSlotState::Free);
	REQUIRE(T.GetMaintenanceStats(AfterInvalidation) == EReservationStatus::Success &&
			AfterInvalidation.InvalidatedClaims == BeforeInvalidation.InvalidatedClaims + 1 &&
			AfterInvalidation.ExpiredClaims == BeforeInvalidation.ExpiredClaims);
	const auto OldGeneration = Slots[0].Generation;
	REQUIRE(T.BeginTick(9) == EReservationStatus::Success && T.GetSnapshot(Slots, Count) == EReservationStatus::Success &&
			Slots[0].Generation == OldGeneration);
	REQUIRE(T.BeginTick(std::numeric_limits<FReservationTick>::max() - 1) == EReservationStatus::Success);
	Untouched = Sentinel;
	REQUIRE(T.TryClaim({{1, 1}, O1, 2, 1}, Untouched) == EReservationStatus::InvalidInput && Untouched == Sentinel);
	REQUIRE(T.TryClaim({{1, 1}, O1, 1, 1}, A) == EReservationStatus::Acquired &&
			T.BeginTick(std::numeric_limits<FReservationTick>::max()) == EReservationStatus::Success &&
			T.Release({A, O1}) == EReservationStatus::StaleHandle);
	REQUIRE(LargeLists(EReservationMode::Serial) && LargeLists(EReservationMode::Parallel));
	return true;
}
bool Operation(FReservationTable& T, FReservationKey Key, FReservationOwner Owner, FReservationWorker Worker = {})
{
	FReservationHandle H, Duplicate;
	FReservationResourceState State;
	return T.TryClaim({Key, Owner, 2, 1, Worker}, H) == EReservationStatus::Acquired &&
		   T.TryClaim({Key, Owner, 9, 99, Worker}, Duplicate) == EReservationStatus::AlreadyOwned && Duplicate == H &&
		   T.Renew({H, Owner, 3, Worker}) == EReservationStatus::Success && T.GetResourceState(Key, State) == EReservationStatus::Success &&
		   State.Occupied == 1 && T.Release({H, Owner, Worker}) == EReservationStatus::Success;
}
bool Hot()
{
	FReservationTable Serial;
	REQUIRE(Serial.Initialize(Config(EReservationMode::Serial), Definitions) == EReservationStatus::Success);
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			Good = Probe::Calibrate();
			const auto Cal = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				auto* P = Support::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !P && Support::FFallibleAllocation::AllocationAttempts() == Cal + 1;
				Support::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			const auto Before = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				Probe::Begin();
				for (FReservationTick I = 1; I <= 1000; ++I)
				{
					Good &= Serial.BeginTick(I) == EReservationStatus::Success && Operation(Serial, {1, 1}, {1, 1});
				}
				NewCalls = Probe::End();
			}
			Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && !Attempts && !NewCalls);
	FReservationTable Parallel;
	REQUIRE(Parallel.Initialize(Config(EReservationMode::Parallel, 2), Definitions) == EReservationStatus::Success);
	std::barrier Start(3), Done(3);
	std::array<FReservationWorker, 2> Tokens;
	struct FResult
	{
		bool Good = true;
		std::size_t Attempts = 99, NewCalls = 99;
	};
	std::array<FResult, 2> Results;
	std::array<std::thread, 2> Workers;
	for (std::size_t W = 0; W < Workers.size(); ++W)
	{
		Workers[W] = std::thread(
			[&, W]
			{
				std::optional<Support::FAllocationFailureScope> Fail;
				std::size_t Before = 0;
				for (unsigned Phase = 0; Phase <= 100; ++Phase)
				{
					Start.arrive_and_wait();
					Results[W].Good &= Operation(Parallel, {1, W + 1}, {W + 1, 1}, Tokens[W]);
					Done.arrive_and_wait();
					if (Phase == 0)
					{
						Results[W].Good &= Probe::Calibrate();
						const auto Cal = Support::FFallibleAllocation::AllocationAttempts();
						{
							Support::FAllocationFailureScope Calibration(0);
							auto* P = Support::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
							Results[W].Good &= !P && Support::FFallibleAllocation::AllocationAttempts() == Cal + 1;
							Support::FFallibleAllocation::Free(P, alignof(std::max_align_t));
						}
						Fail.emplace(0);
						Before = Support::FFallibleAllocation::AllocationAttempts();
						Probe::Begin();
					}
				}
				Results[W].NewCalls = Probe::End();
				Results[W].Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
			});
	}
	Good = Parallel.BeginTick(0) == EReservationStatus::Success && Parallel.BeginWorkerPhase(Tokens) == EReservationStatus::Success;
	Start.arrive_and_wait();
	Done.arrive_and_wait();
	Good &= Parallel.EndWorkerPhase() == EReservationStatus::Success;
	Good &= Probe::Calibrate();
	const auto HostCalibration = Support::FFallibleAllocation::AllocationAttempts();
	{
		Support::FAllocationFailureScope Fail(0);
		auto* P = Support::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
		Good &= !P && Support::FFallibleAllocation::AllocationAttempts() == HostCalibration + 1;
		Support::FFallibleAllocation::Free(P, alignof(std::max_align_t));
	}
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		Support::FAllocationFailureScope Fail(0);
		for (FReservationTick I = 1; I <= 100; ++I)
		{
			Good &=
				Parallel.BeginTick(I) == EReservationStatus::Success && Parallel.BeginWorkerPhase(Tokens) == EReservationStatus::Success;
			Start.arrive_and_wait();
			Done.arrive_and_wait();
			Good &= Parallel.EndWorkerPhase() == EReservationStatus::Success;
		}
	}
	NewCalls = Probe::End();
	Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
	for (auto& W : Workers)
	{
		W.join();
	}
	REQUIRE(Good && !NewCalls && !Attempts);
	for (const auto& R : Results)
	{
		REQUIRE(R.Good && !R.Attempts && !R.NewCalls);
	}
	return true;
}
int main(int N, char** V)
{
	if (N != 2)
	{
		return 2;
	}
	const std::string_view C = V[1];
	return (C == "serial"	  ? Preparation(EReservationMode::Serial)
			: C == "parallel" ? Preparation(EReservationMode::Parallel)
			: C == "limits"	  ? Limits()
			: C == "hot"	  ? Hot()
							  : false)
			   ? 0
			   : 1;
}
