#include "RuntimeUtilityCatalogState.h"
#include "UtilityProfileFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "AttentionAllocationProbe.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>

namespace
{
using namespace Nexus::AIRuntime;
using Nexus::Utility::FUtilityRuntimeProfile;
using FLease = Nexus::Utility::FUtilityRuntimeProfileLease;
using FState = Nexus::RuntimeSupport::TShared<FUtilityCatalogState>;
using FAllocation = Nexus::RuntimeSupport::FFallibleAllocation;
using FProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
using EStatus = EUtilityPublicationStatus;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Utility catalog failure: %s\n", Message);
		std::exit(1);
	}
}

FLease Profile(std::uint32_t Id = 10)
{
	Nexus::Utility::Tests::FUtilityProfileFixture Fixture;
	Fixture.Settings.Id = Id;
	FLease Result;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Result), "cook fixture");
	return Result;
}

FState State(FUtilityCatalogConfig Config = {})
{
	FState Result;
	Require(FUtilityCatalogState::Prepare(Config, Result) == EStatus::Ready, "prepare catalog");
	return Result;
}

void Preparation()
{
	FState Active = State();
	const FUtilityCatalogState* Original = Active.get();
	std::uint64_t Bytes = 0;
	const std::size_t BeforeMeasure = FAllocation::AllocationAttempts();
	Require(FUtilityCatalogState::Measure({}, Bytes) == EStatus::Ready && Bytes > 16 * 1024 * 1024
		&& BeforeMeasure == FAllocation::AllocationAttempts(), "complete allocation-free measurement");
	const std::size_t BeforePrepare = FAllocation::AllocationAttempts();
	FState Candidate = State();
	Require(FAllocation::AllocationAttempts() - BeforePrepare == 2, "metadata only, no dummy payload arena");
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		const Nexus::RuntimeSupport::FAllocationFailureScope Failure(Index);
		const std::size_t Before = FAllocation::AllocationAttempts();
		Require(FUtilityCatalogState::Prepare({}, Active) == EStatus::AllocationFailure && Active.get() == Original
			&& Active->PublishedCount() == 0 && !Active->IsClosed(), "fault preserves active catalog");
		Require(FAllocation::AllocationAttempts() - Before == Index + 1, "every preparation allocation fails");
	}
	std::uint64_t Sentinel = 123;
	const std::size_t BeforeInvalid = FAllocation::AllocationAttempts();
	Require(FUtilityCatalogState::Measure({0, 1}, Sentinel) == EStatus::InvalidConfiguration && Sentinel == 123,
		"zero count preserves output");
	Require(FUtilityCatalogState::Measure({1, std::numeric_limits<std::uint64_t>::max()}, Sentinel)
		== EStatus::InvalidConfiguration && Sentinel == 123, "reserved byte overflow");
	Require(FUtilityCatalogState::Prepare({1, 0}, Active) == EStatus::InvalidConfiguration && Active.get() == Original
		&& BeforeInvalid == FAllocation::AllocationAttempts(), "invalid limits precede allocation");
}

void Limits()
{
	FLease First = Profile();
	FLease Second = Profile(11);
	const std::uint64_t Payload = First->GetRetainedStorageBytes();
	FState Exact = State({1, Payload});
	auto Publisher = FUtilityCatalogState::MakePublisher(Exact);
	FUtilityRevisionKey Key{42, 43};
	Require(Publisher.TryPublish({}, Key) == EStatus::InvalidProfile && Key == FUtilityRevisionKey{42, 43},
		"invalid profile preserves key");
	Require(Publisher.TryPublish(First, Key) == EStatus::Ready && Key.Profile == 10
		&& Exact->RetainedBytes() == Payload, "exact payload budget");
	const FUtilityRevisionKey FirstKey = Key;
	Require(Publisher.TryPublish(Second, Key) == EStatus::Full && Key == FirstKey, "count exhaustion preserves output");
	FState Short = State({2, Payload - 1});
	auto ShortPublisher = FUtilityCatalogState::MakePublisher(Short);
	Require(ShortPublisher.TryPublish(First, Key) == EStatus::ByteCapacity && Key == FirstKey
		&& Short->PublishedCount() == 0 && Short->RetainedBytes() == 0, "byte exhaustion leaves no entry");
	FUtilityRevisionPublisher Empty;
	Require(Empty.TryPublish(First, Key) == EStatus::NotPrepared && Key == FirstKey, "null publisher");
}

