#include "AIRuntime/RuntimeReservationResources.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#if !defined(NEXUS_RESOURCES_ONLY)
#include "RuntimeHfsmProgramCatalogState.h"
#endif
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string_view>
#include <thread>

using namespace Nexus::AIRuntime;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
using FDefinition = Nexus::Reservations::FReservationResourceDefinition;
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)

namespace
{
constexpr std::array<FDefinition, 3> Input{{{{2, 9}, 2}, {{1, 3}, 3}, {{1, 1}, 1}}};
bool Equal(std::span<const std::byte> A, std::span<const std::byte> B)
{
	return std::equal(A.begin(), A.end(), B.begin(), B.end());
}
bool Resources()
{
	FRuntimeReservationResourceLimits Limits;
	FRuntimeReservationResourceCapacity Capacity;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeReservationResources::Measure(Input, Limits, Capacity) == ERuntimeReservationResourceStatus::Ready &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Capacity.AllocationCount == 3 && Capacity.CanonicalBytes == 32 + 16 * Input.size() &&
			Capacity.ReservedBytes ==
				Support::SharedAllocationSize<FRuntimeReservationResources>() + sizeof(Input) + Capacity.CanonicalBytes &&
			Capacity.ColdPeakBytes == Capacity.ReservedBytes);
	FRuntimeReservationResourcesLease Lease;
	auto Mutable = Input;
	const auto Start = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Probe::Calibrate());
	Probe::Begin();
	const auto Status = FRuntimeReservationResources::Prepare(Mutable, Limits, Lease);
	const auto Ordinary = Probe::End();
	REQUIRE(Status == ERuntimeReservationResourceStatus::Ready && !Ordinary &&
			Support::FFallibleAllocation::AllocationAttempts() - Start == Capacity.AllocationCount &&
			Lease->GetRetainedBytes() == Capacity.ReservedBytes && Lease->GetSlotCount() == 6);
	Mutable.fill({{99, 99}, 8});
	const auto Definitions = Lease->GetDefinitions();
	REQUIRE(Definitions.size() == 3 && Definitions[0].Key.Id == 1 && Definitions[0].Capacity == 1 && Definitions[1].Key.Id == 3 &&
			Definitions[2].Key.Kind == 2 && Definitions[2].Key.Id == 9);
	const auto Previous = Lease;
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		{
			Support::FAllocationFailureScope Fail(Index);
			REQUIRE(FRuntimeReservationResources::Prepare(Input, Limits, Lease) == ERuntimeReservationResourceStatus::AllocationFailure &&
					Lease.get() == Previous.get());
		}
		{
			Support::FAllocationFailureScope Fail(Index);
			REQUIRE(FRuntimeReservationResources::Decode(Previous->GetCanonicalBytes(), Limits, Lease) ==
						ERuntimeReservationResourceStatus::AllocationFailure &&
					Lease.get() == Previous.get());
		}
	}
	auto Small = Limits;
	Small.MaxPreparedBytes = Capacity.ReservedBytes - 1;
	FRuntimeReservationResourceCapacity Untouched{77, 88, 99, 111};
	const auto InvalidStart = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeReservationResources::Measure(Input, Small, Untouched) == ERuntimeReservationResourceStatus::CapacityExceeded &&
			Untouched.ReservedBytes == 77 && Untouched.CanonicalBytes == 88 && Untouched.ColdPeakBytes == 99 &&
			Untouched.AllocationCount == 111);
	REQUIRE(FRuntimeReservationResources::Prepare(Input, Small, Lease) == ERuntimeReservationResourceStatus::CapacityExceeded &&
			Lease.get() == Previous.get() && Support::FFallibleAllocation::AllocationAttempts() == InvalidStart);
	auto Invalid = Input;
	Invalid[0].Key.Id = 0;
	REQUIRE(FRuntimeReservationResources::Prepare(Invalid, Limits, Lease) == ERuntimeReservationResourceStatus::InvalidInput);
	Invalid = Input;
	Invalid[0].Key.Kind = 0;
	REQUIRE(FRuntimeReservationResources::Prepare(Invalid, Limits, Lease) == ERuntimeReservationResourceStatus::InvalidInput);
	Invalid = Input;
	Invalid[2] = Invalid[0];
	REQUIRE(FRuntimeReservationResources::Prepare(Invalid, Limits, Lease) == ERuntimeReservationResourceStatus::InvalidInput);
	Invalid = Input;
	Invalid[2].Capacity = 0;
	REQUIRE(FRuntimeReservationResources::Prepare(Invalid, Limits, Lease) == ERuntimeReservationResourceStatus::InvalidInput);
	Invalid = Input;
	Invalid[2].Capacity = 9;
	REQUIRE(FRuntimeReservationResources::Prepare(Invalid, Limits, Lease) == ERuntimeReservationResourceStatus::InvalidInput);
	auto InvalidLimits = Limits;
	InvalidLimits.MaxResources = 0;
	REQUIRE(FRuntimeReservationResources::Measure(Input, InvalidLimits, Untouched) ==
				ERuntimeReservationResourceStatus::InvalidConfiguration &&
			FRuntimeReservationResources::Decode(Previous->GetCanonicalBytes(), InvalidLimits, Lease) ==
				ERuntimeReservationResourceStatus::InvalidConfiguration);
	InvalidLimits = Limits;
	InvalidLimits.MaxTotalSlots = 5;
	REQUIRE(FRuntimeReservationResources::Prepare(Input, InvalidLimits, Lease) == ERuntimeReservationResourceStatus::CapacityExceeded);
	std::array<FDefinition, 129> TooMany;
	for (std::size_t Index = 0; Index < TooMany.size(); ++Index)
	{
		TooMany[Index] = {{1, Index + 1}, 1};
	}
	REQUIRE(FRuntimeReservationResources::Prepare(TooMany, Limits, Lease) == ERuntimeReservationResourceStatus::CapacityExceeded);
	REQUIRE(Lease.get() == Previous.get() && Support::FFallibleAllocation::AllocationAttempts() == InvalidStart &&
			Untouched.ReservedBytes == 77 && Untouched.AllocationCount == 111);
	Limits.MaxPreparedBytes = Capacity.ReservedBytes;
	REQUIRE(FRuntimeReservationResources::Decode(Lease->GetCanonicalBytes(), Limits, Lease) == ERuntimeReservationResourceStatus::Ready &&
			Lease.get() != Previous.get() && Equal(Lease->GetCanonicalBytes(), Previous->GetCanonicalBytes()));
	std::array<FDefinition, 128> Maximum;
	for (std::size_t Index = 0; Index < Maximum.size(); ++Index)
	{
		Maximum[Index] = {{1, Maximum.size() - Index}, 4};
	}
	FRuntimeReservationResourcesLease Full, Empty;
	Limits = {};
	REQUIRE(FRuntimeReservationResources::Prepare(Maximum, Limits, Full) == ERuntimeReservationResourceStatus::Ready &&
			Full->GetSlotCount() == 512 && Full->GetCanonicalBytes().size() == 2080);
	REQUIRE(FRuntimeReservationResources::Measure({}, Limits, Capacity) == ERuntimeReservationResourceStatus::Ready &&
			Capacity.AllocationCount == 2 && Capacity.CanonicalBytes == 32);
	const auto EmptyStart = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeReservationResources::Prepare({}, Limits, Empty) == ERuntimeReservationResourceStatus::Ready &&
			Empty->GetSlotCount() == 0 && Empty->GetDefinitions().empty() &&
			Support::FFallibleAllocation::AllocationAttempts() - EmptyStart == 2);
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		Support::FAllocationFailureScope Fail(Index);
		REQUIRE(FRuntimeReservationResources::Prepare({}, Limits, Empty) == ERuntimeReservationResourceStatus::AllocationFailure &&
				Empty->GetDefinitions().empty() && Empty->GetCanonicalBytes().size() == 32);
	}
	std::thread Reader([Owned = std::move(Full)]() mutable { Owned.reset(); });
	Reader.join();
	std::printf("Resources retained=%zu canonical=%zu allocations=3; empty allocations=2\n", Previous->GetRetainedBytes(),
				Previous->GetCanonicalBytes().size());
	return true;
}
bool Codec()
{
	FRuntimeReservationResourcesLease Lease;
	REQUIRE(FRuntimeReservationResources::Prepare(Input, {}, Lease) == ERuntimeReservationResourceStatus::Ready);
	const auto Original = Lease;
	const auto Bytes = Original->GetCanonicalBytes();
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Size = 0; Size < Bytes.size(); ++Size)
	{
		REQUIRE(FRuntimeReservationResources::Decode(Bytes.first(Size), {}, Lease) != ERuntimeReservationResourceStatus::Ready &&
				Lease.get() == Original.get());
	}
	std::array<std::byte, 4096> Copy;
	std::copy(Bytes.begin(), Bytes.end(), Copy.begin());
	REQUIRE(FRuntimeReservationResources::Decode(std::span{Copy}.first(Bytes.size() + 1), {}, Lease) ==
				ERuntimeReservationResourceStatus::CorruptData &&
			Lease.get() == Original.get());
	for (const std::size_t Offset : {std::size_t{0}, std::size_t{6}, std::size_t{20}, std::size_t{30}, Bytes.size() - 1})
	{
		std::copy(Bytes.begin(), Bytes.end(), Copy.begin());
		Copy[Offset] = std::byte{255};
		REQUIRE(FRuntimeReservationResources::Decode(std::span{Copy}.first(Bytes.size()), {}, Lease) ==
					ERuntimeReservationResourceStatus::CorruptData &&
				Lease.get() == Original.get());
	}
	std::copy(Bytes.begin(), Bytes.end(), Copy.begin());
	Copy[4] = std::byte{2};
	REQUIRE(FRuntimeReservationResources::Decode(std::span{Copy}.first(Bytes.size()), {}, Lease) ==
				ERuntimeReservationResourceStatus::UnsupportedVersion &&
			Lease.get() == Original.get());
	std::copy(Bytes.begin(), Bytes.end(), Copy.begin());
	std::copy_n(Copy.begin() + 32, 16, Copy.begin() + 48);
	REQUIRE(FRuntimeReservationResources::Decode(std::span{Copy}.first(Bytes.size()), {}, Lease) ==
				ERuntimeReservationResourceStatus::CorruptData &&
			Lease.get() == Original.get());
	REQUIRE(FRuntimeReservationResources::Decode(std::as_bytes(std::span{&Lease, 1}), {}, Lease) ==
				ERuntimeReservationResourceStatus::InvalidInput &&
			Lease.get() == Original.get());
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Before);
	FRuntimeReservationResourcesLease Again;
	REQUIRE(FRuntimeReservationResources::Decode(Bytes, {}, Again) == ERuntimeReservationResourceStatus::Ready &&
			Equal(Bytes, Again->GetCanonicalBytes()));
	return true;
}
#if !defined(NEXUS_RESOURCES_ONLY)
FRuntimeHfsmProgramLease MakeProgram(FRuntimeHfsmProgramKey Key, ERuntimeHfsmTask Kind = ERuntimeHfsmTask::ImmediateSuccess,
									 unsigned GuardKind = 0)
{
	namespace H = Nexus::HFSM;
	namespace V = Nexus::ConditionVM;
	namespace B = Nexus::Blackboard;
	std::array<H::FHfsmState, 1> States;
	States[0].BindingCount = 1;
	std::array<H::FHfsmTaskBinding, 1> Bindings{{{0}}};
	std::array<FRuntimeHfsmTaskInput, 1> Tasks;
	Tasks[0].Kind = Kind;
	FRuntimeHfsmProgramInput Definition;
	Definition.Key = Key;
	Definition.States = States;
	Definition.Bindings = Bindings;
	Definition.Tasks = Tasks;
	std::array<FRuntimeHfsmGuardInput, 1> Guards{{{1}}};
	if (GuardKind)
	{
		std::array<B::FBlackboardKeyDefinition, 1> Fields{{{"Enabled", B::EBlackboardValueType::Bool, true, 1}}};
		B::FBlackboardLayout Layout;
		if (Layout.Prepare({B::EBlackboardKind::Agent, Fields}).Error != B::EBlackboardLayoutError::None)
		{
			return {};
		}
		std::array<std::uint8_t, 4> BoardCode{0x10, 0, 0, 0x7f};
		std::array<std::uint8_t, 3> LiteralCode{0x01, 1, 0x7f};
		V::FConditionBundleProgramInput Condition;
		Condition.Id = 1;
		Condition.Definition = {V::FConditionAbi::Version,
								V::EConditionResultKind::Bool,
								GuardKind == 2 ? std::span<const std::byte>{std::as_bytes(std::span{BoardCode})}
											   : std::span<const std::byte>{std::as_bytes(std::span{LiteralCode})},
								GuardKind == 2 ? std::optional{Layout.GetHash()} : std::nullopt,
								{}};
		V::FConditionBundleInput Bundle;
		Bundle.Key = {1, 1};
		if (GuardKind == 2)
		{
			Bundle.AgentFields = Fields;
		}
		Bundle.Programs = std::span{&Condition, 1};
		if (V::FConditionBundle::Prepare(Bundle, {}, Definition.Conditions).Status != V::EConditionBundleStatus::Ready)
		{
			return {};
		}
		Definition.Guards = Guards;
	}
	FRuntimeHfsmProgramLease Program;
	const auto Diagnostic = FRuntimeHfsmProgram::Prepare(Definition, {}, Program);
	if (Diagnostic.Status != ERuntimeHfsmProgramStatus::Ready)
	{
		std::fprintf(stderr, "MakeProgram failed status=%u hForbidden=%u\n", unsigned(Diagnostic.Status), unsigned(Diagnostic.Hfsm.Error));
	}
	return Program;
}
bool Catalog()
{
	const auto First = MakeProgram({1, 1}), Second = MakeProgram({2, 1}), Third = MakeProgram({3, 1});
	const auto Conflict = MakeProgram({1, 1}, ERuntimeHfsmTask::ImmediateFailure);
	REQUIRE(First && Second && Third && Conflict);
	FRuntimeHfsmProgramLease Duplicate;
	REQUIRE(FRuntimeHfsmProgram::Decode(First->GetCanonicalBytes(), {}, Duplicate).Status == ERuntimeHfsmProgramStatus::Ready &&
			Duplicate.get() != First.get());
	FRuntimeHfsmProgramCatalogConfig Config;
	Config.bEnabled = true;
	Config.MaxRevisions = 2;
	Config.MaxRetainedBytes = First->GetRetainedBytes() + Second->GetRetainedBytes();
	FRuntimeHfsmProgramCatalogCapacity Capacity{777, 888};
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	auto Invalid = Config;
	Invalid.MaxRevisions = 0;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Measure(Invalid, Capacity) == EHfsmProgramPublicationStatus::InvalidConfiguration &&
			Capacity.ReservedBytes == 777 && Capacity.AllocationCount == 888);
	Invalid = Config;
	Invalid.MaxRetainedBytes = UINT64_MAX;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Measure(Invalid, Capacity) == EHfsmProgramPublicationStatus::ByteCapacity &&
			Capacity.ReservedBytes == 777 && Capacity.AllocationCount == 888);
	REQUIRE(FRuntimeHfsmProgramCatalogState::Measure(Config, Capacity) == EHfsmProgramPublicationStatus::Ready &&
			Capacity.AllocationCount == 2 && Capacity.ReservedBytes > Config.MaxRetainedBytes &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	std::printf("Catalog reservation=%llu metadata=%llu program=%zu allocations=2\n",
				static_cast<unsigned long long>(Capacity.ReservedBytes),
				static_cast<unsigned long long>(Capacity.ReservedBytes - Config.MaxRetainedBytes), First->GetRetainedBytes());
	Support::TShared<FRuntimeHfsmProgramCatalogState> State;
	const auto Start = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Ready &&
			Support::FFallibleAllocation::AllocationAttempts() - Start == 2 && State->PublishedCount() == 0);
	const auto* OriginalState = State.get();
	const FRuntimeHfsmProgramKey Sentinel{777, 888};
	auto Key = Sentinel;
	auto Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish({}, Key) == EHfsmProgramPublicationStatus::InvalidProgram && Key == Sentinel);
	REQUIRE(Publisher.TryPublish(First, Key) == EHfsmProgramPublicationStatus::Ready && Key == First->GetKey() &&
			State->PublishedCount() == 1 && State->RetainedBytes() == First->GetRetainedBytes());
	Publisher = {};
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		Support::FAllocationFailureScope Fail(Index);
		REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, true, true, State) == EHfsmProgramPublicationStatus::AllocationFailure &&
				State.get() == OriginalState && State->PublishedCount() == 1 && State->RetainedBytes() == First->GetRetainedBytes());
	}
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	const auto NoAlloc = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Busy &&
			State.get() == OriginalState && Support::FFallibleAllocation::AllocationAttempts() == NoAlloc);
	Key = Sentinel;
	REQUIRE(Publisher.TryPublish(Duplicate, Key) == EHfsmProgramPublicationStatus::Ready && Key == First->GetKey() &&
			State->PublishedCount() == 1 && State->RetainedBytes() == First->GetRetainedBytes());
	Key = Sentinel;
	REQUIRE(Publisher.TryPublish(Conflict, Key) == EHfsmProgramPublicationStatus::IdentityConflict && Key == Sentinel &&
			State->PublishedCount() == 1);
	FRuntimeHfsmProgramLease Found = Third;
	REQUIRE(State->Find(First->GetKey(), 0, Found) == EHfsmProgramPublicationStatus::UnknownRevision && Found.get() == Third.get());
	REQUIRE(State->Find(First->GetKey(), 2, Found) == EHfsmProgramPublicationStatus::InvalidConfiguration && Found.get() == Third.get());
	REQUIRE(State->Find(First->GetKey(), 1, Found) == EHfsmProgramPublicationStatus::Ready && Found.get() == First.get());
	FRuntimeHfsmProgramCatalogEntryView Entry{Sentinel, Third, 777};
	REQUIRE(State->ReadEntry(1, 1, Entry) == EHfsmProgramPublicationStatus::UnknownRevision && Entry.Key == Sentinel &&
			Entry.Lease.get() == Third.get() && Entry.RetainedBytes == 777);
	REQUIRE(Publisher.TryPublish(Second, Key) == EHfsmProgramPublicationStatus::Ready && Key == Second->GetKey() &&
			State->PublishedCount() == 2 && State->RetainedBytes() == Config.MaxRetainedBytes);
	Key = Sentinel;
	REQUIRE(Publisher.TryPublish(Third, Key) == EHfsmProgramPublicationStatus::Full && Key == Sentinel);
	REQUIRE(State->ReadEntry(0, 2, Entry) == EHfsmProgramPublicationStatus::Ready && Entry.Lease.get() == First.get());
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == NoAlloc);
	State->Close();
	REQUIRE(State->IsClosed() && Publisher.TryPublish(Duplicate, Key) == EHfsmProgramPublicationStatus::Closed && Key == Sentinel);
	REQUIRE(State->Find(Second->GetKey(), 2, Found) == EHfsmProgramPublicationStatus::Ready && Found.get() == Second.get());
	Publisher = {};
	State.reset();
	REQUIRE(Entry.Lease->GetKey() == First->GetKey());
	std::thread Reader([Held = std::move(Entry.Lease)]() mutable { Held.reset(); });
	Reader.join();

	auto Small = Config;
	Small.MaxRetainedBytes = First->GetRetainedBytes() - 1;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Small, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(First, Key) == EHfsmProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			State->RetainedBytes() == 0 && Key == Sentinel);
	Publisher = {};
	Small = Config;
	Small.ProgramLimits.MaxColdPeakBytes = 1;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Small, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	const auto PeakBefore = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(First, Key) == EHfsmProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			Key == Sentinel && Support::FFallibleAllocation::AllocationAttempts() == PeakBefore);
	Publisher = {};
	Small = Config;
	Small.ProgramLimits.MaxCanonicalBytes = First->GetCanonicalBytes().size() - 1;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Small, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(First, Key) == EHfsmProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			Key == Sentinel);
	Publisher = {};

	Small = Config;
	Small.ProgramLimits.MaxBindings = 0;
	Small.ProgramLimits.MaxTasks = 0;
	Small.ProgramLimits.MaxTransitions = 0;
	Small.ProgramLimits.MaxGuards = 0;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Small, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(First, Key) == EHfsmProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			Key == Sentinel);
	Publisher = {};
	Config.MaxRetainedBytes = FRuntimeHfsmProgramCatalogConfig{}.MaxRetainedBytes;
	const auto LiteralGuard = MakeProgram({4, 1}, ERuntimeHfsmTask::ImmediateSuccess, 1);
	const auto BoardGuard = MakeProgram({5, 1}, ERuntimeHfsmTask::ImmediateSuccess, 2);
	REQUIRE(LiteralGuard && BoardGuard && !LiteralGuard->GetStats().bUsesBoards && BoardGuard->GetStats().bUsesBoards);
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(LiteralGuard, Key) == EHfsmProgramPublicationStatus::InvalidProgram && Key == Sentinel);
	Publisher = {};
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, true, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(LiteralGuard, Key) == EHfsmProgramPublicationStatus::Ready && Key == LiteralGuard->GetKey());
	Key = Sentinel;
	REQUIRE(Publisher.TryPublish(BoardGuard, Key) == EHfsmProgramPublicationStatus::InvalidProgram && Key == Sentinel);
	Publisher = {};
	Config.MaxRetainedBytes = BoardGuard->GetRetainedBytes();
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, true, true, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(BoardGuard, Key) == EHfsmProgramPublicationStatus::Ready && Key == BoardGuard->GetKey());
	return true;
}
bool Concurrency()
{
	const auto Program = MakeProgram({1, 1});
	REQUIRE(Program);
	FRuntimeHfsmProgramCatalogConfig Config;
	Config.bEnabled = true;
	Support::TShared<FRuntimeHfsmProgramCatalogState> State;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	REQUIRE(Program.IsUnique());
	FRuntimeHfsmProgramPublication Pending;
	REQUIRE(FRuntimeHfsmProgramCatalogState::BeginPublish(State, Program, Pending) == EHfsmProgramPublicationStatus::Ready);
	const FRuntimeHfsmProgramKey Sentinel{777, 888};
	auto Key = Sentinel;
	auto Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	EHfsmProgramPublicationStatus Busy = EHfsmProgramPublicationStatus::Ready;
	std::thread Contender(
		[&]
		{
			Busy = Publisher.TryPublish(Program, Key);
			State->Close();
		});
	Contender.join();
	REQUIRE(Busy == EHfsmProgramPublicationStatus::Busy && Key == Sentinel && State->IsClosed() &&
			Pending.Commit(Key) == EHfsmProgramPublicationStatus::Closed && Key == Sentinel && State->PublishedCount() == 0 &&
			Program.IsUnique());
	Publisher = {};
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready);
	std::thread Closer([&] { State->Close(); });
	Closer.join();
	FRuntimeHfsmProgramLease Held;
	REQUIRE(State->Find(Key, 1, Held) == EHfsmProgramPublicationStatus::Ready && Held.get() == Program.get());
	std::thread LastOwner(
		[Owned = std::move(State), Port = std::move(Publisher), Held = std::move(Held)]() mutable
		{
			Owned.reset();
			Port = {};
			Held.reset();
		});
	LastOwner.join();
	return true;
}
#endif
bool Hot()
{
	FRuntimeReservationResourcesLease Lease;
	REQUIRE(FRuntimeReservationResources::Prepare(Input, {}, Lease) == ERuntimeReservationResourceStatus::Ready);
#if !defined(NEXUS_RESOURCES_ONLY)
	const auto Program = MakeProgram({1, 1}), Additional = MakeProgram({2, 1});
	REQUIRE(Program && Additional);
	FRuntimeHfsmProgramCatalogConfig Config;
	Config.bEnabled = true;
	Support::TShared<FRuntimeHfsmProgramCatalogState> State;
	REQUIRE(FRuntimeHfsmProgramCatalogState::Prepare(Config, false, false, State) == EHfsmProgramPublicationStatus::Ready);
	auto Publisher = FRuntimeHfsmProgramCatalogState::MakePublisher(State);
	FRuntimeHfsmProgramKey Key;
	REQUIRE(Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready);
#endif
	bool Good = false;
	std::size_t Attempts = 999, Ordinary = 999;
	std::thread Owner(
		[&]
		{
			Good = Probe::Calibrate();
			const auto Calibration = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				auto* Value = Support::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !Value && Support::FFallibleAllocation::AllocationAttempts() == Calibration + 1;
				Support::FFallibleAllocation::Free(Value, alignof(std::max_align_t));
			}
			const auto Before = Support::FFallibleAllocation::AllocationAttempts();
			{
				Support::FAllocationFailureScope Fail(0);
				Probe::Begin();
#if !defined(NEXUS_RESOURCES_ONLY)
				FRuntimeHfsmProgramKey Added;
				Good &= Publisher.TryPublish(Additional, Added) == EHfsmProgramPublicationStatus::Ready && Added == Additional->GetKey();
#endif
				for (std::size_t Index = 0; Index < 1000; ++Index)
				{
					FRuntimeReservationResourceCapacity Capacity;
					auto Owned = Lease;
					Good &= FRuntimeReservationResources::Measure(Owned->GetDefinitions(), {}, Capacity) ==
								ERuntimeReservationResourceStatus::Ready &&
							Capacity.ReservedBytes == Owned->GetRetainedBytes();
					Good &= FRuntimeReservationResources::Decode(Owned->GetCanonicalBytes().first(31), {}, Owned) ==
								ERuntimeReservationResourceStatus::CorruptData &&
							Owned.get() == Lease.get();
#if !defined(NEXUS_RESOURCES_ONLY)
					FRuntimeHfsmProgramLease Found;
					Good &= Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Ready &&
							State->Find(Key, 1, Found) == EHfsmProgramPublicationStatus::Ready && Found.get() == Program.get() &&
							State->RetainedBytes() == Program->GetRetainedBytes() + Additional->GetRetainedBytes();
#endif
				}
#if !defined(NEXUS_RESOURCES_ONLY)
				State->Close();
				Good &= State->IsClosed() && Publisher.TryPublish(Program, Key) == EHfsmProgramPublicationStatus::Closed;
#endif
				Ordinary = Probe::End();
			}
			Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && !Attempts && !Ordinary);
	return true;
}
} // namespace
int main(int Argc, char** Argv)
{
	if (Argc != 2)
	{
		return 2;
	}
	const std::string_view Case = Argv[1];
	if (Case == "resources")
	{
		return Resources() ? 0 : 1;
	}
	if (Case == "codec")
	{
		return Codec() ? 0 : 1;
	}
	if (Case == "hot")
	{
		return Hot() ? 0 : 1;
	}
#if !defined(NEXUS_RESOURCES_ONLY)
	if (Case == "catalog")
	{
		return Catalog() ? 0 : 1;
	}
	if (Case == "concurrency")
	{
		return Concurrency() ? 0 : 1;
	}
#endif
	return 2;
}
