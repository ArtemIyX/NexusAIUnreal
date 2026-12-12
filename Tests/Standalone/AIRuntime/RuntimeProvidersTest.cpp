#include "AIRuntime/RuntimeProviders.h"
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeProvidersState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <algorithm>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
struct FProviderTestAccess
{
	static void ExhaustSequence(FProviderLedger& Ledger, FProviderBinding Binding) noexcept { Ledger.State->Bindings[Binding.Slot].NextSequence = UINT64_MAX; }
	static void ExhaustIncarnation(FProviderLedger& Ledger) noexcept { Ledger.NextIncarnation = UINT64_MAX; }
	static void ExhaustTicket(FProviderLedger& Ledger, FProviderTicket& Ticket) noexcept
	{
		Ledger.State->Tickets[Ticket.Slot].Generation = UINT64_MAX; Ticket.Generation = UINT64_MAX;
	}
	static std::uint64_t Tick(const FProviderLedger& Ledger) noexcept { return Ledger.State->OwnerTick; }
	static std::uint64_t Retained(const FProviderLedger& Ledger) noexcept { return Ledger.State->RetainedBytes; }
};
constexpr FProviderPeerKey Peer{41, 2, 3};
FProviderLedgerConfig Config()
{
	FProviderLedgerConfig Result;
	Result.MaxBindings = 2; Result.MaxTicketsPerBinding = 2; Result.MaxInputBytes = 64; Result.MaxResultBytes = 64;
	Result.MaxRetainedRevisions = 4; Result.MaxRetainedDataBytes = 1024 * 1024; Result.MaxReservedBytes = 8 * 1024 * 1024;
	Result.DefaultLifetimeTicks = 3; Result.MaxLifetimeTicks = 10;
	return Result;
}
FProviderDescriptor External(std::uint64_t Id = 17)
{
	return {Id, EProviderMode::ExternalAsync, 3, EProviderUnits::Metres, Peer, 7, 8, 2};
}
FProviderDataLease Data(std::byte Value = std::byte{1})
{
	std::array<std::byte, 40> Revision; Revision.fill(Value);
	const std::array<std::byte, 4> Bytes{{Value, std::byte{2}, std::byte{3}, std::byte{4}}};
	FProviderDataLease Result;
	if (FProviderData::Prepare(1, Revision, Bytes, Result) != EProviderStatus::Ready) { return {}; }
	return Result;
}
bool Submit(FProviderLedger& Ledger, FProviderBinding Binding, const FProviderDataLease& Revision,
	std::uint64_t Tick, FProviderTicket& Out, FProviderDispatchView& View, std::uint64_t Expiry = 0)
{
	const std::array<std::byte, 2> Input{{std::byte{5}, std::byte{6}}};
	FProviderReservation Reservation;
	return Ledger.Reserve(Binding, Tick, {1, 7, Expiry, Input, Revision}, Reservation, View) == EProviderStatus::Ready
		&& Ledger.Commit(Reservation, Out) == EProviderStatus::Ready;
}
bool DataAndLocal()
{
	auto A = Data(); auto B = Data(std::byte{9});
	REQUIRE(A && B);
	auto Settings = Config(); Settings.MaxRetainedRevisions = 1; Settings.MaxRetainedDataBytes = A->GetRetainedBytes();
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	FProviderBinding Binding;
	const FProviderDescriptor Local{10, EProviderMode::LocalImmutable, 1};
	REQUIRE(Ledger.Bind(Local, A, Binding) == EProviderStatus::Ready);
	FProviderDataLease Lease;
	REQUIRE(Ledger.AcquireLocal(Binding, 1, 1, A->GetRevision(), Lease) == EProviderStatus::Ready && Lease.get() == A.get());
	const auto Saved = Lease;
	REQUIRE(Ledger.AcquireLocal(Binding, 2, 1, A->GetRevision(), Lease) == EProviderStatus::Unsupported && Lease.get() == Saved.get());
	REQUIRE(Ledger.AcquireLocal(Binding, 1, 2, A->GetRevision(), Lease) == EProviderStatus::Invalid && Lease.get() == Saved.get());
	REQUIRE(Ledger.AcquireLocal(Binding, 1, 1, B->GetRevision(), Lease) == EProviderStatus::StaleRevision && Lease.get() == Saved.get());
	FProviderBinding Replacement;
	REQUIRE(Ledger.Replace(Binding, Local, B, Replacement) == EProviderStatus::Ready && Replacement != Binding);
	REQUIRE(Ledger.AcquireLocal(Binding, 1, 1, A->GetRevision(), Lease) == EProviderStatus::StaleBinding);
	REQUIRE(Ledger.AcquireLocal(Replacement, 1, 1, B->GetRevision(), Lease) == EProviderStatus::Ready && Lease.get() == B.get());
	REQUIRE(FProviderTestAccess::Retained(Ledger) == B->GetRetainedBytes());
	FProviderLedger Foreign; REQUIRE(Foreign.Prepare(Settings) == EProviderStatus::Ready);
	REQUIRE(Foreign.AcquireLocal(Replacement, 1, 1, B->GetRevision(), Lease) == EProviderStatus::StaleBinding);
	REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	REQUIRE(Ledger.AcquireLocal(Replacement, 1, 1, B->GetRevision(), Lease) == EProviderStatus::StaleBinding);
	REQUIRE(Saved->GetBytes()[0] == std::byte{1});
	std::thread Releaser([Owned = std::move(Lease)]() mutable noexcept { Owned.reset(); });
	Releaser.join();
	return true;
}
bool Reservation()
{
	auto Revision = Data(); REQUIRE(Revision);
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Config()) == EProviderStatus::Ready);
	FProviderBinding Binding; REQUIRE(Ledger.Bind(External(), {}, Binding) == EProviderStatus::Ready);
	std::array<std::byte, 2> Input{{std::byte{1}, std::byte{2}}};
	FProviderReservation First, Second;
	FProviderDispatchView View;
	REQUIRE(Ledger.Reserve(Binding, 1, {1, 7, 0, Input, Revision}, First, View) == EProviderStatus::Ready);
	REQUIRE(View.Key == (FProviderWireKey{17, 1, 1}) && View.ExpiryTick == 4);
	Input[0] = std::byte{9};
	REQUIRE(View.Input[0] == std::byte{1} && View.Data[0] == std::byte{1});
	const auto Saved = View;
	REQUIRE(Ledger.Reserve(Binding, 1, {1, 7, 0, Input, Revision}, Second, View) == EProviderStatus::Busy && View.Key == Saved.Key);
	REQUIRE(Ledger.Prepare(Config()) == EProviderStatus::Busy && Ledger.Reset() == EProviderStatus::Busy);
	REQUIRE(Ledger.Abort(First) == EProviderStatus::Ready);
	REQUIRE(Ledger.Reserve(Binding, 1, {1, 7, 0, Input, Revision}, Second, View) == EProviderStatus::Ready && Second != First && View.Key.Sequence == 1);
	FProviderTicket Ticket;
	REQUIRE(Ledger.Commit(First, Ticket) == EProviderStatus::StaleTicket && Ledger.Commit(Second, Ticket) == EProviderStatus::Ready);
	FProviderTicket Other; FProviderDispatchView OtherView;
	REQUIRE(Submit(Ledger, Binding, Revision, 1, Other, OtherView) && OtherView.Key.Sequence == 2);
	REQUIRE(Ledger.Reserve(Binding, 1, {1, 7, 0, Input, Revision}, First, View) == EProviderStatus::Full);
	FProviderBinding OtherBinding; REQUIRE(Ledger.Bind(External(18), {}, OtherBinding) == EProviderStatus::Ready);
	FProviderTicket Independent;
	REQUIRE(Submit(Ledger, OtherBinding, Revision, 1, Independent, OtherView));
	REQUIRE(Ledger.RequestCancel(Ticket, 1) == EProviderStatus::Ready);
	std::array<std::byte, 64> Bytes; FProviderResult Result;
	REQUIRE(Ledger.Poll(Ticket, Bytes, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Cancelled);
	REQUIRE(Ledger.Poll(Ticket, Bytes, Result) == EProviderStatus::StaleTicket);
	return true;
}
bool Results()
{
	auto Revision = Data(); REQUIRE(Revision);
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Config()) == EProviderStatus::Ready);
	FProviderBinding Binding; REQUIRE(Ledger.Bind(External(), {}, Binding) == EProviderStatus::Ready);
	FProviderTicket Ticket; FProviderDispatchView View;
	REQUIRE(Submit(Ledger, Binding, Revision, 1, Ticket, View, 3));
	const auto Key = View.Key;
	std::array<std::byte, 3> Payload{{std::byte{4}, std::byte{5}, std::byte{6}}};
	for (std::size_t Field = 0; Field < 3; ++Field)
	{
		auto Wrong = Peer;
		if (Field == 0) { ++Wrong.Source; } else if (Field == 1) { ++Wrong.Generation; } else { ++Wrong.Connection; }
		REQUIRE(Ledger.AdmitResult(100, Wrong, Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::Invalid
			&& FProviderTestAccess::Tick(Ledger) == 1);
	}
	for (std::size_t Field = 0; Field < 3; ++Field)
	{
		auto Wrong = Key;
		if (Field == 0) { ++Wrong.Provider; } else if (Field == 1) { ++Wrong.Incarnation; } else { ++Wrong.Sequence; }
		REQUIRE(Ledger.AdmitResult(100, Peer, Wrong, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::StaleTicket
			&& FProviderTestAccess::Tick(Ledger) == 1);
	}
	for (std::size_t Field = 0; Field < Revision->GetRevision().size(); ++Field)
	{
		std::array<std::byte, 40> Wrong; std::copy(Revision->GetRevision().begin(), Revision->GetRevision().end(), Wrong.begin());
		Wrong[Field] ^= std::byte{1};
		REQUIRE(Ledger.AdmitResult(100, Peer, Key, 1, 8, Wrong, EProviderStatus::Ready, Payload) == EProviderStatus::StaleRevision
			&& FProviderTestAccess::Tick(Ledger) == 1);
	}
	REQUIRE(Ledger.AdmitResult(2, Peer, Key, 2, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::Invalid);
	REQUIRE(Ledger.AdmitResult(2, Peer, Key, 1, 9, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::Invalid);
	REQUIRE(Ledger.AdmitResult(2, Peer, Key, 1, 8, Revision->GetRevision(), EProviderStatus::Pending, Payload) == EProviderStatus::Invalid);
	REQUIRE(Ledger.AdmitResult(2, Peer, Key, 1, 8, Revision->GetRevision(), static_cast<EProviderStatus>(255), Payload) == EProviderStatus::Invalid);
	REQUIRE(Ledger.AdmitResult(3, Peer, Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::Ready);
	REQUIRE(Ledger.AdmitResult(3, Peer, Key, 1, 8, Revision->GetRevision(), EProviderStatus::Failed, {}) == EProviderStatus::StaleTicket);
	std::array<std::byte, 3> Bytes; Bytes.fill(std::byte{99});
	FProviderResult Result; Result.CompletionTick = 999;
	REQUIRE(Ledger.Poll(Ticket, std::span{Bytes}.first(2), Result) == EProviderStatus::CapacityExceeded && Bytes[0] == std::byte{99} && Result.CompletionTick == 999);
	REQUIRE(Ledger.Poll(Ticket, Bytes, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Ready && Result.CompletionTick == 3 && Bytes == Payload);
	REQUIRE(Submit(Ledger, Binding, Revision, 3, Ticket, View, 4));
	REQUIRE(Ledger.Tick(4) == EProviderStatus::Ready && Ledger.Poll(Ticket, Bytes, Result) == EProviderStatus::Pending);
	REQUIRE(Ledger.AdmitResult(5, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::Expired);
	REQUIRE(Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Expired);
	REQUIRE(Ledger.Tick(4) == EProviderStatus::Invalid && FProviderTestAccess::Tick(Ledger) == 5);
	REQUIRE(Submit(Ledger, Binding, Revision, 5, Ticket, View));
	REQUIRE(Ledger.AdmitResult(5, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::StaleRevision, {}) == EProviderStatus::Ready
		&& Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::StaleRevision);
	REQUIRE(Submit(Ledger, Binding, Revision, 6, Ticket, View) && Ledger.RequestCancel(Ticket, 6) == EProviderStatus::Ready);
	REQUIRE(Ledger.AdmitResult(6, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Payload) == EProviderStatus::StaleTicket
		&& Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Cancelled);
	REQUIRE(Submit(Ledger, Binding, Revision, 7, Ticket, View)
		&& Ledger.AdmitResult(7, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, {}) == EProviderStatus::Ready);
	REQUIRE(Ledger.RequestCancel(Ticket, 7) == EProviderStatus::StaleTicket && Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready
		&& Result.Outcome == EProviderStatus::Ready);
	REQUIRE(Submit(Ledger, Binding, Revision, 8, Ticket, View) && Ledger.Tick(9) == EProviderStatus::Ready);
	REQUIRE(Ledger.AdmitResult(8, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, {}) == EProviderStatus::Invalid
		&& Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Pending && FProviderTestAccess::Tick(Ledger) == 9);
	REQUIRE(Ledger.RequestCancel(Ticket, 9) == EProviderStatus::Ready && Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready);
	FProviderReservation Reservation;
	REQUIRE(Ledger.Reserve(Binding, UINT64_MAX - 1, {1, 7, 0, {}, Revision}, Reservation, View) == EProviderStatus::Invalid
		&& FProviderTestAccess::Tick(Ledger) == 9);
	REQUIRE(Submit(Ledger, Binding, Revision, UINT64_MAX - 1, Ticket, View, UINT64_MAX - 1) && Ledger.Tick(UINT64_MAX) == EProviderStatus::Ready
		&& Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Expired);
	return true;
}
bool Replacement()
{
	auto Revision = Data(); REQUIRE(Revision);
	FProviderLedger Ledger; auto Settings = Config(); Settings.MaxTicketsPerBinding = 1;
	auto Descriptor = External(); Descriptor.MaxInFlight = 1;
	REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	FProviderBinding Binding; REQUIRE(Ledger.Bind(Descriptor, {}, Binding) == EProviderStatus::Ready);
	FProviderTicket Old; FProviderDispatchView View; REQUIRE(Submit(Ledger, Binding, Revision, 1, Old, View));
	const auto OldKey = View.Key;
	auto Invalid = Descriptor; Invalid.Units = static_cast<EProviderUnits>(255);
	FProviderBinding Sentinel = Binding;
	REQUIRE(Ledger.Replace(Binding, Invalid, {}, Sentinel) == EProviderStatus::Invalid && Sentinel == Binding);
	REQUIRE(Ledger.Replace(Binding, Descriptor, {}, Sentinel) == EProviderStatus::Ready);
	FProviderTicket Fresh; REQUIRE(!Submit(Ledger, Sentinel, Revision, 1, Fresh, View));
	FProviderResult Result;
	REQUIRE(Ledger.Poll(Old, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Replaced);
	REQUIRE(Submit(Ledger, Sentinel, Revision, 1, Fresh, View) && View.Key.Incarnation != OldKey.Incarnation && View.Key.Sequence == 1);
	REQUIRE(Ledger.AdmitResult(1, Peer, OldKey, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, {}) == EProviderStatus::StaleTicket);
	REQUIRE(Ledger.RequestCancel(Fresh, 1) == EProviderStatus::Ready && Ledger.Poll(Fresh, {}, Result) == EProviderStatus::Ready);
	FProviderTestAccess::ExhaustSequence(Ledger, Sentinel);
	FProviderReservation Reservation;
	REQUIRE(Ledger.Reserve(Sentinel, 1, {1, 7, 0, {}, Revision}, Reservation, View) == EProviderStatus::IdentityExhausted);
	REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready && Ledger.Bind(Descriptor, {}, Binding) == EProviderStatus::Ready);
	REQUIRE(Submit(Ledger, Binding, Revision, 0, Fresh, View) && View.Key.Incarnation > OldKey.Incarnation);
	FProviderTestAccess::ExhaustTicket(Ledger, Fresh);
	Ledger.Stop();
	REQUIRE(Ledger.Poll(Fresh, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Stopped);
	REQUIRE(Ledger.Reset() == EProviderStatus::Ready);
	REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	FProviderTestAccess::ExhaustIncarnation(Ledger);
	REQUIRE(Ledger.Bind(Descriptor, {}, Binding) == EProviderStatus::IdentityExhausted);
	return true;
}
bool RetentionAndQuota()
{
	auto A = Data(); auto B = Data(std::byte{2}); REQUIRE(A && B);
	auto Settings = Config(); Settings.MaxRetainedRevisions = 1; Settings.MaxRetainedDataBytes = A->GetRetainedBytes();
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	FProviderBinding Binding, Other;
	REQUIRE(Ledger.Bind(External(), {}, Binding) == EProviderStatus::Ready && Ledger.Bind(External(18), {}, Other) == EProviderStatus::Ready);
	FProviderTicket Ticket, Second; FProviderDispatchView View;
	REQUIRE(Submit(Ledger, Binding, A, 1, Ticket, View));
	REQUIRE(!Submit(Ledger, Other, B, 1, Second, View) && FProviderTestAccess::Retained(Ledger) == A->GetRetainedBytes());
	REQUIRE(Ledger.RequestCancel(Ticket, 1) == EProviderStatus::Ready);
	REQUIRE(!Submit(Ledger, Other, B, 1, Second, View));
	FProviderResult Result;
	REQUIRE(Ledger.Poll(Ticket, {}, Result) == EProviderStatus::Ready);
	REQUIRE(Submit(Ledger, Other, B, 1, Second, View) && View.Key.Sequence == 1);
	auto Only = Data(std::byte{7});
	REQUIRE(Only);
	std::barrier Gate(2);
	bool bRead = false;
	std::thread Releaser([Owned = std::move(Only), &Gate, &bRead]() mutable noexcept
	{
		Gate.arrive_and_wait();
		bRead = Owned->GetBytes()[0] == std::byte{7};
		Owned.reset();
	});
	Gate.arrive_and_wait(); Releaser.join();
	REQUIRE(!Only && bRead);
	Ledger.Stop();
	REQUIRE(Ledger.Poll(Second, {}, Result) == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Stopped);
	return true;
}
bool Hot()
{
	auto A = Data(); auto B = Data(std::byte{2}); REQUIRE(A && B);
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Config()) == EProviderStatus::Ready);
	FProviderBinding Binding; REQUIRE(Ledger.Bind(External(), {}, Binding) == EProviderStatus::Ready);
	bool bGood = true; bool bCalibrated = false; std::size_t Attempts = 999; std::size_t Heap = 999;
	std::thread Owner([&]() noexcept
	{
		const auto CalibrationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		RuntimeSupport::FBuffer<std::byte> Calibration;
		bCalibrated = Calibration.TryResize(1) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationStart + 1
			&& AITransport::Tests::AllocationProbe::Calibrate();
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Failure(0);
			AITransport::Tests::AllocationProbe::Begin();
			for (std::uint64_t Tick = 1; Tick <= 64; ++Tick)
			{
				FProviderTicket Ticket; FProviderDispatchView View;
				bGood &= Submit(Ledger, Binding, Tick % 2 == 0 ? A : B, Tick, Ticket, View);
				const std::array<std::byte, 2> Value{{std::byte{5}, std::byte{6}}};
				const auto& Revision = Tick % 2 == 0 ? A : B;
				bGood &= Ledger.AdmitResult(Tick, Peer, View.Key, 1, 8, Revision->GetRevision(), EProviderStatus::Ready, Value) == EProviderStatus::Ready;
				std::array<std::byte, 2> Bytes; FProviderResult Result;
				bGood &= Ledger.Poll(Ticket, Bytes, Result) == EProviderStatus::Ready && Bytes == Value;
				bGood &= Ledger.Tick(Tick) == EProviderStatus::Ready;
				if (Tick == 32)
				{
					FProviderBinding Replacement;
					bGood &= Ledger.Replace(Binding, External(), {}, Replacement) == EProviderStatus::Ready;
					Binding = Replacement;
				}
			}
			Ledger.Stop();
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	Owner.join();
	REQUIRE(bGood && bCalibrated && Heap == 0 && Attempts == 0);
	return true;
}
bool AddressReuse()
{
	auto Revision = Data(); REQUIRE(Revision);
	alignas(FProviderLedger) std::array<std::byte, sizeof(FProviderLedger)> Storage;
	auto* First = std::construct_at(reinterpret_cast<FProviderLedger*>(Storage.data()));
	REQUIRE(First->Prepare(Config()) == EProviderStatus::Ready);
	FProviderBinding OldBinding;
	REQUIRE(First->Bind(External(), {}, OldBinding) == EProviderStatus::Ready);
	FProviderTicket OldTicket; FProviderDispatchView View;
	REQUIRE(Submit(*First, OldBinding, Revision, 1, OldTicket, View));
	std::destroy_at(First);
	auto* Second = std::construct_at(reinterpret_cast<FProviderLedger*>(Storage.data()));
	bool bGood = Second->Prepare(Config()) == EProviderStatus::Ready;
	FProviderBinding NewBinding; FProviderTicket NewTicket;
	bGood &= Second->Bind(External(), {}, NewBinding) == EProviderStatus::Ready && Submit(*Second, NewBinding, Revision, 1, NewTicket, View);
	FProviderResult Result;
	bGood &= Second->Poll(OldTicket, {}, Result) == EProviderStatus::StaleTicket && Second->RemoveBinding(OldBinding) == EProviderStatus::StaleBinding;
	std::destroy_at(Second);
	REQUIRE(bGood && OldBinding != NewBinding && OldTicket != NewTicket);
	return true;
}
bool Failures()
{
	const auto Revision = Data(); REQUIRE(Revision);
	FProviderCapacity DataCapacity;
	const std::array<std::byte, 4> Bytes{};
	REQUIRE(FProviderData::Measure(1, Revision->GetRevision(), Bytes, DataCapacity) == EProviderStatus::Ready);
	for (std::size_t Index = 0; Index < DataCapacity.AllocationCount; ++Index)
	{
		auto Out = Revision;
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(FProviderData::Prepare(1, Revision->GetRevision(), Bytes, Out) == EProviderStatus::AllocationFailure && Out.get() == Revision.get());
	}
	auto Settings = Config();
	FProviderCapacity Capacity;
	REQUIRE(FProviderLedger::Measure(Settings, Capacity) == EProviderStatus::Ready);
	Settings.MaxReservedBytes = Capacity.ReservedBytes - 1;
	auto Out = Capacity;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FProviderLedger::Measure(Settings, Out) == EProviderStatus::CapacityExceeded && Out == Capacity);
	Settings = Config(); Settings.MaxBindings = UINT32_MAX; Settings.MaxTicketsPerBinding = UINT32_MAX;
	REQUIRE(FProviderLedger::Measure(Settings, Out) == EProviderStatus::CapacityExceeded && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Settings = Config(); Settings.MaxReservedBytes = Capacity.ReservedBytes;
	FProviderLedger Ledger; REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::Ready);
	FProviderBinding Binding; const FProviderDescriptor Local{10, EProviderMode::LocalImmutable, 1};
	REQUIRE(Ledger.Bind(Local, Revision, Binding) == EProviderStatus::Ready);
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Ledger.Prepare(Settings) == EProviderStatus::AllocationFailure);
		}
		FProviderDataLease OutLease;
		REQUIRE(Ledger.AcquireLocal(Binding, 1, 1, Revision->GetRevision(), OutLease) == EProviderStatus::Ready && OutLease.get() == Revision.get());
	}
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argv[1];
	const bool Result = Case == "data" ? DataAndLocal() : Case == "reservation" ? Reservation() : Case == "results" ? Results()
		: Case == "retention" ? RetentionAndQuota() : Case == "hot" ? Hot() : Case == "address" ? AddressReuse()
		: Case == "replacement" ? Replacement() : Case == "failures" ? Failures() : false;
	return Result ? 0 : 1;
}
