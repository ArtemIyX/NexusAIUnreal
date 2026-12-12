#include "AITransport/SnapshotStore.h"
#include "AITransport/EndpointRegistry.h"
#include "EndpointRegistryState.h"
#include "TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <barrier>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AITransport::Tests
{
struct FSnapshotTestAccess
{
	using FReservation = FSnapshotStore::FPublicationReservation;
	static ETransportStatus Prepare(FSnapshotStore& Store, std::uint64_t Revision, std::span<const std::byte> Bytes,
		FReservation& Out) noexcept { return Store.PreparePublish(71, Revision, Bytes, Out); }
	static ETransportStatus Commit(FSnapshotStore& Store, FReservation& Reservation) noexcept { return Store.CommitPublish(Reservation); }
};

struct FEndpointTestAccess
{
	static ETransportStatus Acquire(FEndpointRegistry& Registry, FPairHandle Pair, FSnapshotLease& Out) noexcept
	{
		return Registry.State->Pairs[Pair.Slot].Anchor->ForwardSnapshots.TryAcquireLatest(Out);
	}
};

[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] std::byte Pattern(std::uint64_t Revision, std::size_t Index) noexcept
{
	return Index < 8 ? static_cast<std::byte>((Revision >> (Index * 8)) & 255)
		: static_cast<std::byte>((Revision * 13 + Index * 7) & 255);
}

template <std::size_t Count> [[nodiscard]] std::array<std::byte, Count> Bytes(std::uint64_t Revision) noexcept
{
	std::array<std::byte, Count> Value;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Value[Index] = Pattern(Revision, Index);
	}
	return Value;
}

[[nodiscard]] bool Valid(const FSnapshotLease& Lease, std::uint32_t Schema, std::uint64_t Revision, std::size_t Count) noexcept
{
	if (!Lease.IsValid() || Lease.GetSchema() != Schema || Lease.GetKey().Revision != Revision || Lease.GetBytes().size() != Count)
	{
		return false;
	}
	const std::span<const std::byte> View = Lease.GetBytes();
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		if (View[Index] != Pattern(Revision, Index))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] FSnapshotConfig Config(std::uint32_t Slots = 3, std::size_t MaxBytes = 128, std::uint32_t MaxLeases = 16) noexcept
{
	return {Slots, MaxBytes, MaxLeases, 4 * 1024 * 1024};
}