void Transactions()
{
	FLease First = Profile();
	FLease Duplicate = Profile();
	Require(First.get() != Duplicate.get(), "independently allocated duplicate");
	FState Catalog = State({1, First->GetRetainedStorageBytes()});
	auto Publisher = FUtilityCatalogState::MakePublisher(Catalog);
	FUtilityRevisionKey Key;
	{
		FUtilityCatalogTransaction Pending;
		Require(FUtilityCatalogState::BeginPublish(Catalog, First, Pending) == EStatus::Ready
			&& Pending.CanonicalProfile().get() == First.get() && Catalog->PublishedCount() == 0,
			"initialized unpublished candidate");
		FUtilityCatalogTransaction Moved(std::move(Pending));
		Require(Pending.Commit() == EStatus::NotPrepared, "move empties source");
		FUtilityCatalogTransaction Rejected;
		Require(FUtilityCatalogState::BeginPublish(Catalog, Duplicate, Rejected) == EStatus::Busy, "held writer gate");
		Require(FUtilityCatalogState::BeginPublish(Catalog, Duplicate, Moved) == EStatus::InvalidConfiguration,
			"nonempty output token preserved");
	}
	Require(Catalog->PublishedCount() == 0 && Catalog->RetainedBytes() == 0, "cancel rolls back capacity");
	FState OtherCatalog = State();
	FUtilityCatalogTransaction Assigned;
	FUtilityCatalogTransaction Source;
	Require(FUtilityCatalogState::BeginPublish(Catalog, First, Assigned) == EStatus::Ready
		&& FUtilityCatalogState::BeginPublish(OtherCatalog, First, Source) == EStatus::Ready,
		"two independent transactions");
	Assigned = std::move(Source);
	Require(Assigned.Commit() == EStatus::Ready && OtherCatalog->PublishedCount() == 1
		&& Catalog->PublishedCount() == 0, "move assignment cancels old candidate before replacement");
	Require(Publisher.TryPublish(First, Key) == EStatus::Ready, "publish after cancellation");
	FUtilityCatalogTransaction Dedup;
	Require(FUtilityCatalogState::BeginPublish(Catalog, Duplicate, Dedup) == EStatus::Ready
		&& Dedup.CanonicalProfile().get() == First.get(), "deduplicate to catalog canonical object when full");
	Require(Dedup.Commit() == EStatus::Ready && Catalog->PublishedCount() == 1
		&& Catalog->RetainedBytes() == First->GetRetainedStorageBytes(), "duplicate consumes no slot or bytes");
	// Inject a corrupt independent cooked value without changing its cached revision to exercise collision handling.
	std::span<const std::byte> Corrupt = Duplicate->GetCooked().GetBytes();
	const_cast<std::byte*>(Corrupt.data())[Corrupt.size() - 1] ^= std::byte{1};
	const FUtilityRevisionKey Previous = Key;
	Require(Publisher.TryPublish(Duplicate, Key) == EStatus::IdentityConflict && Key == Previous
		&& Catalog->PublishedCount() == 1, "same identity requires exact bytes");
}

void Visibility()
{
	FLease First = Profile();
	FLease Second = Profile(11);
	FState Catalog = State();
	auto Publisher = FUtilityCatalogState::MakePublisher(Catalog);
	FUtilityRevisionKey FirstKey;
	FUtilityRevisionKey SecondKey;
	Require(Publisher.TryPublish(First, FirstKey) == EStatus::Ready
		&& Publisher.TryPublish(Second, SecondKey) == EStatus::Ready, "publish distinct profiles");
	FLease Output = First;
	Require(Catalog->Find(SecondKey, Second->GetCooked().GetBytes(), 1, Output) == EStatus::UnknownRevision
		&& Output.get() == First.get(), "captured prefix hides later publication");
	Require(Catalog->Find(SecondKey, {}, 2, Output) == EStatus::IdentityConflict && Output.get() == First.get(),
		"find byte mismatch preserves lease");
	Require(Catalog->Find(SecondKey, Second->GetCooked().GetBytes(), 3, Output) == EStatus::InvalidConfiguration
		&& Output.get() == First.get(), "future prefix rejected");
	FUtilityCatalogEntryView Entry{{44, 45}, First, 46};
	Require(Catalog->ReadEntry(1, 1, Entry) == EStatus::UnknownRevision && Entry.Key == FUtilityRevisionKey{44, 45}
		&& Entry.RetainedBytes == 46, "entry beyond prefix preserves output");
	Require(Catalog->ReadEntry(0, 3, Entry) == EStatus::InvalidConfiguration
		&& Entry.Key == FUtilityRevisionKey{44, 45}, "invalid read prefix");
	Catalog->Close();
	Require(Catalog->ReadEntry(1, 2, Entry) == EStatus::Ready && Entry.Profile.get() == Second.get()
		&& Entry.RetainedBytes == Second->GetRetainedStorageBytes(), "close retains immutable entries");
	Require(Catalog->Find(SecondKey, Second->GetCooked().GetBytes(), 2, Output) == EStatus::Ready
		&& Output.get() == Second.get(), "closed prefix remains readable");
}

