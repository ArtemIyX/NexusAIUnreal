#include "AIRuntime/RuntimeSpatialExposureCatalog.h"
#include "RuntimeSpatialExposureCatalogState.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <algorithm>
#include <array>
#include <barrier>
#include <bit>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using Spatial::ESpatialStatus;
using Spatial::FSpatialExposureCodec;
using Spatial::FSpatialExposureRaster;
using Spatial::FSpatialExposureLease;
using Status = ESpatialExposurePublicationStatus;
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
struct FSpatialExposureCatalogTestAccess
{
	static Status Begin(const RuntimeSupport::TShared<FSpatialExposureCatalogState>& State,
		std::uint64_t Id, const FSpatialExposureLease& Exposure, FSpatialExposurePublication& Out) noexcept
	{
		return FSpatialExposureCatalogState::BeginPublish(State, Id, Exposure, Out);
	}
};
FSpatialExposureLease Raster(bool bNegative = false, float Value = 0.25F, std::uint64_t Revision = 3)
{
	const Spatial::FSpatialRevision Source{{1, 2}, Revision, 4, 5};
	const Spatial::FSpatialExposureGrid Grid{bNegative ? -0.0 : 0.0, 0, 1, 2, 2};
	const std::array<Spatial::FSpatialExposureCell, 4> Cells{{{Value, true}, {0.75F, false}, {-0.0F, true}, {1.0F, true}}};
	FSpatialExposureLease Result;
	if (FSpatialExposureRaster::Build(Source, Grid, Cells, Result) != ESpatialStatus::Ready) { return {}; }
	return Result;
}
FSpatialExposureCatalogConfig Config() { return {4, 1024 * 1024}; }
bool Codec()
{
	const auto A = Raster(); const auto Negative = Raster(true);
	REQUIRE(A && Negative && !FSpatialExposureCodec::Equal(*A, *Negative));
	REQUIRE(A->GetCells()[1].Exposure == 0 && std::bit_cast<std::uint32_t>(A->GetCells()[2].Exposure) == 0);
	REQUIRE(!A->GetCells()[1].bHasExposure && A->GetCells()[2].bHasExposure);
	std::array<std::byte, 98> Bytes{};
	std::size_t Written = 999;
	REQUIRE(FSpatialExposureCodec::Measure(*A, Written) == ESpatialStatus::Ready && Written == Bytes.size());
	REQUIRE(FSpatialExposureCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready && Written == 98);
	REQUIRE(Bytes[0] == std::byte{0x4E} && Bytes[1] == std::byte{0x58} && Bytes[4] == std::byte{1}
		&& Bytes[6] == std::byte{1} && Bytes[14] == std::byte{2} && Bytes[22] == std::byte{3}
		&& Bytes[30] == std::byte{4} && Bytes[38] == std::byte{5}
		&& Bytes[70] == std::byte{2} && Bytes[72] == std::byte{2} && Bytes[74] == std::byte{4}
		&& Bytes[81] == std::byte{0x3E} && Bytes[82] == std::byte{1});
	FSpatialExposureLease Loaded;
	REQUIRE(FSpatialExposureCodec::Load(Bytes, Loaded) == ESpatialStatus::Ready && FSpatialExposureCodec::Equal(*A, *Loaded));
	REQUIRE(FSpatialExposureCodec::Validate(Bytes) == ESpatialStatus::Ready && FSpatialExposureCodec::Matches(*A, Bytes) && !FSpatialExposureCodec::Matches(*Negative, Bytes));
	std::array<std::byte, 98> Again{};
	REQUIRE(FSpatialExposureCodec::Write(*Loaded, Again, Written) == ESpatialStatus::Ready && Bytes == Again);
	Spatial::ESpatialExposureCoverage Before, After;
	const double Original = A->Measure({-0.1, 0.5, 0}, {2.1, 0.5, 0}, Before);
	REQUIRE(Original == Loaded->Measure({-0.1, 0.5, 0}, {2.1, 0.5, 0}, After) && Before == After);
	REQUIRE(FSpatialExposureCodec::Write(*Negative, Bytes, Written) == ESpatialStatus::Ready);
	REQUIRE(Bytes[53] == std::byte{0x80});
	REQUIRE(FSpatialExposureCodec::Load(Bytes, Loaded) == ESpatialStatus::Ready && FSpatialExposureCodec::Equal(*Negative, *Loaded));
	std::array<Spatial::FSpatialExposureCell, FSpatialExposureRaster::MaxCells> Cells{};
	for (auto& Cell : Cells) { Cell = {0.5F, true}; }
	FSpatialExposureLease Max;
	REQUIRE(FSpatialExposureRaster::Build(A->GetSource(), {0, 0, 0.125, 64, 64}, Cells, Max) == ESpatialStatus::Ready);
	std::array<std::byte, FSpatialExposureCodec::MaxEncodedBytes> Large{};
	REQUIRE(FSpatialExposureCodec::Write(*Max, Large, Written) == ESpatialStatus::Ready && Written == 20558);
	REQUIRE(FSpatialExposureCodec::Load(Large, Loaded) == ESpatialStatus::Ready && FSpatialExposureCodec::Equal(*Max, *Loaded));
	REQUIRE(Max->GetRetainedStorageBytes() == RuntimeSupport::SharedAllocationSize<FSpatialExposureRaster>() + Cells.size() * sizeof(Spatial::FSpatialExposureCell));
	return true;
}
bool Corrupt()
{
	const auto A = Raster(); REQUIRE(A);
	std::array<std::byte, 98> Bytes{};
	std::size_t Written = 0;
	REQUIRE(FSpatialExposureCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	auto Out = A;
	for (std::size_t Length = 0; Length < Bytes.size(); ++Length)
	{
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(FSpatialExposureCodec::Validate(std::span<const std::byte>(Bytes).first(Length)) != ESpatialStatus::Ready
			&& FSpatialExposureCodec::Load(std::span<const std::byte>(Bytes).first(Length), Out) != ESpatialStatus::Ready
			&& Out.get() == A.get() && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	}
	const std::array<std::pair<std::size_t, std::byte>, 13> Invalid{{
		{0, std::byte{0}}, {4, std::byte{2}}, {6, std::byte{0}},
		{53, std::byte{0x7F}}, {69, std::byte{0x7F}}, {70, std::byte{0}},
		{70, std::byte{65}}, {72, std::byte{0}}, {74, std::byte{5}},
		{81, std::byte{0x7F}}, {82, std::byte{2}}, {86, std::byte{0x3F}}, {91, std::byte{0x80}}}};
	for (const auto& Change : Invalid)
	{
		auto Broken = Bytes; Broken[Change.first] = Change.second;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(FSpatialExposureCodec::Validate(Broken) != ESpatialStatus::Ready && FSpatialExposureCodec::Load(Broken, Out) != ESpatialStatus::Ready && Out.get() == A.get()
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && !FSpatialExposureCodec::Matches(*A, Broken));
	}
	auto Saved = Bytes;
	Written = 777;
	REQUIRE(FSpatialExposureCodec::Write(*A, std::span<std::byte>(Bytes).first(97), Written) == ESpatialStatus::Capacity && Written == 777 && Bytes == Saved);
	std::array<std::byte, 99> Trailing{};
	std::copy(Bytes.begin(), Bytes.end(), Trailing.begin());
	REQUIRE(FSpatialExposureCodec::Load(Trailing, Out) == ESpatialStatus::InvalidInput && Out.get() == A.get());
	return true;
}
bool Publish()
{
	auto A = Raster(); auto Duplicate = Raster(); auto Negative = Raster(true); auto Changed = Raster(false, 0.5F); auto NewRevision = Raster(false, 0.25F, 4);
	REQUIRE(A && Duplicate && Negative && Changed && NewRevision);
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	FSpatialExposureKey Key{999, A->GetSource()}; const auto Saved = Key;
	REQUIRE(Publisher.TryPublish(0, A, Key) == Status::InvalidExposure && Key == Saved);
	REQUIRE(Publisher.TryPublish(1, {}, Key) == Status::InvalidExposure && Key == Saved);
	REQUIRE(Publisher.TryPublish(1, A, Key) == Status::Ready && Key.PublicationId == 1 && State->PublishedCount() == 1);
	REQUIRE(Publisher.TryPublish(1, Duplicate, Key) == Status::Ready && State->PublishedCount() == 1);
	FSpatialExposureCatalogLease Lease;
	REQUIRE(State->Find(Key, 0, Lease) == Status::UnknownPublication && !Lease);
	REQUIRE(State->Find(Key, 1, Lease) == Status::Ready && Lease.GetExposure().get() == A.get() && Lease.GetKey() == Key);
	const auto First = Lease;
	REQUIRE(Publisher.TryPublish(1, Negative, Key) == Status::IdentityConflict && Key == First.GetKey());
	REQUIRE(Publisher.TryPublish(1, Changed, Key) == Status::IdentityConflict && State->PublishedCount() == 1);
	REQUIRE(Publisher.TryPublish(2, A, Key) == Status::Ready);
	REQUIRE(State->Find(Key, 2, Lease) == Status::Ready && Lease.GetKey() != First.GetKey() && Lease.GetExposure().get() == First.GetExposure().get());
	REQUIRE(Publisher.TryPublish(3, Duplicate, Key) == Status::Ready && State->RetainedBytes() == A->GetRetainedStorageBytes() + Duplicate->GetRetainedStorageBytes());
	REQUIRE(Publisher.TryPublish(1, NewRevision, Key) == Status::Ready && Key.Source == NewRevision->GetSource());
	const auto LastKey = Key;
	REQUIRE(Publisher.TryPublish(4, A, Key) == Status::Full && Key == LastKey && State->PublishedCount() == 4);
	REQUIRE(Publisher.TryPublish(1, Duplicate, Key) == Status::Ready);
	FSpatialExposureCatalogEntryView Entry;
	REQUIRE(State->ReadEntry(0, 1, Entry) == Status::Ready && Entry.Key == First.GetKey());
	REQUIRE(State->ReadEntry(1, 1, Entry) == Status::UnknownPublication && Entry.Key == First.GetKey());
	REQUIRE(State->ReadEntry(0, 5, Entry) == Status::InvalidConfiguration && Entry.Key == First.GetKey());
	REQUIRE(State->Find(Key, 5, Lease) == Status::InvalidConfiguration && Lease.GetKey().PublicationId == 2);
	auto Moved = std::move(Publisher);
	REQUIRE(Publisher.TryPublish(1, A, Key) == Status::NotPrepared && Moved.TryPublish(1, A, Key) == Status::Ready);
	return true;
}
bool Accounting()
{
	auto A = Raster(); auto Other = Raster(); REQUIRE(A && Other);
	const auto Bytes = A->GetRetainedStorageBytes();
	FSpatialExposureCatalogCapacity Capacity{777, 888};
	const auto Saved = Capacity;
	REQUIRE(FSpatialExposureCatalogState::Measure({0, 1}, Capacity) == Status::InvalidConfiguration && Capacity == Saved);
	REQUIRE(FSpatialExposureCatalogState::Measure({1, 0}, Capacity) == Status::InvalidConfiguration && Capacity == Saved);
	REQUIRE(FSpatialExposureCatalogState::Measure({1, std::numeric_limits<std::uint64_t>::max()}, Capacity) == Status::ByteCapacity && Capacity == Saved);
	FSpatialExposureCatalogCapacity One, Two;
	REQUIRE(FSpatialExposureCatalogState::Measure({1, Bytes}, One) == Status::Ready && One.AllocationCount == 2);
	REQUIRE(FSpatialExposureCatalogState::Measure({2, Bytes}, Two) == Status::Ready && Two.ReservedBytes > One.ReservedBytes);
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare({4, Bytes - 1}, State) == Status::Ready);
	auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	FSpatialExposureKey Key{999, A->GetSource()}; const auto SavedKey = Key;
	REQUIRE(Publisher.TryPublish(1, A, Key) == Status::ByteCapacity && Key == SavedKey && State->PublishedCount() == 0);
	Publisher = {};
	REQUIRE(FSpatialExposureCatalogState::Prepare({4, Bytes}, State) == Status::Ready);
	Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(1, A, Key) == Status::Ready && State->RetainedBytes() == Bytes);
	REQUIRE(Publisher.TryPublish(2, A, Key) == Status::Ready && State->RetainedBytes() == Bytes);
	REQUIRE(Publisher.TryPublish(3, Other, Key) == Status::ByteCapacity && Key.PublicationId == 2 && State->PublishedCount() == 2);
	REQUIRE(Publisher.TryPublish(1, Other, Key) == Status::Ready && State->RetainedBytes() == Bytes);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Busy && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool Faults()
{
	const auto A = Raster(); REQUIRE(A);
	std::array<std::byte, 98> Bytes;
	std::size_t Written = 0;
	REQUIRE(FSpatialExposureCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	auto Loaded = A;
	auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FSpatialExposureCodec::Load(Bytes, Loaded) == ESpatialStatus::Ready);
	const auto LoadAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(LoadAttempts == 3);
	for (std::size_t FailureIndex = 0; FailureIndex < LoadAttempts; ++FailureIndex)
	{
		Loaded = A;
		RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
		REQUIRE(FSpatialExposureCodec::Load(Bytes, Loaded) == ESpatialStatus::AllocationFailure && Loaded.get() == A.get());
	}
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	{
		auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
		FSpatialExposureKey Key;
		REQUIRE(Publisher.TryPublish(1, A, Key) == Status::Ready);
	}
	const auto Original = State.get();
	for (std::size_t FailureIndex = 0; FailureIndex < 2; ++FailureIndex)
	{
		RuntimeSupport::FAllocationFailureScope Failure(FailureIndex);
		REQUIRE(FSpatialExposureCatalogState::Prepare({8, 1024}, State) == Status::AllocationFailure && State.get() == Original && State->PublishedCount() == 1);
		FSpatialExposureCatalogLease Lease;
		REQUIRE(State->Find({1, A->GetSource()}, 1, Lease) == Status::Ready && Lease.GetExposure().get() == A.get());
	}
	Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FSpatialExposureCatalogState::Prepare({8, 1024}, State) == Status::Ready);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == 2 && State->PublishedCount() == 0);
	return true;
}
bool CloseRaces()
{
	const auto A = Raster(); REQUIRE(A);
	for (bool bPublishFirst : {false, true})
	{
		RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
		REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
		std::barrier Gate(2);
		Status Begun = Status::NotPrepared, Committed = Status::NotPrepared;
		FSpatialExposureKey Key{999, A->GetSource()}; const auto Saved = Key;
		std::thread Worker([&]() noexcept
		{
			FSpatialExposurePublication Publication;
			Begun = FSpatialExposureCatalogTestAccess::Begin(State, 1, A, Publication);
			if (bPublishFirst) { Committed = Publication.Commit(Key); }
			Gate.arrive_and_wait(); Gate.arrive_and_wait();
			if (!bPublishFirst) { Committed = Publication.Commit(Key); }
		});
		Gate.arrive_and_wait();
		const auto Count = State->PublishedCount();
		auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
		FSpatialExposureKey Other;
		const auto Busy = bPublishFirst ? Status::Ready : Publisher.TryPublish(2, A, Other);
		State->Close(); State->Close();
		Gate.arrive_and_wait(); Worker.join();
		REQUIRE(Begun == Status::Ready && State->IsClosed());
		if (bPublishFirst)
		{
			REQUIRE(Count == 1 && Committed == Status::Ready && State->PublishedCount() == 1);
			FSpatialExposureCatalogLease Lease;
			REQUIRE(State->Find(Key, 1, Lease) == Status::Ready && Lease.GetExposure().get() == A.get());
		}
		else
		{
			REQUIRE(Count == 0 && Busy == Status::Busy && Committed == Status::Closed && Key == Saved && State->PublishedCount() == 0 && State->RetainedBytes() == 0);
		}
		REQUIRE(Publisher.TryPublish(3, A, Other) == Status::Closed);
	}
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	{
		FSpatialExposurePublication Abandoned;
		REQUIRE(FSpatialExposureCatalogTestAccess::Begin(State, 1, A, Abandoned) == Status::Ready);
	}
	auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	FSpatialExposureKey Key;
	REQUIRE(State->PublishedCount() == 0 && Publisher.TryPublish(2, A, Key) == Status::Ready && State->PublishedCount() == 1);
	return true;
}
bool Lifetime()
{
	auto A = Raster(); REQUIRE(A);
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	FSpatialExposureKey Key;
	REQUIRE(Publisher.TryPublish(1, A, Key) == Status::Ready);
	FSpatialExposureCatalogLease Lease;
	REQUIRE(State->Find(Key, 1, Lease) == Status::Ready);
	State->Close(); State.reset(); A.reset();
	REQUIRE(Publisher.TryPublish(1, Lease.GetExposure(), Key) == Status::Closed);
	bool bRead = false;
	std::thread Releaser([Owned = std::move(Lease), OwnedPublisher = std::move(Publisher), &bRead]() mutable noexcept
	{
		bRead = Owned.GetKey().PublicationId == 1 && Owned.GetExposure()->GetCells()[0].Exposure == 0.25F;
		OwnedPublisher = {};
		Owned = {};
	});
	Releaser.join();
	REQUIRE(bRead);
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	Publisher = {};
	REQUIRE(FSpatialExposureCatalogState::Prepare(Config(), State) == Status::Ready);
	return true;
}
bool Hot()
{
	auto A = Raster(); auto Duplicate = Raster(); REQUIRE(A && Duplicate);
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	REQUIRE(FSpatialExposureCatalogState::Prepare({128, 1024 * 1024}, State) == Status::Ready);
	auto Publisher = FSpatialExposureCatalogState::MakePublisher(State);
	std::array<std::byte, 98> Bytes;
	std::size_t Written = 0;
	REQUIRE(FSpatialExposureCodec::Write(*A, Bytes, Written) == ESpatialStatus::Ready);
	bool bGood = true, bCalibrated = false;
	std::size_t Attempts = 999, Heap = 999;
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
			for (std::uint64_t Index = 1; Index <= 100; ++Index)
			{
				FSpatialExposureKey Key;
				bGood &= Publisher.TryPublish(Index, A, Key) == Status::Ready;
				bGood &= Publisher.TryPublish(Index, Duplicate, Key) == Status::Ready;
				FSpatialExposureCatalogLease Lease;
				bGood &= State->Find(Key, static_cast<std::uint32_t>(Index), Lease) == Status::Ready;
				bGood &= FSpatialExposureCodec::Validate(Bytes) == ESpatialStatus::Ready && FSpatialExposureCodec::Matches(*Lease.GetExposure(), Bytes) && FSpatialExposureCodec::Equal(*A, *Duplicate);
				bGood &= FSpatialExposureCodec::Write(*Lease.GetExposure(), Bytes, Written) == ESpatialStatus::Ready;
			}
			Heap = AITransport::Tests::AllocationProbe::End();
		}
		Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	});
	Worker.join();
	REQUIRE(bGood && bCalibrated && Attempts == 0 && Heap == 0 && State->PublishedCount() == 100 && State->RetainedBytes() == A->GetRetainedStorageBytes());
	return true;
}
}
int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 2; }
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argv[1];
	const bool Result = Case == "codec" ? Codec() : Case == "corrupt" ? Corrupt() : Case == "publish" ? Publish() : Case == "accounting" ? Accounting()
		: Case == "faults" ? Faults() : Case == "close" ? CloseRaces() : Case == "lifetime" ? Lifetime() : Case == "hot" ? Hot() : false;
	return Result ? 0 : 1;
}