[[nodiscard]] bool Publications() noexcept
{
	FSnapshotStore Store;
	const auto Profile = Bytes<6000>(1);
	FSnapshotLease First;
	if (!Check(Store.Prepare(Config(3, Profile.size())) == ETransportStatus::Success
		&& Store.TryPublish(501, 1, Profile) == ETransportStatus::Success && Store.TryAcquireLatest(First) == ETransportStatus::Success
		&& Valid(First, 501, 1, Profile.size()), "profile-sized immutable publication preserves exact bytes beyond inline transport limit"))
	{
		return false;
	}
	const FSnapshotKey FirstKey = First.GetKey();
	for (std::uint64_t Revision = 2; Revision <= 30; ++Revision)
	{
		const auto Value = Bytes<6000>(Revision);
		FSnapshotLease Latest;
		if (!Check(Store.TryPublish(501, Revision, Value) == ETransportStatus::Success
			&& Store.TryAcquireLatest(Latest) == ETransportStatus::Success && Valid(Latest, 501, Revision, Value.size())
			&& First.GetKey() == FirstKey && Valid(First, 501, 1, Profile.size()),
			"slow reader retains original bytes across many bounded slot replacements"))
		{
			return false;
		}
	}
	FSnapshotLease Current;
	FSnapshotLease CurrentClone;
	if (!Check(Store.TryAcquireLatest(Current) == ETransportStatus::Success && Valid(Current, 501, 30, Profile.size()),
		"current publication is leased before repeated close"))
	{
		return false;
	}
	Store.Close();
	Store.Close();
	if (!Check(Current.TryClone(CurrentClone) == ETransportStatus::Success && Valid(CurrentClone, 501, 30, Profile.size()),
		"repeated close drops the current publication pin exactly once while retaining reader pins"))
	{
		return false;
	}
	Current.Reset();
	CurrentClone.Reset();
	FSnapshotLease Cloned;
	FSnapshotLease Rejected;
	if (!Check(Store.TryAcquireLatest(Rejected) == ETransportStatus::Closed && !Rejected.IsValid()
		&& Store.TryPublish(501, 31, Profile) == ETransportStatus::Closed
		&& First.TryClone(Cloned) == ETransportStatus::Success && Valid(Cloned, 501, 1, Profile.size()),
		"close blocks new store activity while old leases remain readable and cloneable"))
	{
		return false;
	}
	First.Reset();
	Cloned.Reset();
	if (!Check(Store.ResetQuiescent() == ETransportStatus::Success && Store.TryPublish(502, 1, Profile) == ETransportStatus::Success
		&& Store.TryAcquireLatest(First) == ETransportStatus::Success && First.GetKey().Pool != FirstKey.Pool,
		"quiescent reset reuses storage with a fresh pool identity and revision namespace"))
	{
		return false;
	}
	FSnapshotStore Metadata;
	FSnapshotLease EmptyBytes;
	return Check(Metadata.Prepare(Config(1, 0)) == ETransportStatus::Success && Metadata.TryPublish(7, 1, {}) == ETransportStatus::Success
		&& Metadata.TryAcquireLatest(EmptyBytes) == ETransportStatus::Success && EmptyBytes.GetBytes().empty()
		&& Metadata.TryPublish(7, 2, {}) == ETransportStatus::SnapshotSlotsFull, "one-slot metadata-only pool is valid and one-shot until reset");
}

[[nodiscard]] bool BoundsAndQuotas() noexcept
{
	FSnapshotStore Store;
	FSnapshotLease Out;
	if (!Check(Store.TryAcquireLatest(Out) == ETransportStatus::NotPrepared && !Out.IsValid()
		&& Out.GetKey() == FSnapshotKey{} && Out.GetSchema() == 0 && Out.GetBytes().empty()
		&& Out.TryClone(Out) == ETransportStatus::NotPrepared, "invalid lease getters and unprepared operations are defined")
		|| !Check(Store.Prepare(Config(3, 32, 3)) == ETransportStatus::Success
			&& Store.TryAcquireLatest(Out) == ETransportStatus::Empty, "empty prepared pool has no publication"))
	{
		return false;
	}
	std::array<FSnapshotLease, 3> Leases;
	for (std::uint64_t Revision = 1; Revision <= Leases.size(); ++Revision)
	{
		const auto Value = Bytes<32>(Revision);
		if (!Check(Store.TryPublish(8, Revision, Value) == ETransportStatus::Success
			&& Store.TryAcquireLatest(Leases[Revision - 1]) == ETransportStatus::Success, "each held revision occupies bounded immutable storage"))
		{
			return false;
		}
	}
	const FSnapshotKey Last = Leases[2].GetKey();
	const auto Fourth = Bytes<32>(4);
	if (!Check(Store.TryPublish(8, 4, Fourth) == ETransportStatus::SnapshotSlotsFull
		&& Store.TryAcquireLatest(Out) == ETransportStatus::LeaseLimit && !Out.IsValid()
		&& Leases[0].TryClone(Leases[2]) == ETransportStatus::LeaseLimit && Leases[2].GetKey() == Last
		&& Leases[0].TryClone(Leases[0]) == ETransportStatus::Success,
		"slot and external lease exhaustion preserve active state and outputs; self clone uses no quota"))
	{
		return false;
	}
	Leases[1].Reset();
	if (!Check(Store.TryAcquireLatest(Out) == ETransportStatus::Success && Out.GetKey() == Last && Valid(Out, 8, 3, 32),
		"slot exhaustion leaves the latest publication unchanged after lease quota becomes available"))
	{
		return false;
	}
	Out.Reset();
	if (!Check(Leases[0].TryClone(Out) == ETransportStatus::Success && Valid(Out, 8, 1, 32), "released lease quota becomes available to clone"))
	{
		return false;
	}
	Out.Reset();
	if (!Check(Store.TryPublish(8, 4, Fourth) == ETransportStatus::Success && Store.TryAcquireLatest(Out) == ETransportStatus::Success
		&& Valid(Out, 8, 4, 32), "released old revision slot permits retry of the same unconsumed revision"))
	{
		return false;
	}
	Out.Reset();
	Leases[0].Reset();
	Leases[2].Reset();
	const std::array<std::byte, 33> Oversize{};
	if (!Check(Store.TryPublish(0, 5, Fourth) == ETransportStatus::InvalidPayload
		&& Store.TryPublish(8, 0, Fourth) == ETransportStatus::InvalidPayload
		&& Store.TryPublish(8, 5, Oversize) == ETransportStatus::InvalidPayload
		&& Store.TryPublish(8, 4, Fourth) == ETransportStatus::RevisionNotIncreasing
		&& Store.TryPublish(8, 3, Fourth) == ETransportStatus::RevisionNotIncreasing
		&& Store.TryAcquireLatest(Out) == ETransportStatus::Success && Valid(Out, 8, 4, 32), "malformed or stale publications preserve active revision"))
	{
		return false;
	}
	Out.Reset();
	const auto Maximum = Bytes<32>(std::numeric_limits<std::uint64_t>::max());
	return Check(Store.TryPublish(8, std::numeric_limits<std::uint64_t>::max(), Maximum) == ETransportStatus::Success
		&& Store.TryPublish(8, 1, Fourth) == ETransportStatus::RevisionNotIncreasing, "maximum explicit revision is usable but never wraps");
}