void Close()
{
	FLease First = Profile();
	FState Catalog = State();
	FUtilityCatalogTransaction Pending;
	Require(FUtilityCatalogState::BeginPublish(Catalog, First, Pending) == EStatus::Ready, "begin before close");
	EStatus Overlap = EStatus::Ready;
	std::thread Contender([&] {
		FUtilityRevisionKey Sentinel{55, 56};
		auto Publisher = FUtilityCatalogState::MakePublisher(Catalog);
		Overlap = Publisher.TryPublish(First, Sentinel);
		Require(Sentinel == FUtilityRevisionKey{55, 56}, "busy publication preserves key");
	});
	Contender.join();
	Require(Overlap == EStatus::Busy, "concurrent writer is nonblocking busy");
	std::thread Closer([&] { Catalog->Close(); });
	Closer.join();
	Require(Pending.Commit() == EStatus::Closed && Catalog->PublishedCount() == 0
		&& Catalog->RetainedBytes() == 0 && First.IsUnique(), "close wins initialized-slot commit race");
	Catalog = State();
	Require(FUtilityCatalogState::BeginPublish(Catalog, First, Pending) == EStatus::Ready
		&& Pending.Commit() == EStatus::Ready, "publication wins before close");
	FUtilityCatalogTransaction Duplicate;
	Require(FUtilityCatalogState::BeginPublish(Catalog, First, Duplicate) == EStatus::Ready, "duplicate before close");
	std::thread After([&] { Catalog->Close(); });
	After.join();
	Require(Duplicate.Commit() == EStatus::Closed && Catalog->PublishedCount() == 1,
		"duplicate commit observes close without losing committed entry");
}

void Leases()
{
	FLease First = Profile();
	FState Catalog = State();
	auto Publisher = FUtilityCatalogState::MakePublisher(Catalog);
	FUtilityRevisionKey Key;
	Require(Publisher.TryPublish(First, Key) == EStatus::Ready, "lease publication");
	FUtilityCatalogEntryView Entry;
	Require(Catalog->ReadEntry(0, 1, Entry) == EStatus::Ready, "entry owns copied profile lease");
	First.reset();
	Require(!Catalog.IsUnique(), "publisher anchors state");
	Catalog.reset();
	std::thread LastRelease([Publisher = std::move(Publisher), Entry = std::move(Entry)]() mutable {
		FUtilityRevisionKey Key;
		Require(Publisher.TryPublish(Entry.Profile, Key) == EStatus::Ready, "retained publisher survives owner release");
		Publisher = {};
		Require(Entry.Profile->GetCooked().GetSettings().Id == Key.Profile
			&& Entry.Profile->GetCooked().GetRevision() == Key.Revision
			&& Entry.Profile->GetRetainedStorageBytes() != 0, "profile survives catalog destruction");
		Entry = {};
	});
	LastRelease.join();
	FState NoCycle = State();
	{
		auto Temporary = FUtilityCatalogState::MakePublisher(NoCycle);
	}
	Require(NoCycle.IsUnique(), "no shared state self-cycle");
}

void Allocations()
{
	Require(FProbe::Calibrate(), "ordinary and aligned allocation probe calibration");
	FLease First = Profile();
	FLease Duplicate = Profile();
	FState Catalog = State();
	auto Publisher = FUtilityCatalogState::MakePublisher(Catalog);
	const std::size_t BeforeNormal = FProbe::GetCount();
	const std::size_t BeforeFallible = FAllocation::AllocationAttempts();
	for (std::size_t Index = 0; Index < 128; ++Index)
	{
		FUtilityRevisionKey Key;
		Require(Publisher.TryPublish(Index == 0 ? First : Duplicate, Key) == EStatus::Ready, "hot publication");
		FLease Found;
		Require(Catalog->Find(Key, First->GetCooked().GetBytes(), 1, Found) == EStatus::Ready
			&& Found.get() == First.get(), "hot canonical lookup");
		FUtilityCatalogEntryView Entry;
		Require(Catalog->ReadEntry(0, 1, Entry) == EStatus::Ready, "hot entry copy");
	}
	Catalog->Close();
	Require(BeforeNormal == FProbe::GetCount() && BeforeFallible == FAllocation::AllocationAttempts(),
		"zero ordinary aligned and fallible hot allocations");
}
}

int main(int Count, char** Arguments)
{
	if (Count != 2)
	{
		return 2;
	}
	const char* Name = Arguments[1];
	if (std::strcmp(Name, "preparation") == 0) { Preparation(); }
	else if (std::strcmp(Name, "limits") == 0) { Limits(); }
	else if (std::strcmp(Name, "transactions") == 0) { Transactions(); }
	else if (std::strcmp(Name, "visibility") == 0) { Visibility(); }
	else if (std::strcmp(Name, "close") == 0) { Close(); }
	else if (std::strcmp(Name, "leases") == 0) { Leases(); }
	else if (std::strcmp(Name, "allocations") == 0) { Allocations(); }
	else { return 2; }
	return 0;
}
