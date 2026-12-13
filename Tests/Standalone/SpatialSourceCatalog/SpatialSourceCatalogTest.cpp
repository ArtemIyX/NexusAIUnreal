#include "AIRuntime/RuntimeSpatialSourceCatalog.h"
#include "RuntimeSpatialSourceCatalogState.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialProviderRevision.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <algorithm>
#include <barrier>
#include <bit>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using Spatial::ESpatialStatus;
using Spatial::FSpatialNavSourceCodec;
using Spatial::FSpatialNavSnapshot;
using Spatial::FSpatialNavLease;
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
struct FSpatialSourceCatalogTestAccess
{
	static ESpatialSourcePublicationStatus Begin(const RuntimeSupport::TShared<FSpatialSourceCatalogState>& State,
		const FSpatialNavLease& Nav, FSpatialSourcePublication& Out) noexcept
	{
		return FSpatialSourceCatalogState::BeginPublish(State, Nav, Out);
	}
};
FSpatialNavLease Nav(std::uint64_t Revision = 3, bool bNegative = false)
{
	const Spatial::FSpatialRevision Key{{1, 2}, Revision, 4, 5};
	const std::array<Spatial::FSpatialBoundary, 2> Boundaries{{{2, 12, {2, 0, 0}, {3, 0, 0}, Spatial::ESpatialBoundaryKind::DropOff},
		{1, 11, {bNegative ? -0.0 : 0.0, 0, 0}, {1, 0, 0}, Spatial::ESpatialBoundaryKind::Unknown}}};
	FSpatialNavLease Result;
	if (FSpatialNavSnapshot::Create(Key, Boundaries, Result) != ESpatialStatus::Ready) { return {}; }
	return Result;
}
FSpatialSourceCatalogConfig Config() { return {2, 1024 * 1024}; }
bool Codec()
{
	const auto A = Nav(); const auto Negative = Nav(3, true);
	REQUIRE(A && Negative && !FSpatialNavSourceCodec::Equal(*A, *Negative));
	std::array<std::byte, 180> Bytes;
	std::size_t Written = 999;
	REQUIRE(FSpatialNavSourceCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready && Written == 180);
	REQUIRE(Bytes[0] == std::byte{0x53} && Bytes[1] == std::byte{0x4E} && Bytes[4] == std::byte{1}
		&& Bytes[6] == std::byte{1} && Bytes[14] == std::byte{2} && Bytes[22] == std::byte{3}
		&& Bytes[30] == std::byte{4} && Bytes[38] == std::byte{5} && Bytes[46] == std::byte{2}
		&& Bytes[50] == std::byte{1} && Bytes[58] == std::byte{11});
	FSpatialNavLease Loaded;
	REQUIRE(FSpatialNavSourceCodec::Load(Bytes, Loaded) == ESpatialStatus::Ready && FSpatialNavSourceCodec::Equal(*A, *Loaded));
	REQUIRE(FSpatialNavSourceCodec::Matches(*A, Bytes));
	for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
	{
		auto Changed = Bytes; Changed[Index] ^= std::byte{1};
		REQUIRE(!FSpatialNavSourceCodec::Matches(*A, Changed));
	}
	auto Signed = Bytes; Signed[73] = std::byte{128};
	REQUIRE(FSpatialNavSourceCodec::Load(Signed, Loaded) == ESpatialStatus::Ready && FSpatialNavSourceCodec::Equal(*Negative, *Loaded));
	Bytes.fill(std::byte{91}); const auto Saved = Bytes; Written = 999;
	REQUIRE(FSpatialNavSourceCodec::Write(*A, std::span{Bytes}.first(179), Written) == ESpatialStatus::Capacity && Bytes == Saved && Written == 999);
	REQUIRE(FSpatialNavSourceCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	const auto Original = Loaded;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Length = 0; Length < Bytes.size(); ++Length)
	{
		REQUIRE(FSpatialNavSourceCodec::Load(std::span{Bytes}.first(Length), Loaded) != ESpatialStatus::Ready && Loaded.get() == Original.get());
	}
	auto Bad = Bytes; Bad[114] = std::byte{255};
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::InvalidInput && Loaded.get() == Original.get());
	Bad = Bytes; std::fill_n(Bad.begin() + 46, 4, std::byte{255});
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::Capacity);
	for (std::size_t Offset : {std::size_t{6}, std::size_t{14}, std::size_t{22}, std::size_t{30}, std::size_t{38}})
	{
		Bad = Bytes; std::fill_n(Bad.begin() + Offset, 8, std::byte{0});
		REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::InvalidInput && Loaded.get() == Original.get());
	}
	Bad = Bytes; Bad[88] = std::byte{0xF0}; Bad[89] = std::byte{0x7F};
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::InvalidInput);
	Bad = Bytes; std::fill_n(Bad.begin() + 90, 16, std::byte{0});
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::InvalidInput);
	Bad = Bytes; std::fill_n(Bad.begin() + 115, 8, std::byte{0}); Bad[115] = std::byte{1};
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::InvalidInput);
	Bad = Bytes; Bad[4] = std::byte{2};
	REQUIRE(FSpatialNavSourceCodec::Load(Bad, Loaded) == ESpatialStatus::UnsupportedVersion);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FSpatialNavLease Empty;
	REQUIRE(FSpatialNavSnapshot::Create(A->GetRevision(), {}, Empty) == ESpatialStatus::Ready);
	std::array<std::byte, 50> EmptyBytes;
	REQUIRE(FSpatialNavSourceCodec::Write(*Empty, EmptyBytes, Written) == ESpatialStatus::Ready && Written == 50
		&& FSpatialNavSourceCodec::Load(EmptyBytes, Loaded) == ESpatialStatus::Ready && Loaded->GetBoundaries().empty());
	RuntimeSupport::FBuffer<Spatial::FSpatialBoundary> Maximum;
	REQUIRE(Maximum.TryResize(FSpatialNavSourceCodec::MaxBoundaryCount));
	for (std::size_t Index = 0; Index < Maximum.size(); ++Index)
	{
		Maximum[Index] = {Index + 1, 1, {static_cast<double>(Index * 2), 0, 0}, {static_cast<double>(Index * 2 + 1), 0, 0}, Spatial::ESpatialBoundaryKind::Unknown};
	}
	FSpatialNavLease MaxNav;
	REQUIRE(FSpatialNavSnapshot::Create(A->GetRevision(), {Maximum.data(), Maximum.size()}, MaxNav) == ESpatialStatus::Ready);
	RuntimeSupport::FBuffer<std::byte> MaxBytes;
	REQUIRE(MaxBytes.TryResize(FSpatialNavSourceCodec::MaxEncodedBytes)
		&& FSpatialNavSourceCodec::Write(*MaxNav, {MaxBytes.data(), MaxBytes.size()}, Written) == ESpatialStatus::Ready
		&& Written == FSpatialNavSourceCodec::MaxEncodedBytes
		&& FSpatialNavSourceCodec::Load({MaxBytes.data(), MaxBytes.size()}, Loaded) == ESpatialStatus::Ready
		&& FSpatialNavSourceCodec::Equal(*MaxNav, *Loaded));
	return true;
}
bool Publish()
{
	auto A = Nav(); auto Duplicate = Nav(); auto Conflict = Nav(3, true); auto B = Nav(6);
	REQUIRE(A && Duplicate && Conflict && B);
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Ready);
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(State);
	FSpatialSourceKey Key;
	REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Ready && Key.Revision == A->GetRevision());
	FSpatialSourceLease Lease;
	REQUIRE(State->Find(Key, 0, Lease) == ESpatialSourcePublicationStatus::UnknownRevision && !Lease);
	REQUIRE(State->Find(Key, 1, Lease) == ESpatialSourcePublicationStatus::Ready && Lease.GetNav().get() == A.get()
		&& Lease.GetContext()->GetSchema() == SpatialSourceContextSchema && Lease.GetContext()->GetBytes().empty()
		&& Lease.GetContext()->GetRevision().size() == 40);
	std::array<std::byte, 40> Revision;
	REQUIRE(Spatial::FSpatialProviderRevisionCodec::Encode(A->GetRevision(), Revision) == ESpatialStatus::Ready
		&& std::equal(Revision.begin(), Revision.end(), Lease.GetContext()->GetRevision().begin()));
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Publisher.TryPublish(Duplicate, Key) == ESpatialSourcePublicationStatus::Ready && State->PublishedCount() == 1);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	const auto Saved = Key;
	REQUIRE(Publisher.TryPublish(Conflict, Key) == ESpatialSourcePublicationStatus::IdentityConflict && Key == Saved && State->PublishedCount() == 1);
	REQUIRE(Publisher.TryPublish(B, Key) == ESpatialSourcePublicationStatus::Ready && State->PublishedCount() == 2);
	REQUIRE(State->Find(Key, 1, Lease) == ESpatialSourcePublicationStatus::UnknownRevision && Lease.GetNav().get() == A.get());
	REQUIRE(State->Find(Key, 3, Lease) == ESpatialSourcePublicationStatus::InvalidConfiguration);
	auto Third = Nav(7);
	REQUIRE(Publisher.TryPublish(Third, Key) == ESpatialSourcePublicationStatus::Full && State->PublishedCount() == 2);
	State->Close();
	FSpatialSourceCatalogEntryView Entry;
	REQUIRE(State->ReadEntry(1, 2, Entry) == ESpatialSourcePublicationStatus::Ready && Entry.Lease.GetNav().get() == B.get());
	REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Closed);
	return true;
}
bool Accounting()
{
	auto A = Nav(); REQUIRE(A);
	std::array<std::byte, 40> Revision;
	REQUIRE(Spatial::FSpatialProviderRevisionCodec::Encode(A->GetRevision(), Revision) == ESpatialStatus::Ready);
	FProviderCapacity Context;
	REQUIRE(FProviderData::Measure(SpatialSourceContextSchema, Revision, {}, Context, 0) == EProviderStatus::Ready);
	const auto Payload = A->GetRetainedStorageBytes() + Context.ReservedBytes;
	auto Settings = Config(); Settings.MaxRetainedBytes = Payload - 1;
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Settings, State) == ESpatialSourcePublicationStatus::Ready);
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(State);
	FSpatialSourceKey Key; Key.Revision = {{9, 9}, 9, 9, 9};
	const auto Saved = Key;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::ByteCapacity && Key == Saved
		&& State->PublishedCount() == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Publisher = {}; Settings.MaxRetainedBytes = Payload;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Settings, State) == ESpatialSourcePublicationStatus::Ready);
	Publisher = FSpatialSourceCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Ready && State->RetainedBytes() == Payload);
	FSpatialSourceCatalogCapacity Capacity;
	REQUIRE(FSpatialSourceCatalogState::Measure(Settings, Capacity) == ESpatialSourcePublicationStatus::Ready && Capacity.AllocationCount == 2);
	const auto SavedCapacity = Capacity; Settings.MaxRetainedBytes = UINT64_MAX;
	REQUIRE(FSpatialSourceCatalogState::Measure(Settings, Capacity) == ESpatialSourcePublicationStatus::ByteCapacity && Capacity == SavedCapacity);
	return true;
}
bool Faults()
{
	auto A = Nav(); auto B = Nav(6); REQUIRE(A && B);
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Ready);
	{
		auto Publisher = FSpatialSourceCatalogState::MakePublisher(State); FSpatialSourceKey Key;
		REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Ready);
	}
	const auto Original = State.get();
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::AllocationFailure && State.get() == Original && State->PublishedCount() == 1);
	}
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(State); FSpatialSourceKey Key;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Publisher.TryPublish(B, Key) == ESpatialSourcePublicationStatus::AllocationFailure && State->PublishedCount() == 1);
	}
	REQUIRE(Publisher.TryPublish(B, Key) == ESpatialSourcePublicationStatus::Ready);
	std::array<std::byte, 180> Bytes; std::size_t Written = 0;
	REQUIRE(FSpatialNavSourceCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	FSpatialNavLease Out;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FSpatialNavSourceCodec::Load(Bytes, Out) == ESpatialStatus::Ready);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(Attempts == 3);
	for (std::size_t Index = 0; Index < Attempts; ++Index)
	{
		Out = A;
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(FSpatialNavSourceCodec::Load(Bytes, Out) == ESpatialStatus::AllocationFailure && Out.get() == A.get());
	}
	return true;
}
bool CloseRaces()
{
	auto A = Nav(); REQUIRE(A);
	for (bool bPublishFirst : {false, true})
	{
		RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
		REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Ready);
		std::barrier Gate(2);
		ESpatialSourcePublicationStatus Begun = ESpatialSourcePublicationStatus::NotPrepared;
		ESpatialSourcePublicationStatus Committed = ESpatialSourcePublicationStatus::NotPrepared;
		FSpatialSourceKey Key; Key.Revision = {{9, 9}, 9, 9, 9};
		const auto Saved = Key;
		std::thread Worker([&]() noexcept
		{
			FSpatialSourcePublication Publication;
			Begun = FSpatialSourceCatalogTestAccess::Begin(State, A, Publication);
			if (bPublishFirst) { Committed = Publication.Commit(Key); }
			Gate.arrive_and_wait(); Gate.arrive_and_wait();
			if (!bPublishFirst) { Committed = Publication.Commit(Key); }
		});
		Gate.arrive_and_wait();
		const auto Count = State->PublishedCount();
		auto Publisher = FSpatialSourceCatalogState::MakePublisher(State);
		FSpatialSourceKey Other;
		const auto Busy = bPublishFirst ? ESpatialSourcePublicationStatus::Ready : Publisher.TryPublish(A, Other);
		State->Close();
		Gate.arrive_and_wait(); Worker.join();
		REQUIRE(Begun == ESpatialSourcePublicationStatus::Ready && State->IsClosed());
		if (bPublishFirst) { REQUIRE(Count == 1 && Committed == ESpatialSourcePublicationStatus::Ready && State->PublishedCount() == 1); }
		else { REQUIRE(Count == 0 && Busy == ESpatialSourcePublicationStatus::Busy && Committed == ESpatialSourcePublicationStatus::Closed && Key == Saved && State->PublishedCount() == 0); }
	}
	return true;
}
bool Lifetime()
{
	auto A = Nav(); REQUIRE(A);
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Ready);
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(State);
	FSpatialSourceKey Key; REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Ready);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Busy
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FSpatialSourceLease Lease;
	REQUIRE(State->Find(Key, 1, Lease) == ESpatialSourcePublicationStatus::Ready);
	State->Close(); State.reset(); A.reset();
	REQUIRE(Publisher.TryPublish(Lease.GetNav(), Key) == ESpatialSourcePublicationStatus::Closed);
	std::barrier Gate(2); bool bRead = false;
	std::thread Releaser([Owned = std::move(Lease), OwnedPublisher = std::move(Publisher), &Gate, &bRead]() mutable noexcept
	{
		Gate.arrive_and_wait();
		bRead = Owned.GetNav()->GetBoundaries().size() == 2 && Owned.GetContext()->GetBytes().empty();
		OwnedPublisher = {};
		Owned = {};
	});
	Gate.arrive_and_wait(); Releaser.join();
	REQUIRE(bRead);
	return true;
}
bool Hot()
{
	auto A = Nav(); auto Duplicate = Nav(); REQUIRE(A && Duplicate);
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	REQUIRE(FSpatialSourceCatalogState::Prepare(Config(), State) == ESpatialSourcePublicationStatus::Ready);
	auto Publisher = FSpatialSourceCatalogState::MakePublisher(State);
	FSpatialSourceKey Key; REQUIRE(Publisher.TryPublish(A, Key) == ESpatialSourcePublicationStatus::Ready);
	std::array<std::byte, 180> Bytes; std::size_t Written = 0;
	REQUIRE(FSpatialNavSourceCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	bool bGood = true; bool bCalibrated = false; std::size_t Attempts = 999; std::size_t Heap = 999;
	std::thread Worker([&]() noexcept
	{
		const auto CalibrationStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		RuntimeSupport::FBuffer<std::byte> Calibration;
		bCalibrated = Calibration.TryResize(1) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == CalibrationStart + 1
			&& AITransport::Tests::AllocationProbe::Calibrate();
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		{
			RuntimeSupport::FAllocationFailureScope Failure(0);
			AITransport::Tests::AllocationProbe::Begin();
			for (std::size_t Index = 0; Index < 100; ++Index)
			{
				FSpatialSourceLease Lease;
				bGood &= State->Find(Key, 1, Lease) == ESpatialSourcePublicationStatus::Ready;
				bGood &= FSpatialNavSourceCodec::Matches(*Lease.GetNav(), Bytes) && FSpatialNavSourceCodec::Equal(*A, *Duplicate);
				bGood &= Publisher.TryPublish(Duplicate, Key) == ESpatialSourcePublicationStatus::Ready;
				bGood &= FSpatialNavSourceCodec::Write(*Lease.GetNav(), Bytes, Written) == ESpatialStatus::Ready;
			}
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	Worker.join();
	REQUIRE(bGood && bCalibrated && Attempts == 0 && Heap == 0);
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argv[1];
	const bool Result = Case == "codec" ? Codec() : Case == "publish" ? Publish() : Case == "accounting" ? Accounting()
		: Case == "faults" ? Faults() : Case == "close" ? CloseRaces() : Case == "lifetime" ? Lifetime() : Case == "hot" ? Hot() : false;
	return Result ? 0 : 1;
}