[[nodiscard]] bool Preparation() noexcept
{
	FSnapshotStore Store;
	const auto Value = Bytes<64>(1);
	if (!Check(Store.Prepare(Config(3, 64)) == ETransportStatus::Success && Store.TryPublish(11, 1, Value) == ETransportStatus::Success,
		"preparation fixture starts with a usable active publication"))
	{
		return false;
	}
	FSnapshotConfig Replacement = Config(4, 128);
	FChannelCapacity Capacity;
	FSnapshotStore Measurement;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(FSnapshotStore::Measure(Replacement, Capacity) == ETransportStatus::Success && Capacity.AllocationCount == 3
		&& Measurement.Prepare(Replacement) == ETransportStatus::Success
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount,
		"measure predicts shared state, metadata and byte buffer allocations"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		ETransportStatus Result;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Result = Store.Prepare(Replacement);
		}
		FSnapshotLease Lease;
		if (!Check(Result == ETransportStatus::AllocationFailure && Store.TryAcquireLatest(Lease) == ETransportStatus::Success
			&& Valid(Lease, 11, 1, 64), "every preparation allocation failure preserves usable prior publication"))
		{
			return false;
		}
	}
	FSnapshotLease Held;
	if (!Check(Store.TryAcquireLatest(Held) == ETransportStatus::Success, "retained lease acquired"))
	{
		return false;
	}
	const std::size_t RetainedBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Store.Prepare(Replacement) == ETransportStatus::Busy && Store.ResetQuiescent() == ETransportStatus::Busy
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == RetainedBefore, "retained leases forbid replacement/reset without allocating"))
	{
		return false;
	}
	Held.Reset();
	const FChannelCapacity Sentinel{99, 98};
	FChannelCapacity Out = Sentinel;
	const std::size_t LimitBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FSnapshotConfig Invalid = Replacement;
	Invalid.Slots = 0;
	if (!Check(FSnapshotStore::Measure(Invalid, Out) == ETransportStatus::InvalidConfiguration && Out == Sentinel,
		"zero slot configuration rejects without changing measurement"))
	{
		return false;
	}
	Invalid = Replacement;
	Invalid.MaxLeases = 0;
	if (!Check(Store.Prepare(Invalid) == ETransportStatus::InvalidConfiguration, "zero external lease capacity rejects"))
	{
		return false;
	}
	Invalid = Replacement;
	Invalid.MaxBytes = std::numeric_limits<std::size_t>::max();
	if (!Check(Store.Prepare(Invalid) == ETransportStatus::CapacityExceeded, "slot byte product overflow rejects before multiplication"))
	{
		return false;
	}
	Invalid = Replacement;
	Invalid.MaxReservedBytes = Capacity.ReservedBytes - 1;
	if (!Check(Store.Prepare(Invalid) == ETransportStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == LimitBefore, "all invalid capacities reject before allocation"))
	{
		return false;
	}
	Invalid.MaxReservedBytes = Capacity.ReservedBytes;
	return Check(Store.Prepare(Invalid) == ETransportStatus::Success, "exact measured snapshot payload budget prepares");
}

[[nodiscard]] bool CloseRace()
{
	for (bool bCloseWins : std::array<bool, 2>{{true, false}})
	{
		FSnapshotStore Store;
		const auto First = Bytes<64>(1);
		const auto Second = Bytes<64>(2);
		FSnapshotLease Held;
		if (!Check(Store.Prepare(Config(3, 64)) == ETransportStatus::Success && Store.TryPublish(71, 1, First) == ETransportStatus::Success
			&& Store.TryAcquireLatest(Held) == ETransportStatus::Success, "snapshot close race fixture prepares"))
		{
			return false;
		}
		std::barrier Copied(2);
		std::barrier Commit(2);
		std::barrier Finished(2);
		ETransportStatus Prepared = ETransportStatus::NotPrepared;
		ETransportStatus Published = ETransportStatus::NotPrepared;
		std::thread Publisher([&]
		{
			FSnapshotTestAccess::FReservation Reservation;
			Prepared = FSnapshotTestAccess::Prepare(Store, 2, Second, Reservation);
			Copied.arrive_and_wait();
			Commit.arrive_and_wait();
			Published = FSnapshotTestAccess::Commit(Store, Reservation);
			Finished.arrive_and_wait();
		});
		Copied.arrive_and_wait();
		FSnapshotLease Before;
		bool bPassed = Prepared == ETransportStatus::Success && Store.TryAcquireLatest(Before) == ETransportStatus::Success
			&& Valid(Before, 71, 1, 64);
		Before.Reset();
		if (bCloseWins)
		{
			Store.Close();
		}
		Commit.arrive_and_wait();
		Finished.arrive_and_wait();
		if (bCloseWins)
		{
			bPassed &= Published == ETransportStatus::Closed && Store.TryAcquireLatest(Before) == ETransportStatus::Closed;
		}
		else
		{
			bPassed &= Published == ETransportStatus::Success && Store.TryAcquireLatest(Before) == ETransportStatus::Success
				&& Valid(Before, 71, 2, 64);
			Store.Close();
		}
		bPassed &= Valid(Held, 71, 1, 64);
		Publisher.join();
		if (!Check(bPassed, "copy/commit barriers preserve old reader and close/publication winner semantics"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool LifetimeAndEndpoints()
{
	FSnapshotLease Held;
	FSnapshotKey OldKey;
	const auto Data = Bytes<128>(1);
	{
		FSnapshotStore Store;
		if (!Check(Store.Prepare(Config()) == ETransportStatus::Success && Store.TryPublish(61, 1, Data) == ETransportStatus::Success
			&& Store.TryAcquireLatest(Held) == ETransportStatus::Success, "store lifetime fixture publishes lease"))
		{
			return false;
		}
		OldKey = Held.GetKey();
	}
	bool bLastRelease = false;
	std::thread Last([Lease = std::move(Held), &bLastRelease]() mutable
	{
		FSnapshotLease Clone;
		bLastRelease = Valid(Lease, 61, 1, 128) && Lease.TryClone(Clone) == ETransportStatus::Success;
		Lease.Reset();
		bLastRelease &= Valid(Clone, 61, 1, 128);
	});
	Last.join();
	if (!Check(bLastRelease && !Held.IsValid(), "lease and clone outlive store and release their last storage reference on another thread"))
	{
		return false;
	}
	FEndpointRegistry Registry;
	FEndpointRegistryConfig RegistryConfig;
	RegistryConfig.MaxEndpoints = 2;
	RegistryConfig.MaxActivePairs = 1;
	RegistryConfig.PairStorageSlots = 1;
	RegistryConfig.Channel = {1, 16, 16384};
	RegistryConfig.bEnableSnapshots = true;
	RegistryConfig.Snapshots = Config();
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	if (!Check(Registry.Prepare(RegistryConfig) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(1, A) == ETransportStatus::Success && Registry.RegisterEndpoint(2, B) == ETransportStatus::Success
		&& Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
		&& First.Send.TryPublishSnapshot(61, 1, Data) == ETransportStatus::Success
		&& Second.Receive.TryAcquireSnapshot(Held) == ETransportStatus::Success && Valid(Held, 61, 1, 128),
		"enabled endpoint direction owns a prepared snapshot publication store"))
	{
		return false;
	}
	const FSnapshotKey PairKey = Held.GetKey();
	FSnapshotLease ExactRequest;
	if (!Check(First.Send.TryAcquirePublishedSnapshot(ExactRequest) == ETransportStatus::Success && ExactRequest.GetKey() == PairKey,
		"producer can retain exact publication for a future owned request before queue admission"))
	{
		return false;
	}
	ExactRequest.Reset();
	if (!Check(Registry.DisconnectPair(Pair) == ETransportStatus::Success, "disconnect closes snapshot directions"))
	{
		return false;
	}
	First = {};
	Second = {};
	FPairHandle Reused;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Registry.ReclaimRetired() == 0 && Registry.Prepare(RegistryConfig) == ETransportStatus::Busy
		&& Registry.Connect(A, B, Reused, First, Second) == ETransportStatus::RetirementCapacity
		&& Valid(Held, 61, 1, 128) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
		"pair uniqueness alone cannot recycle child state retained by a snapshot lease"))
	{
		return false;
	}
	Held.Reset();
	if (!Check(Registry.ReclaimRetired() == 1 && Registry.Connect(A, B, Reused, First, Second) == ETransportStatus::Success
		&& First.Send.TryPublishSnapshot(62, 1, Data) == ETransportStatus::Success
		&& Second.Receive.TryAcquireSnapshot(Held) == ETransportStatus::Success && Held.GetKey().Pool != PairKey.Pool
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before,
		"releasing last child lease permits allocation-free reuse with fresh pool identity"))
	{
		return false;
	}
	Registry.Shutdown();
	return Check(Valid(Held, 62, 1, 128) && Held.GetKey().Pool != OldKey.Pool, "shutdown preserves independently leased child bytes");
}

[[nodiscard]] bool RegistryPreparation() noexcept
{
	FEndpointRegistryConfig Config;
	Config.MaxEndpoints = 2;
	Config.MaxActivePairs = 1;
	Config.PairStorageSlots = 1;
	Config.Channel = {1, 16, 16384};
	Config.Snapshots = {3, 64, 8, 16384};
	FChannelCapacity Disabled;
	FChannelCapacity Enabled;
	FChannelCapacity Snapshot;
	if (!Check(FEndpointRegistry::Measure(Config, Disabled) == ETransportStatus::Success
		&& FSnapshotStore::Measure(Config.Snapshots, Snapshot) == ETransportStatus::Success, "disabled snapshot registry footprint is measurable"))
	{
		return false;
	}
	Config.bEnableSnapshots = true;
	if (!Check(FEndpointRegistry::Measure(Config, Enabled) == ETransportStatus::Success
		&& Enabled.ReservedBytes == Disabled.ReservedBytes + 2 * Snapshot.ReservedBytes
		&& Enabled.AllocationCount == Disabled.AllocationCount + 2 * Snapshot.AllocationCount,
		"optional endpoint stores add exactly the two measured child pools"))
	{
		return false;
	}
	FEndpointRegistry Registry;
	FEndpointHandle A;
	FEndpointHandle B;
	FPairHandle Pair;
	FDuplexPort First;
	FDuplexPort Second;
	const auto Value = Bytes<64>(1);
	FSnapshotLease Lease;
	if (!Check(Registry.Prepare(Config) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
		&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
		&& First.Send.TryPublishSnapshot(37, 1, Value) == ETransportStatus::Success
		&& Second.Receive.TryAcquireSnapshot(Lease) == ETransportStatus::Success, "enabled registry fault fixture publishes original immutable bytes"))
	{
		return false;
	}
	const FSnapshotKey Original = Lease.GetKey();
	Lease.Reset();
	First = {};
	Second = {};
	FEndpointRegistryConfig Replacement = Config;
	Replacement.PairStorageSlots = 2;
	FEndpointRegistry Measurement;
	FChannelCapacity Capacity;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(FEndpointRegistry::Measure(Replacement, Capacity) == ETransportStatus::Success
		&& Measurement.Prepare(Replacement) == ETransportStatus::Success
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount,
		"enabled pool allocation measurement includes every child state, metadata and byte buffer"))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		ETransportStatus Result;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Result = Registry.Prepare(Replacement);
		}
		if (!Check(Result == ETransportStatus::AllocationFailure && FEndpointTestAccess::Acquire(Registry, Pair, Lease) == ETransportStatus::Success
			&& Lease.GetKey() == Original && Valid(Lease, 37, 1, 64), "every enabled registry allocation fault preserves the prior usable child publication"))
		{
			return false;
		}
		Lease.Reset();
	}
	Replacement.MaxReservedBytes = Capacity.ReservedBytes - 1;
	const std::size_t LimitBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Registry.Prepare(Replacement) == ETransportStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == LimitBefore, "registry budget includes all snapshot storage before allocation"))
	{
		return false;
	}
	++Replacement.MaxReservedBytes;
	return Check(Registry.Prepare(Replacement) == ETransportStatus::Success, "exact enabled registry footprint budget prepares");
}

[[nodiscard]] bool RegistryLifetime()
{
	FSnapshotLease Held;
	const auto Value = Bytes<64>(1);
	{
		FEndpointRegistry Registry;
		FEndpointRegistryConfig Config;
		Config.MaxEndpoints = 2;
		Config.MaxActivePairs = 1;
		Config.PairStorageSlots = 1;
		Config.Channel = {1, 16, 16384};
		Config.bEnableSnapshots = true;
		Config.Snapshots = {3, 64, 8, 16384};
		FEndpointHandle A;
		FEndpointHandle B;
		FPairHandle Pair;
		FDuplexPort First;
		FDuplexPort Second;
		if (!Check(Registry.Prepare(Config) == ETransportStatus::Success && Registry.RegisterEndpoint(1, A) == ETransportStatus::Success
			&& Registry.RegisterEndpoint(2, B) == ETransportStatus::Success && Registry.Connect(A, B, Pair, First, Second) == ETransportStatus::Success
			&& Second.Send.TryPublishSnapshot(82, 1, Value) == ETransportStatus::Success
			&& First.Receive.TryAcquireSnapshot(Held) == ETransportStatus::Success, "reverse endpoint snapshot direction publishes an independently retained lease"))
		{
			return false;
		}
	}
	bool bPassed = false;
	std::thread Last([Lease = std::move(Held), &bPassed]
	{
		bPassed = Valid(Lease, 82, 1, 64);
	});
	Last.join();
	return Check(bPassed, "child snapshot state survives registry, ports and pair destruction and final release on another thread");
}

[[nodiscard]] bool Concurrent()
{
	FSnapshotStore Store;
	const auto Initial = Bytes<128>(1);
	if (!Check(Store.Prepare(Config(8, 128, 128)) == ETransportStatus::Success && Store.TryPublish(44, 1, Initial) == ETransportStatus::Success,
		"concurrent snapshot fixture prepares"))
	{
		return false;
	}
	std::barrier Warmed(4);
	std::array<bool, 3> Passed{{true, true, true}};
	std::array<std::size_t, 3> Allocations{};
	std::array<std::size_t, 3> Attempts{};
	auto Read = [&](std::size_t Index)
	{
		Passed[Index] = AllocationProbe::Calibrate();
		FSnapshotLease Held;
		Passed[Index] &= Store.TryAcquireLatest(Held) == ETransportStatus::Success;
		Warmed.arrive_and_wait();
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		AllocationProbe::Begin();
		for (;;)
		{
			if (Held.IsValid())
			{
				FSnapshotLease Clone;
				const ETransportStatus Cloned = Held.TryClone(Clone);
				Passed[Index] &= Valid(Held, 44, Held.GetKey().Revision, 128)
					&& (Cloned == ETransportStatus::Success ? Valid(Clone, 44, Held.GetKey().Revision, 128) : Cloned == ETransportStatus::Busy);
				Held.Reset();
			}
			const ETransportStatus Status = Store.TryAcquireLatest(Held);
			if (Status == ETransportStatus::Closed)
			{
				break;
			}
			Passed[Index] &= Status == ETransportStatus::Success || Status == ETransportStatus::Busy;
		}
		Allocations[Index] = AllocationProbe::End();
		Attempts[Index] = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	};
	std::thread Left(Read, 0);
	std::thread Right(Read, 1);
	std::thread Publisher([&]
	{
		Passed[2] = AllocationProbe::Calibrate();
		Warmed.arrive_and_wait();
		const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		AllocationProbe::Begin();
		for (std::uint64_t Revision = 2; Revision <= 10000;)
		{
			const auto Value = Bytes<128>(Revision);
			const ETransportStatus Status = Store.TryPublish(44, Revision, Value);
			if (Status == ETransportStatus::Success)
			{
				++Revision;
			}
			else
			{
				Passed[2] &= Status == ETransportStatus::SnapshotSlotsFull;
			}
		}
		Store.Close();
		Allocations[2] = AllocationProbe::End();
		Attempts[2] = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	Warmed.arrive_and_wait();
	Publisher.join();
	Left.join();
	Right.join();
	return Check(Passed[0] && Passed[1] && Passed[2] && Allocations == std::array<std::size_t, 3>{}
		&& Attempts == std::array<std::size_t, 3>{}, "concurrent publisher/readers/clones retain coherent bytes with zero hot-path allocations on actual threads");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AITransport::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "publication" || Selected == "all")
	{
		bPassed &= Publications();
	}
	if (Selected == "bounds" || Selected == "all")
	{
		bPassed &= BoundsAndQuotas();
	}
	if (Selected == "preparation" || Selected == "all")
	{
		bPassed &= Preparation();
	}
	if (Selected == "close" || Selected == "all")
	{
		bPassed &= CloseRace();
	}
	if (Selected == "lifetime" || Selected == "all")
	{
		bPassed &= LifetimeAndEndpoints();
	}
	if (Selected == "concurrent" || Selected == "all")
	{
		bPassed &= Concurrent();
	}
	if (Selected == "registry" || Selected == "all")
	{
		bPassed &= RegistryPreparation();
	}
	if (Selected == "registrylife" || Selected == "all")
	{
		bPassed &= RegistryLifetime();
	}
	if (Selected != "all" && Selected != "publication" && Selected != "bounds" && Selected != "preparation"
		&& Selected != "close" && Selected != "lifetime" && Selected != "concurrent" && Selected != "registry" && Selected != "registrylife")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
